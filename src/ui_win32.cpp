// QuadWarp -- Windows front end (Win32 + GDI, no third-party dependencies).
//
// Layout and interaction live in qw_ui_model; this file is responsible for:
//   1. turning window messages into model events (activation clicks, dropped files, ...)
//   2. drawing the model's commands onto a double buffer with GDI
// Toolchain: MSVC 2019+ (/utf-8) or MinGW-w64. Links gdi32/user32/comdlg32/shell32/msimg32.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
// WM_DPICHANGED and the per-monitor calls need Windows 10 in the headers; without this the
// MinGW headers hide them and the DPI case does not compile.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "qw_io.h"
#include "qw_ui_model.h"
#include "qw_i18n.h"
#include "qw_theme.h"
#include "qw_prefs.h"
#include "qw_cli.h"

namespace {

QwUi* gUi = nullptr;
HWND gWnd = nullptr;
bool gFirstActivate = true;

// ---------------- DPI ----------------
//
// The model lays everything out in 96-dpi logical pixels and never learns about screens. A
// manifest-free DPI-aware process (see enableDpiAwareness below) gets its client area in
// *physical* pixels, so this factor is the only bridge between the two: coordinates going in
// (mouse, window size) are divided by it, coordinates going out (every QwCmd, font size) are
// multiplied by it. Without the opt-in, Windows bitmap-stretches the whole window at 150% and
// the corner handles and text go soft.

float gScale = 1.0f;

int qwPx(float v) { return (int)std::lround(v * gScale); }   // logical -> physical
int qwLp(int v) { return (int)std::lround(v / gScale); }     // physical -> logical

// GetDpiForWindow is missing before Windows 10 1607: look it up, and fall back to the device
// context so the binary still starts (and still draws) on anything older.
int dpiOf(HWND hwnd) {
    typedef UINT(WINAPI * DpiForWindowFn)(HWND);
    static DpiForWindowFn fn = nullptr;
    static bool probed = false;
    if (!probed) {
        probed = true;
        if (HMODULE u = GetModuleHandleW(L"user32.dll"))
            fn = (DpiForWindowFn)(void*)GetProcAddress(u, "GetDpiForWindow");
    }
    if (fn && hwnd) {
        const UINT d = fn(hwnd);
        if (d >= 96) return (int)d;
    }
    HDC dc = GetDC(nullptr);
    const int d = dc ? (int)GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return d < 96 ? 96 : d;
}

// Per-monitor DPI awareness v2, then the Vista-era call, then nothing at all (still starts).
void enableDpiAwareness() {
    HMODULE u = GetModuleHandleW(L"user32.dll");
    if (!u) return;
    typedef BOOL(WINAPI * SetCtxFn)(HANDLE);
    typedef BOOL(WINAPI * SetAwareFn)(void);
    if (auto setCtx = (SetCtxFn)(void*)GetProcAddress(u, "SetProcessDpiAwarenessContext"))
        if (setCtx((HANDLE)(LONG_PTR)-4)) return;   // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    if (auto setAware = (SetAwareFn)(void*)GetProcAddress(u, "SetProcessDPIAware"))
        setAware();
}

// Ctrl held: the model flips the magnet for this one point (the tooltip on the Snap
// button says so). Polled rather than taken from wParam so button and drag agree.
bool cmdDown() { return (GetKeyState(VK_CONTROL) & 0x8000) != 0; }

// ---------------- theme ----------------

// Windows keeps the light/dark choice for apps in the registry; 0 means dark.
bool systemPrefersDark() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    DWORD light = 1, size = sizeof(light), type = 0;
    RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type, (LPBYTE)&light, &size);
    RegCloseKey(key);
    return light == 0;
}

// Ask DWM for a dark title bar so the frame matches the client area.
void applyTitleBarTheme(HWND hwnd) {
    typedef HRESULT(WINAPI * SetAttrFn)(HWND, DWORD, LPCVOID, DWORD);
    static SetAttrFn setAttr = nullptr;
    static bool probed = false;
    if (!probed) {
        probed = true;
        if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll"))
            setAttr = (SetAttrFn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    }
    if (!setAttr) return;
    BOOL dark = qwTheme() == QW_THEME_DARK;
    setAttr(hwnd, 20, &dark, sizeof(dark));   // DWMWA_USE_IMMERSIVE_DARK_MODE
}

void requestRedraw();
void refreshTitleWin();

// Repaint with the palette that is now active.
void refreshTheme(HWND hwnd) {
    applyTitleBarTheme(hwnd);
    requestRedraw();
}

// ---------------- encoding ----------------

std::wstring utf8ToWide(const char* s) {
    if (!s || !*s) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return std::wstring();
    std::wstring w(n - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
    return w;
}

std::string wideToUtf8(const wchar_t* s) {
    if (!s || !*s) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string a(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, &a[0], n, nullptr, nullptr);
    return a;
}

// ---------------- fonts and text ----------------

struct FontEntry { int px; HFONT font; };
FontEntry gFonts[8];

HFONT fontFor(float size) {
    int px = (int)std::lround(size);
    if (px < 6) px = 6;
    for (auto& e : gFonts)
        if (e.font && e.px == px) return e.font;
    LOGFONTW lf = {};
    lf.lfHeight = -px;
    lf.lfWeight = FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfCharSet = DEFAULT_CHARSET;
    // Microsoft YaHei first for CJK; the system falls back on its own if it is missing
    lstrcpynW(lf.lfFaceName, L"Microsoft YaHei UI", LF_FACESIZE);
    HFONT f = CreateFontIndirectW(&lf);
    for (auto& e : gFonts) {
        if (!e.font) { e.px = px; e.font = f; break; }
    }
    return f;
}

float measureText(void*, const char* s, float size) {
    std::wstring w = utf8ToWide(s);
    if (w.empty()) return 0;
    HDC dc = GetDC(gWnd);
    HGDIOBJ old = SelectObject(dc, fontFor(qwPx(size)));
    SIZE sz = {};
    GetTextExtentPoint32W(dc, w.c_str(), (int)w.size(), &sz);
    SelectObject(dc, old);
    ReleaseDC(gWnd, dc);
    return (float)sz.cx / gScale;   // the model lays out in logical pixels
}

// ---------------- image -> HBITMAP (cached, do not rebuild every frame) ----------------

struct CacheEntry {
    const Img* img = nullptr;
    const unsigned char* data = nullptr;
    int w = 0, h = 0;
    HBITMAP bmp = nullptr;
};

CacheEntry gCache[6];

HBITMAP bitmapFor(const Img* img) {
    if (!img || !img->ok()) return nullptr;
    for (auto& e : gCache) {
        if (e.img == img && e.data == img->px.data() && e.w == img->w && e.h == img->h)
            return e.bmp;
    }
    // take a free slot, or recycle the oldest one
    CacheEntry* slot = &gCache[0];
    for (auto& e : gCache) {
        if (!e.bmp) { slot = &e; break; }
    }
    if (slot->bmp) DeleteObject(slot->bmp);

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = img->w;
    bi.bmiHeader.biHeight = -img->h;   // negative height = top-down rows
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC dc = GetDC(gWnd);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(gWnd, dc);
    if (!bmp || !bits) return nullptr;

    unsigned char* dst = (unsigned char*)bits;
    const int c = img->c;
    const bool hasAlpha = (c == 4);
    // GDI blits are opaque, so alpha is flattened onto the canvas colour first.
    const uint32_t bgc = qwColors().panelBg;
    const int bgR = (bgc >> 16) & 0xFF, bgG = (bgc >> 8) & 0xFF, bgB = bgc & 0xFF;
    for (int y = 0; y < img->h; ++y) {
        const unsigned char* src = img->row(y);
        unsigned char* d = dst + (size_t)y * img->w * 4;
        for (int x = 0; x < img->w; ++x) {
            unsigned char r, g, b;
            if (c == 1) { r = g = b = src[x]; }
            else {
                const unsigned char* p = src + (size_t)x * c;
                r = p[0]; g = p[1]; b = p[2];
                if (hasAlpha && p[3] != 255) {
                    const int a = p[3];
                    r = (unsigned char)((r * a + bgR * (255 - a)) / 255);
                    g = (unsigned char)((g * a + bgG * (255 - a)) / 255);
                    b = (unsigned char)((b * a + bgB * (255 - a)) / 255);
                }
            }
            d[x * 4 + 0] = b;
            d[x * 4 + 1] = g;
            d[x * 4 + 2] = r;
            d[x * 4 + 3] = 255;
        }
    }
    slot->img = img;
    slot->data = img->px.data();
    slot->w = img->w;
    slot->h = img->h;
    slot->bmp = bmp;
    return bmp;
}

// Flat translucent fill (used for scrims)
void fillAlpha(HDC dc, RECT rc, uint32_t argb) {
    static HBITMAP sq = nullptr;
    static void* sqBits = nullptr;
    if (!sq) {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = 1;
        bi.bmiHeader.biHeight = -1;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        HDC sdc = GetDC(nullptr);
        sq = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &sqBits, nullptr, 0);
        ReleaseDC(nullptr, sdc);
    }
    if (!sq || !sqBits) return;
    unsigned char* p = (unsigned char*)sqBits;
    p[0] = (unsigned char)(argb & 255);
    p[1] = (unsigned char)((argb >> 8) & 255);
    p[2] = (unsigned char)((argb >> 16) & 255);
    p[3] = 255;

    HDC mem = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(mem, sq);
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, (BYTE)(argb >> 24), AC_SRC_ALPHA};
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w > 0 && h > 0)
        AlphaBlend(dc, rc.left, rc.top, w, h, mem, 0, 0, 1, 1, bf);
    SelectObject(mem, old);
    DeleteDC(mem);
}

// ---------------- drawing ----------------

void render(HDC dc, const std::vector<QwCmd>& cmds) {
    SetBkMode(dc, TRANSPARENT);
    for (const QwCmd& c : cmds) {
        COLORREF col = RGB((c.color >> 16) & 255, (c.color >> 8) & 255, c.color & 255);
        switch (c.kind) {
            case QW_RECT: {
                RECT rc = {(LONG)qwPx(c.x), (LONG)qwPx(c.y), (LONG)qwPx(c.x + c.w),
                           (LONG)qwPx(c.y + c.h)};
                if ((c.color >> 24) != 255) { fillAlpha(dc, rc, c.color); break; }
                HBRUSH br = CreateSolidBrush(col);
                FillRect(dc, &rc, br);
                DeleteObject(br);
                break;
            }
            case QW_ROUND: {
                const int d = qwPx(c.r * 2.f);
                HRGN rgn = CreateRoundRectRgn(qwPx(c.x), qwPx(c.y), qwPx(c.x + c.w) + 1,
                                              qwPx(c.y + c.h) + 1, d, d);
                const int saved = SaveDC(dc);
                SelectClipRgn(dc, rgn);
                RECT rc = {(LONG)qwPx(c.x), (LONG)qwPx(c.y), (LONG)qwPx(c.x + c.w), (LONG)qwPx(c.y + c.h)};
                if ((c.color >> 24) != 255) {
                    fillAlpha(dc, rc, c.color);
                } else {
                    HBRUSH br = CreateSolidBrush(col);
                    FillRect(dc, &rc, br);
                    DeleteObject(br);
                }
                RestoreDC(dc, saved);
                DeleteObject(rgn);
                break;
            }
            case QW_FRAME: {
                HPEN pen = CreatePen(PS_SOLID, 1, col);
                HGDIOBJ oldPen = SelectObject(dc, pen);
                HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
                Rectangle(dc, qwPx(c.x), qwPx(c.y), qwPx(c.x + c.w + 1), qwPx(c.y + c.h + 1));
                SelectObject(dc, oldPen);
                SelectObject(dc, oldBr);
                DeleteObject(pen);
                break;
            }
            case QW_LINE: {
                HPEN pen = CreatePen(PS_SOLID, std::max(1, qwPx(c.r)), col);
                HGDIOBJ oldPen = SelectObject(dc, pen);
                MoveToEx(dc, qwPx(c.x), qwPx(c.y), nullptr);
                LineTo(dc, qwPx(c.x2), qwPx(c.y2));
                SelectObject(dc, oldPen);
                DeleteObject(pen);
                break;
            }
            case QW_DISC: {
                HBRUSH br = CreateSolidBrush(col);
                HGDIOBJ oldBr = SelectObject(dc, br);
                HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
                Ellipse(dc, qwPx(c.x - c.r), qwPx(c.y - c.r), qwPx(c.x + c.r), qwPx(c.y + c.r));
                SelectObject(dc, oldBr);
                SelectObject(dc, oldPen);
                DeleteObject(br);
                break;
            }
            case QW_RING: {
                HPEN pen = CreatePen(PS_SOLID, std::max(1, qwPx(c.x2)), col);
                HGDIOBJ oldPen = SelectObject(dc, pen);
                HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
                Ellipse(dc, qwPx(c.x - c.r), qwPx(c.y - c.r), qwPx(c.x + c.r), qwPx(c.y + c.r));
                SelectObject(dc, oldPen);
                SelectObject(dc, oldBr);
                DeleteObject(pen);
                break;
            }
            case QW_IMAGE: {
                HBITMAP bmp = bitmapFor(c.img);
                if (!bmp) break;
                HDC mem = CreateCompatibleDC(dc);
                HGDIOBJ old = SelectObject(mem, bmp);
                SetStretchBltMode(dc, HALFTONE);
                SetBrushOrgEx(dc, 0, 0, nullptr);
                StretchBlt(dc, qwPx(c.x), qwPx(c.y), qwPx(c.w), qwPx(c.h), mem, 0, 0,
                           (int)c.img->w, (int)c.img->h, SRCCOPY);
                SetStretchBltMode(dc, COLORONCOLOR);
                SelectObject(mem, old);
                DeleteDC(mem);
                break;
            }
            case QW_TEXT: {
                std::wstring w = utf8ToWide(c.text.c_str());
                if (w.empty()) break;
                HGDIOBJ old = SelectObject(dc, fontFor(qwPx(c.size)));
                SetTextColor(dc, col);
                UINT fmt = DT_TOP | DT_SINGLELINE | DT_NOPREFIX;
                if (c.align == 1) fmt |= DT_CENTER;
                else if (c.align == 2) fmt |= DT_RIGHT;
                // measureText answers in logical pixels (the model's unit), this needs physical
                float boxW = qwPx(measureText(nullptr, c.text.c_str(), c.size)) + qwPx(4.f);
                float left = qwPx(c.x) - (c.align == 1 ? boxW / 2 : (c.align == 2 ? boxW : 0));
                RECT rc = {(LONG)left, (LONG)qwPx(c.y), (LONG)(left + boxW),
                           (LONG)qwPx(c.y + c.size * 2)};
                DrawTextW(dc, w.c_str(), (int)w.size(), &rc, fmt);
                SelectObject(dc, old);
                break;
            }
            default: break;
        }
    }
}

void paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) { EndPaint(hwnd, &ps); return; }
    refreshTitleWin();

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);

    std::vector<QwCmd> cmds;
    if (gUi) gUi->build(cmds);
    render(mem, cmds);

    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void requestRedraw() { if (gWnd) InvalidateRect(gWnd, nullptr, FALSE); }

// The title follows the file being worked on, so the taskbar entry is meaningful.
void refreshTitleWin() {
    if (!gWnd || !gUi) return;
    SetWindowTextW(gWnd, utf8ToWide(gUi->title().c_str()).c_str());
}

// T() returns UTF-8, the Win32 dialogs want wide characters
std::wstring trw(const char* zh) { return utf8ToWide(T(zh)); }

// ---------------- file dialog / clipboard ----------------

// A selection or a drop may hold several files and folders: expand it, then either load
// one image or start a batch.
void openInputs(const std::vector<std::string>& inputs) {
    std::vector<std::string> files;
    if (!qwCollectImages(inputs, files)) {
        gUi->note(T("That selection has no images"));
        return;
    }
    std::string err;
    if (files.size() == 1) {
        if (!gUi->loadFile(files[0].c_str(), err)) gUi->note(err);
        return;
    }
    if (!gUi->openList(files, err)) gUi->note(err);
}

void openFileDialog() {
    std::vector<wchar_t> big(32768, 0);
    wchar_t* buf = big.data();
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = gWnd;
    std::wstring filter = trw("Image (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.tga;*.psd;*.pnm;*.hdr)");
    filter += L"\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.tga;*.psd;*.pnm;*.hdr\0";
    filter += trw("All files (*.*)");
    filter += L"\0*.*\0";
    std::wstring title = trw("Open image");
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)big.size();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    ofn.lpstrTitle = title.c_str();
    if (!GetOpenFileNameW(&ofn)) return;

    // One name means one file; otherwise the first string is the folder and the rest are names
    std::vector<std::string> inputs;
    const wchar_t* p = buf;
    std::string dir = wideToUtf8(p);
    p += wcslen(p) + 1;
    if (*p == 0) {
        inputs.push_back(dir);
    } else {
        for (; *p; p += wcslen(p) + 1) inputs.push_back(dir + "\\" + wideToUtf8(p));
    }
    openInputs(inputs);
}

// Save As: the name and the extension come from the dialog, the pixels from the model.
void saveAsDialog() {
    std::vector<wchar_t> big(4096, 0);
    wchar_t* buf = big.data();
    const std::string want = gUi->suggestedName(".png");
    const std::wstring defaultName = utf8ToWide(want.c_str());
    wcsncpy(buf, defaultName.c_str(), big.size() - 1);

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = gWnd;
    std::wstring filter = trw("PNG (*.png)");
    filter += L"\0*.png\0";
    filter += trw("JPEG (*.jpg)");
    filter += L"\0*.jpg;*.jpeg\0";
    filter += trw("TIFF (*.tif)");
    filter += L"\0*.tif;*.tiff\0";
    filter += trw("BMP (*.bmp)");
    filter += L"\0*.bmp\0";
    filter += trw("PDF (*.pdf)");
    filter += L"\0*.pdf\0";
    std::wstring title = trw("Save as");
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)big.size();
    ofn.lpstrTitle = title.c_str();
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) return;
    std::string err;
    if (!gUi->saveAs(wideToUtf8(buf), err) && !err.empty())
        MessageBoxW(gWnd, utf8ToWide(err.c_str()).c_str(), utf8ToWide(T("Save failed")).c_str(),
                    MB_ICONWARNING);
    requestRedraw();
}

// Take the image from the clipboard (including bitmaps copied by other programs, such as a screenshot tool)
bool clipboardImage(Img& out) {
    if (!OpenClipboard(gWnd)) return false;
    HANDLE hData = GetClipboardData(CF_DIB);
    if (!hData) { CloseClipboard(); return false; }
    const unsigned char* p = (const unsigned char*)GlobalLock(hData);
    if (!p) { CloseClipboard(); return false; }

    BITMAPINFOHEADER* bih = (BITMAPINFOHEADER*)p;
    int w = bih->biWidth, hgt = bih->biHeight;
    int bpp = bih->biBitCount;
    bool topDown = hgt < 0;
    int h = topDown ? -hgt : hgt;
    bool palette = (bpp == 8);
    int colors = palette ? (bih->biClrUsed ? (int)bih->biClrUsed : (1 << bpp)) : 0;
    const unsigned char* pal = p + bih->biSize;
    const unsigned char* bits = pal + colors * 4;

    bool ok = false;
    if (w > 0 && h > 0 && (bpp == 24 || bpp == 32 || palette) && bih->biCompression == BI_RGB) {
        int stride = ((w * bpp + 31) / 32) * 4;
        out = Img(w, h, 3);
        for (int y = 0; y < h; ++y) {
            const unsigned char* srow = bits + (size_t)(topDown ? y : h - 1 - y) * stride;
            unsigned char* drow = out.row(y);
            for (int x = 0; x < w; ++x) {
                unsigned char r, g, b;
                if (bpp == 24) {
                    b = srow[x * 3 + 0];
                    g = srow[x * 3 + 1];
                    r = srow[x * 3 + 2];
                } else if (bpp == 32) {
                    b = srow[x * 4 + 0];
                    g = srow[x * 4 + 1];
                    r = srow[x * 4 + 2];
                } else {
                    int idx = srow[x];
                    b = pal[idx * 4 + 0];
                    g = pal[idx * 4 + 1];
                    r = pal[idx * 4 + 2];
                }
                drow[x * 3 + 0] = r;
                drow[x * 3 + 1] = g;
                drow[x * 3 + 2] = b;
            }
        }
        ok = true;
    }
    GlobalUnlock(hData);
    CloseClipboard();
    return ok;
}

void pasteFromClipboard() {
    Img img;
    if (!clipboardImage(img)) {
        gUi->note(T("No image in the clipboard (copy one with a screenshot tool first)"));
        return;
    }
    SYSTEMTIME st;
    GetLocalTime(&st);
    char name[64];
    snprintf(name, sizeof name, T("clipboard_%02d%02d%02d"), st.wHour, st.wMinute, st.wSecond);
    gUi->setImage(std::move(img), name, "");
}

// Hand the warped image over as a plain DIB, which every Windows app understands
bool copyImageToClipboard(const Img& im) {
    if (!im.ok()) return false;
    const int w = im.w, h = im.h;
    BITMAPINFOHEADER bih = {};
    bih.biSize = sizeof bih;
    bih.biWidth = w;
    bih.biHeight = h;          // positive: rows go bottom-up
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biCompression = BI_RGB;
    const int stride = ((w * 24 + 31) / 32) * 4;
    const size_t bytes = sizeof(BITMAPINFOHEADER) + (size_t)stride * h;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) return false;
    unsigned char* p = (unsigned char*)GlobalLock(hMem);
    if (!p) { GlobalFree(hMem); return false; }
    memcpy(p, &bih, sizeof bih);
    unsigned char* bits = p + sizeof(BITMAPINFOHEADER);
    for (int y = 0; y < h; ++y) {
        const unsigned char* srow = im.at(0, h - 1 - y);
        unsigned char* drow = bits + (size_t)y * stride;
        const int ch = im.c;
        for (int x = 0; x < w; ++x) {
            const unsigned char r = srow[x * ch + 0];
            const unsigned char g = ch >= 3 ? srow[x * ch + 1] : r;
            const unsigned char b = ch >= 3 ? srow[x * ch + 2] : r;
            drow[x * 3 + 0] = b;
            drow[x * 3 + 1] = g;
            drow[x * 3 + 2] = r;
        }
    }
    GlobalUnlock(hMem);
    if (!OpenClipboard(gWnd)) { GlobalFree(hMem); return false; }
    EmptyClipboard();
    if (!SetClipboardData(CF_DIB, hMem)) { CloseClipboard(); GlobalFree(hMem); return false; }
    CloseClipboard();          // the clipboard owns hMem now
    return true;
}

void copyResult() {
    if (!gUi->hasResult()) {
        gUi->note(T("Nothing to copy yet: hit Warp first"));
        return;
    }
    if (copyImageToClipboard(gUi->lastResult()))
        gUi->toast(T("Copied the result to the clipboard"), true);
    else gUi->note(T("Could not copy the image"));
}

int mapKey(WPARAM vk) {
    switch (vk) {
        case VK_RETURN: return QW_KEY_ENTER;
        case VK_ESCAPE: return QW_KEY_ESC;
        case VK_BACK: return QW_KEY_BACKSPACE;
        case VK_DELETE: return QW_KEY_DELETE;
        case 'R': return QW_KEY_R;
        case 'F': return QW_KEY_F;
        case 'N': return QW_KEY_N;
        case 'O': return QW_KEY_O;
        case 'V': return QW_KEY_V;
        case 'I': return QW_KEY_I;
        case 'Z': return QW_KEY_Z;
        case 'Q': return QW_KEY_Q;
        case 'M': return QW_KEY_M;
        case VK_LEFT: return QW_KEY_LEFT;
        case VK_RIGHT: return QW_KEY_RIGHT;
        case VK_UP: return QW_KEY_UP;
        case VK_DOWN: return QW_KEY_DOWN;
        default: return QW_KEY_NONE;
    }
}

// Alt + arrow / Delete / Z are the page operations. This window has no page list to click in,
// so the same four model calls macOS has in its Pages menu are reachable from the keyboard.
int mapPageKey(WPARAM vk) {
    switch (vk) {
        case VK_UP: return QW_KEY_PAGE_UP;
        case VK_DOWN: return QW_KEY_PAGE_DOWN;
        case VK_DELETE: return QW_KEY_PAGE_OUT;
        case 'Z': return QW_KEY_PAGES_BACK;
        case 'R': return QW_KEY_UNDO_SAVE;   // Alt+R: take the last save back
        case 'T': return QW_KEY_SAVE_TIFF;   // Alt+T: the page list as one TIFF
        case 'D': return QW_KEY_SKIP_DONE;   // Alt+D: step past the rows already done
        case 'A': return QW_KEY_REDO_ALL;    // Alt+A: every row back in the queue
        default: return QW_KEY_NONE;
    }
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT:
            paint(hwnd);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_EXITSIZEMOVE: {
            RECT r;
            if (GetClientRect(hwnd, &r)) {
                // saved in logical pixels, so the window keeps its share of the screen when it is
                // reopened on a display with a different DPI
                qwPrefSetInt("win.w", qwLp((int)(r.right - r.left)));
                qwPrefSetInt("win.h", qwLp((int)(r.bottom - r.top)));
                qwPrefFlush();
            }
            return 0;
        }
        case WM_DPICHANGED: {
            // Dragged to a screen with another scale: re-derive the factor, take the size Windows
            // suggests, throw away the font cache (it was hinted for the old scale) and relayout.
            const int d = HIWORD(wp);
            gScale = (d >= 96 ? d : 96) / 96.f;
            for (auto& e : gFonts) {
                if (e.font) DeleteObject(e.font);
                e.font = nullptr;
                e.px = 0;
            }
            const RECT* sug = (const RECT*)lp;
            SetWindowPos(hwnd, nullptr, sug->left, sug->top, sug->right - sug->left,
                         sug->bottom - sug->top, SWP_NOZORDER | SWP_NOACTIVATE);
            RECT r;
            if (GetClientRect(hwnd, &r) && gUi)
                gUi->resize(qwLp((int)(r.right - r.left)), qwLp((int)(r.bottom - r.top)));
            requestRedraw();
            return 0;
        }
        case WM_SETTINGCHANGE:
            // The user flipped the Windows theme: re-read it and repaint either way.
            if (!lp || !wcscmp((const wchar_t*)lp, L"ImmersiveColorSet")) {
                qwSetSystemDark(systemPrefersDark());
                if (gUi) gUi->layout();
                refreshTheme(hwnd);
            }
            return 0;
        case WM_SIZE:
            if (gUi) {
                gUi->resize(qwLp((int)LOWORD(lp)), qwLp((int)HIWORD(lp)));
                requestRedraw();
            }
            return 0;
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize.x = qwPx(900);
            mm->ptMinTrackSize.y = qwPx(560);
            return 0;
        }
        case WM_ACTIVATE:
            // The click that brings the window back into focus does not place a point (not on first launch)
            if (LOWORD(wp) != WA_INACTIVE) {
                if (gFirstActivate) gFirstActivate = false;
                else if (gUi) gUi->suppressNextClick();
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (gUi)
                gUi->mouseDown(qwLp(GET_X_LPARAM(lp)), qwLp(GET_Y_LPARAM(lp)), false, cmdDown());
            requestRedraw();
            return 0;
        case WM_RBUTTONDOWN:
            if (gUi)
                gUi->mouseDown(qwLp(GET_X_LPARAM(lp)), qwLp(GET_Y_LPARAM(lp)), true, cmdDown());
            requestRedraw();
            return 0;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            if (gUi) gUi->mouseUp(qwLp(GET_X_LPARAM(lp)), qwLp(GET_Y_LPARAM(lp)));
            requestRedraw();
            return 0;
        case WM_MOUSEMOVE:
            if (gUi) {
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                gUi->mouseMove(qwLp(GET_X_LPARAM(lp)), qwLp(GET_Y_LPARAM(lp)));
                if (wp & MK_LBUTTON || wp & MK_RBUTTON)
                    gUi->mouseDrag(qwLp(GET_X_LPARAM(lp)), qwLp(GET_Y_LPARAM(lp)),
                                   cmdDown());
                requestRedraw();
            }
            return 0;
        case WM_MOUSEWHEEL: {
            POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            if (gUi)
                gUi->wheel((float)GET_WHEEL_DELTA_WPARAM(wp) / 120.f, qwLp(pt.x), qwLp(pt.y));
            requestRedraw();
            return 0;
        }
        case WM_SYSKEYDOWN:   // Alt + a key: WM_KEYDOWN never sees these
        case WM_KEYDOWN: {
            if (!gUi) return 0;
            const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            if (alt) {
                const int pk = mapPageKey(wp);
                if (pk) {
                    gUi->key(pk, false);
                    requestRedraw();
                    return 0;   // also keeps Alt from reaching the system menu
                }
            }
            if (msg == WM_SYSKEYDOWN) break;
            const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl && (GetKeyState(VK_SHIFT) & 0x8000) && wp == 'S') {   // Save As
                gUi->key(QW_KEY_SAVE_AS, false);
                requestRedraw();
                return 0;
            }
            if (ctrl && wp == 'C') {                          // copy the warped result
                copyResult();
                requestRedraw();
                return 0;
            }
            if (ctrl && (wp == VK_RIGHT || wp == VK_LEFT)) {   // step through the batch list
                std::string err;
                const bool ok = (wp == VK_RIGHT) ? gUi->selectNext(err) : gUi->selectPrev(err);
                if (!ok && !err.empty()) gUi->note(err);
                requestRedraw();
                return 0;
            }
            int k = mapKey(wp);
            if (k) {
                const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                gUi->key(k, shift);
                requestRedraw();
            }
            return 0;
        }
        case WM_DROPFILES: {
            HDROP drop = (HDROP)wp;
            std::vector<std::string> inputs;
            if (gUi) {
                const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < n; i++) {
                    wchar_t path[1024];
                    if (DragQueryFileW(drop, i, path, 1024)) inputs.push_back(wideToUtf8(path));
                }
            }
            DragFinish(drop);
            if (gUi && !inputs.empty()) {
                openInputs(inputs);
                requestRedraw();
            }
            return 0;
        }
        case WM_TIMER:
            if (gUi) {
                gUi->tick();
                int req = gUi->takeRequest();
                if (req == QW_REQ_OPEN) openFileDialog();
                else if (req == QW_REQ_PASTE) pasteFromClipboard();
                else if (req == QW_REQ_SAVE_AS) saveAsDialog();
                if (gUi->redrawPending()) requestRedraw();
            }
            return 0;
        case WM_CREATE:
            gScale = dpiOf(hwnd) / 96.f;
            DragAcceptFiles(hwnd, TRUE);
            SetTimer(hwnd, 1, 25, nullptr);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, 1);
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

}  // namespace

// A GUI build has no console, so --help / --version get a message box instead
static bool showInfoArgWin() {
    int argc = 0;
    LPWSTR* av = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!av) return false;
    bool handled = false;
    std::string text;
    for (int i = 1; i < argc; ++i) {
        if (!wcscmp(av[i], L"--version") || !wcscmp(av[i], L"-v"))
            text = "QuadWarp " QW_VERSION, handled = true;
        else if (!wcscmp(av[i], L"--help") || !wcscmp(av[i], L"-h"))
            text = "QuadWarp " QW_VERSION "\n\n"
                   "Warp a photo by clicking four corners onto a rectangle.\n\n"
                   "quadwarp [options] [image-or-folder ...]\n"
                   "  --lang en|zh, --theme auto|light|dark, --detect <image>\n"
                   "Keys: 1-4 corners, Enter warps, R clears, Ctrl+O opens,\n"
                   "Ctrl+V pastes, Ctrl+N starts a new task.",
            handled = true;
        if (handled) break;
    }
    LocalFree(av);
    if (!handled) return false;
    MessageBoxW(nullptr, utf8ToWide(text.c_str()).c_str(), utf8ToWide("QuadWarp").c_str(),
                MB_OK | MB_ICONINFORMATION);
    return true;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    // Before anything is created: without this Windows stretches the window at 150% and every
    // pixel this program draws (text, 1-px frames, the corner handles) comes out soft.
    enableDpiAwareness();
    gScale = dpiOf(nullptr) / 96.f;
    if (showInfoArgWin()) return 0;
    QwUi ui;
    gUi = &ui;
    ui.setMeasure(measureText, nullptr);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"QuadWarpWindow";
    wc.hIcon = LoadIconW(inst, L"APPICON");
    RegisterClassExW(&wc);

    // The window comes back the size it was left, within sane limits. The remembered size is
    // logical, so a 1240-wide window stays 1240 logical pixels wide on a 150% display.
    const LONG logicalW = std::max<LONG>(qwPrefGetInt("win.w", 1240), 900);
    const LONG logicalH = std::max<LONG>(qwPrefGetInt("win.h", 840), 560);
    RECT rc = {0, 0, qwPx((float)logicalW), qwPx((float)logicalH)};
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    // Remembered settings first, then the command line overrides them, then the
    // system language fills in when the user never picked one
    qwThemeLoadSaved();
    qwLanguageLoadSaved();
    {
        int argc = 0;
        LPWSTR* av = CommandLineToArgvW(GetCommandLineW(), &argc);
        for (int i = 1; av && i + 1 < argc; ++i) {
            if (!wcscmp(av[i], L"--lang"))
                qwSetLanguage(!_wcsnicmp(av[i + 1], L"en", 2) ? QW_LANG_EN : QW_LANG_ZH);
            if (!wcscmp(av[i], L"--theme"))
                qwSetTheme(!_wcsnicmp(av[i + 1], L"dark", 4) ? QW_THEME_DARK
                           : !_wcsnicmp(av[i + 1], L"light", 5) ? QW_THEME_LIGHT
                                                                : QW_THEME_AUTO);
        }
        if (av) LocalFree(av);
    }
    if (qwLanguageIsAuto())
        qwSetDetectedLanguage(PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE
                                  ? QW_LANG_ZH : QW_LANG_EN);
    std::wstring title = trw("QuadWarp");
    gWnd = CreateWindowExW(0, L"QuadWarpWindow", title.c_str(),
                           WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, inst,
                           nullptr);
    if (!gWnd) return 1;

    GetClientRect(gWnd, &rc);
    ui.resize(qwLp((int)rc.right), qwLp((int)rc.bottom));
    qwSetSystemDark(systemPrefersDark());
    applyTitleBarTheme(gWnd);
    ShowWindow(gWnd, SW_SHOW);
    UpdateWindow(gWnd);

    // A path on the command line opens that image right away
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool opened = false;
    for (int i = 1; argv && i < argc; ++i) {
        if (argv[i][0] == L'-') continue;
        std::string p = wideToUtf8(argv[i]);
        std::string err;
        if (ui.loadFile(p.c_str(), err)) { opened = true; break; }
    }
    if (argv) LocalFree(argv);
    if (!opened)
        ui.note(T("Ctrl+O to open an image, drag one into the window, or Ctrl+V to paste from the clipboard"));
    requestRedraw();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
