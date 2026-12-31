// QuadWarp -- Linux front end (X11 + FreeType, no third-party dependencies, only what
// every desktop already ships).
//
// All layout and interaction logic lives in qw_ui_model; this file does two things:
//   1. translate X11 mouse/keyboard/resize events into the model's events
//   2. draw the model's commands into a 32-bit software buffer and XPutImage it in one go
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "qw_ui_model.h"
#include "qw_i18n.h"
#include "qw_theme.h"
#include "qw_prefs.h"
#include "qw_cli.h"
#include "qw_io.h"

namespace {

struct Gfx {
    Display* dpy = nullptr;
    int screen = 0;
    Window win = 0;
    GC gc = nullptr;
    Visual* vis = nullptr;
    XImage* xi = nullptr;
    std::vector<uint32_t> fb;
    int w = 0, h = 0;
    Atom wmDelete = 0;
    Atom clipAtom = 0, targetsAtom = 0, pngAtom = 0;

    FT_Library ft = nullptr;
    FT_Face face = nullptr;
};

// ---- pixels ----
inline void blend(uint32_t* p, uint32_t c) {
    uint32_t a = c >> 24;
    if (a == 0) return;
    if (a == 255) { *p = 0xFF000000u | (c & 0x00FFFFFFu); return; }
    uint32_t d = *p;
    int dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
    int sr = (c >> 16) & 255, sg = (c >> 8) & 255, sb = c & 255;
    int r = (sr * (int)a + dr * (255 - (int)a)) / 255;
    int g = (sg * (int)a + dg * (255 - (int)a)) / 255;
    int b = (sb * (int)a + db * (255 - (int)a)) / 255;
    *p = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

void fillRect(Gfx& g, float fx, float fy, float fw, float fh, uint32_t c) {
    int x0 = std::max(0, (int)std::floor(fx));
    int y0 = std::max(0, (int)std::floor(fy));
    int x1 = std::min(g.w, (int)std::ceil(fx + fw));
    int y1 = std::min(g.h, (int)std::ceil(fy + fh));
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = g.fb.data() + (size_t)y * g.w;
        for (int x = x0; x < x1; ++x) blend(row + x, c);
    }
}

// Rounded rectangle, drawn per pixel: the corners get a coverage test against the arc,
// so the panel edge stays smooth at any radius.
void fillRoundRect(Gfx& g, float fx, float fy, float fw, float fh, float rad, uint32_t c) {
    if (fw <= 0 || fh <= 0) return;
    rad = std::max(0.f, std::min(rad, std::min(fw, fh) * 0.5f));
    int x0 = std::max(0, (int)std::floor(fx));
    int y0 = std::max(0, (int)std::floor(fy));
    int x1 = std::min(g.w, (int)std::ceil(fx + fw));
    int y1 = std::min(g.h, (int)std::ceil(fy + fh));
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = g.fb.data() + (size_t)y * g.w;
        const float cy = y + 0.5f - fy;
        for (int x = x0; x < x1; ++x) {
            const float cx = x + 0.5f - fx;
            float dx = 0, dy = 0;
            if (cx < rad) dx = rad - cx; else if (cx > fw - rad) dx = cx - (fw - rad);
            if (cy < rad) dy = rad - cy; else if (cy > fh - rad) dy = cy - (fh - rad);
            if (dx * dx + dy * dy > rad * rad) continue;
            blend(row + x, c);
        }
    }
}

void frameRect(Gfx& g, float x, float y, float w, float h, uint32_t c) {
    fillRect(g, x, y, w, 1, c);
    fillRect(g, x, y + h - 1, w, 1, c);
    fillRect(g, x, y, 1, h, c);
    fillRect(g, x + w - 1, y, 1, h, c);
}

void disc(Gfx& g, float cx, float cy, float r, uint32_t c) {
    int x0 = std::max(0, (int)(cx - r - 1)), x1 = std::min(g.w, (int)(cx + r + 2));
    int y0 = std::max(0, (int)(cy - r - 1)), y1 = std::min(g.h, (int)(cy + r + 2));
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = g.fb.data() + (size_t)y * g.w;
        for (int x = x0; x < x1; ++x) {
            float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
            float a = std::min(1.f, std::max(0.f, r - d + 0.5f));   // one-pixel edge antialiasing
            if (a <= 0) continue;
            uint32_t ca = (c & 0x00FFFFFFu) | ((uint32_t)((c >> 24) * a) << 24);
            blend(row + x, ca);
        }
    }
}

void ring(Gfx& g, float cx, float cy, float r, float thick, uint32_t c) {
    int x0 = std::max(0, (int)(cx - r - 2)), x1 = std::min(g.w, (int)(cx + r + 3));
    int y0 = std::max(0, (int)(cy - r - 2)), y1 = std::min(g.h, (int)(cy + r + 3));
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = g.fb.data() + (size_t)y * g.w;
        for (int x = x0; x < x1; ++x) {
            float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
            float dd = std::fabs(d - r);
            float a = std::min(1.f, std::max(0.f, thick * 0.5f + 0.5f - dd));
            if (a <= 0) continue;
            uint32_t ca = (c & 0x00FFFFFFu) | ((uint32_t)((c >> 24) * a) << 24);
            blend(row + x, ca);
        }
    }
}

void line(Gfx& g, float x1, float y1, float x2, float y2, float w, uint32_t c) {
    float len = std::hypot(x2 - x1, y2 - y1);
    int steps = std::max(1, (int)(len * 1.0f));
    for (int i = 0; i <= steps; ++i) {
        float t = (float)i / steps;
        disc(g, x1 + (x2 - x1) * t, y1 + (y2 - y1) * t, w * 0.5f, c);
    }
}

void blitImage(Gfx& g, const Img& img, float dx, float dy, float dw, float dh) {
    if (!img.ok() || dw <= 0 || dh <= 0) return;
    int x0 = std::max(0, (int)std::floor(dx)), x1 = std::min(g.w, (int)std::ceil(dx + dw));
    int y0 = std::max(0, (int)std::floor(dy)), y1 = std::min(g.h, (int)std::ceil(dy + dh));
    if (x1 <= x0 || y1 <= y0) return;
    float sx = img.w / dw, sy = img.h / dh;
    const bool gray = (img.c == 1);
    const bool alpha = (img.c == 4);
    for (int y = y0; y < y1; ++y) {
        float fy = (y + 0.5f - dy) * sy - 0.5f;
        int iy = (int)std::floor(fy);
        float ty = fy - iy;
        int iy2 = std::min(img.h - 1, std::max(0, iy + 1));
        iy = std::min(img.h - 1, std::max(0, iy));
        uint32_t* row = g.fb.data() + (size_t)y * g.w;
        for (int x = x0; x < x1; ++x) {
            float fx = (x + 0.5f - dx) * sx - 0.5f;
            int ix = (int)std::floor(fx);
            float tx = fx - ix;
            int ix2 = std::min(img.w - 1, std::max(0, ix + 1));
            ix = std::min(img.w - 1, std::max(0, ix));
            const unsigned char* p00 = img.at(ix, iy);
            const unsigned char* p10 = img.at(ix2, iy);
            const unsigned char* p01 = img.at(ix, iy2);
            const unsigned char* p11 = img.at(ix2, iy2);
            auto bil = [&](int k) {
                return p00[k] * (1 - tx) * (1 - ty) + p10[k] * tx * (1 - ty) +
                       p01[k] * (1 - tx) * ty + p11[k] * tx * ty;
            };
            const int stride = img.c;
            int r, gg, b;
            if (gray) {
                r = gg = b = (int)bil(0);
            } else {
                r = (int)bil(0);
                gg = (int)bil(1);
                b = (int)bil(2);
            }
            if (alpha) {   // blend onto what is already in the frame buffer
                const float a = (float)(p00[3] * (1 - tx) * (1 - ty) + p10[3] * tx * (1 - ty) +
                                        p01[3] * (1 - tx) * ty + p11[3] * tx * ty) / 255.f;
                const uint32_t under = row[x];
                const int ur = (int)((under >> 16) & 0xFF), ug = (int)((under >> 8) & 0xFF);
                const int ub = (int)(under & 0xFF);
                r = (int)(r * a + ur * (1 - a));
                gg = (int)(gg * a + ug * (1 - a));
                b = (int)(b * a + ub * (1 - a));
            }
            (void)stride;
            row[x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)gg << 8) | (uint32_t)b;
        }
    }
}

// ---- text ----
int utf8Next(const char* s, unsigned int& cp) {
    const unsigned char* p = (const unsigned char*)s;
    if (!*p) { cp = 0; return 0; }
    if (*p < 0x80) { cp = *p; return 1; }
    if ((*p & 0xE0) == 0xC0) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); return 2; }
    if ((*p & 0xF0) == 0xE0) {
        cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        return 3;
    }
    cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    return 4;
}

void setSize(Gfx& g, float px) {
    if (!g.face) return;
    int ipx = (int)std::lround(px);
    if (ipx < 6) ipx = 6;
    FT_Set_Pixel_Sizes(g.face, 0, (FT_UInt)ipx);
}

float textWidth(Gfx& g, const char* s, float size) {
    if (!g.face) return (float)std::strlen(s) * size * 0.55f;
    setSize(g, size);
    float w = 0;
    for (const char* p = s; *p;) {
        unsigned int cp = 0;
        int n = utf8Next(p, cp);
        p += n;
        if (cp == '\n') continue;
        if (FT_Load_Char(g.face, cp, FT_LOAD_DEFAULT) == 0)
            w += (float)g.face->glyph->advance.x / 64.f;   // 26.6 fixed point
    }
    return w;
}

void drawText(Gfx& g, float x, float y, const char* s, float size, uint32_t color, int align) {
    if (!g.face || !s || !*s) return;
    float w = textWidth(g, s, size);
    if (align == 1) x -= w * 0.5f;
    else if (align == 2) x -= w;
    setSize(g, size);
    float ascent = (float)g.face->size->metrics.ascender / 64.f;
    if (ascent <= 0.f) ascent = size * 0.8f;
    float penX = x;
    for (const char* p = s; *p;) {
        unsigned int cp = 0;
        int n = utf8Next(p, cp);
        p += n;
        if (FT_Load_Char(g.face, cp, FT_LOAD_RENDER) != 0) continue;
        FT_GlyphSlot gl = g.face->glyph;
        int bx = (int)(penX + gl->bitmap_left);
        // y is the top of the text box. Anchor every glyph on one baseline taken from the
        // face metrics: using each glyph's own bearing shifted letters up and down by a
        // few pixels and swallowed their descenders.
        int by = (int)std::lround(y + ascent) - gl->bitmap_top;
        const unsigned char* src = gl->bitmap.buffer;
        for (unsigned row = 0; row < gl->bitmap.rows; ++row) {
            int py = by + (int)row;
            if (py < 0 || py >= g.h) continue;
            uint32_t* drow = g.fb.data() + (size_t)py * g.w;
            for (unsigned col = 0; col < gl->bitmap.width; ++col) {
                int px = bx + (int)col;
                if (px < 0 || px >= g.w) continue;
                uint32_t a = src ? src[row * gl->bitmap.pitch + col] : 0;
                if (!a) continue;
                uint32_t c = (color & 0x00FFFFFFu) | ((uint32_t)((color >> 24) * a / 255) << 24);
                blend(drow + px, c);
            }
        }
        penX += (float)gl->advance.x / 64.f;   // keep the fraction, or letters squeeze
    }
}

// ---- clipboard out ----
// X has no clipboard server: the app that copied owns the selection until another one
// takes it, so the pixels stay here and are served on request while we hold it.
std::vector<unsigned char> gClipPng;

void copyResult(Gfx& g, QwUi& ui) {
    if (!ui.hasResult()) {
        ui.note(T("Nothing to copy yet: hit Warp first"));
        return;
    }
    if (!encodePngToMemory(ui.lastResult(), gClipPng) || gClipPng.empty()) {
        ui.note(T("Could not copy the image"));
        return;
    }
    XSetSelectionOwner(g.dpy, g.clipAtom, g.win, CurrentTime);
    if (XGetSelectionOwner(g.dpy, g.clipAtom) != g.win) {
        ui.note(T("Could not take the clipboard"));
        return;
    }
    ui.toast(T("Copied the result to the clipboard"), true);
}

void serveSelection(Gfx& g, XSelectionRequestEvent& r) {
    XSelectionEvent ev = {};
    ev.type = SelectionNotify;
    ev.requestor = r.requestor;
    ev.selection = r.selection;
    ev.target = r.target;
    ev.time = r.time;
    ev.property = r.property;
    if (r.target == g.targetsAtom) {
        Atom list[] = {g.pngAtom, g.targetsAtom};
        XChangeProperty(g.dpy, r.requestor, r.property, XA_ATOM, 32, PropModeReplace,
                        (unsigned char*)list, 2);
    } else if (r.target == g.pngAtom && !gClipPng.empty()) {
        XChangeProperty(g.dpy, r.requestor, r.property, g.pngAtom, 8, PropModeReplace,
                        gClipPng.data(), (int)gClipPng.size());
    } else {
        ev.property = None;   // nothing we can offer for this target
    }
    XSendEvent(g.dpy, r.requestor, False, 0, (XEvent*)&ev);
    XFlush(g.dpy);
}

// ---- executing draw commands ----
void render(Gfx& g, const std::vector<QwCmd>& cmds) {
    for (const QwCmd& c : cmds) {
        switch (c.kind) {
            case QW_RECT: fillRect(g, c.x, c.y, c.w, c.h, c.color); break;
            case QW_FRAME: frameRect(g, c.x, c.y, c.w, c.h, c.color); break;
            case QW_LINE: line(g, c.x, c.y, c.x2, c.y2, c.r, c.color); break;
            case QW_DISC: disc(g, c.x, c.y, c.r, c.color); break;
            case QW_RING: ring(g, c.x, c.y, c.r, c.x2, c.color); break;
            case QW_ROUND: fillRoundRect(g, c.x, c.y, c.w, c.h, c.r, c.color); break;
            case QW_IMAGE:
                if (c.img) blitImage(g, *c.img, c.x, c.y, c.w, c.h);
                break;
            case QW_TEXT: drawText(g, c.x, c.y, c.text.c_str(), c.size, c.color, c.align); break;
            default: break;
        }
    }
}

float measure(void* ctx, const char* s, float size) {
    return textWidth(*(Gfx*)ctx, s, size);
}

bool initFont(Gfx& g) {
    if (FT_Init_FreeType(&g.ft) != 0) return false;
    // Ask fontconfig for a sans-serif font that has CJK coverage
    FcPattern* pat = FcNameParse((const FcChar8*)"sans-serif:lang=zh-cn");
    FcConfigSubstitute(nullptr, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult res;
    FcPattern* m = FcFontMatch(nullptr, pat, &res);
    FcChar8* file = nullptr;
    int index = 0;
    if (m) {
        FcPatternGetString(m, FC_FILE, 0, &file);
        FcPatternGetInteger(m, FC_INDEX, 0, &index);
    }
    bool ok = false;
    if (file) ok = FT_New_Face(g.ft, (const char*)file, index, &g.face) == 0;
    if (!ok) {
        // Fallback: a few well-known paths
        const char* fallbacks[] = {
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        };
        for (const char* f : fallbacks) {
            if (FT_New_Face(g.ft, f, 0, &g.face) == 0) { ok = true; break; }
        }
    }
    if (m) FcPatternDestroy(m);
    FcPatternDestroy(pat);
    return ok;
}

void setTitle(Display* dpy, Window win, const char* utf8) {
    XStoreName(dpy, win, utf8);
    Atom netWmName = XInternAtom(dpy, "_NET_WM_NAME", False);
    Atom utf8String = XInternAtom(dpy, "UTF8_STRING", False);
    XChangeProperty(dpy, win, netWmName, utf8String, 8, PropModeReplace,
                    (const unsigned char*)utf8, (int)std::strlen(utf8));
}

int mapKey(KeySym ks) {
    switch (ks) {
        case XK_Return: case XK_KP_Enter: return QW_KEY_ENTER;
        case XK_Escape: return QW_KEY_ESC;
        case XK_BackSpace: return QW_KEY_BACKSPACE;
        case XK_Delete: return QW_KEY_DELETE;
        case XK_r: case XK_R: return QW_KEY_R;
        case XK_f: case XK_F: return QW_KEY_F;
        case XK_n: case XK_N: return QW_KEY_N;
        case XK_o: case XK_O: return QW_KEY_O;
        case XK_v: case XK_V: return QW_KEY_V;
        case XK_i: case XK_I: return QW_KEY_I;
        case XK_z: case XK_Z: return QW_KEY_Z;
        case XK_q: case XK_Q: return QW_KEY_Q;
        case XK_m: case XK_M: return QW_KEY_M;
        case XK_Left: return QW_KEY_LEFT;
        case XK_Right: return QW_KEY_RIGHT;
        case XK_Up: return QW_KEY_UP;
        case XK_Down: return QW_KEY_DOWN;
        default: return QW_KEY_NONE;
    }
}

bool resizeFb(Gfx& g, int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (w == g.w && h == g.h && g.xi) return true;
    if (g.xi) { g.xi->data = nullptr; XDestroyImage(g.xi); g.xi = nullptr; }
    g.w = w;
    g.h = h;
    g.fb.assign((size_t)w * h, 0xFF232326u);
    g.xi = XCreateImage(g.dpy, g.vis, 24, ZPixmap, 0, (char*)g.fb.data(), w, h, 32, 0);
    if (!g.xi) return false;
    g.xi->byte_order = LSBFirst;
    return true;
}

// Alt (Mod1) + arrow / Delete / Z are the page operations. This window has no page list to
// click in, so the four model calls macOS has in its Pages menu are reachable from the keys.
int mapPageKey(KeySym ks) {
    switch (ks) {
        case XK_Up: return QW_KEY_PAGE_UP;
        case XK_Down: return QW_KEY_PAGE_DOWN;
        case XK_Delete: return QW_KEY_PAGE_OUT;
        case XK_z: case XK_Z: return QW_KEY_PAGES_BACK;
        case XK_r: case XK_R: return QW_KEY_UNDO_SAVE;   // Alt+R: take the last save back
        case XK_t: case XK_T: return QW_KEY_SAVE_TIFF;   // Alt+T: the page list as one TIFF
        case XK_d: case XK_D: return QW_KEY_SKIP_DONE;   // Alt+D: step past the rows already done
        case XK_a: case XK_A: return QW_KEY_REDO_ALL;    // Alt+A: every row back in the queue
        default: return QW_KEY_NONE;
    }
}

}  // namespace

int main(int argc, char** argv) {
    {
        int code = 0;
        if (qwCliInfo(argc, argv, &code)) return code;
    }
    Gfx g;
    g.dpy = XOpenDisplay(nullptr);
    if (!g.dpy) {
        fprintf(stderr, "cannot open the X display (DISPLAY=%s)\n", getenv("DISPLAY") ? getenv("DISPLAY") : "(none)");
        return 1;
    }
    g.screen = DefaultScreen(g.dpy);
    g.vis = DefaultVisual(g.dpy, g.screen);

    QwUi ui;
    ui.setMeasure(measure, &g);
    ui.resize(1240, 840);

    XSetWindowAttributes swa;
    std::memset(&swa, 0, sizeof swa);
    swa.background_pixel = 0xFF232326u;
    swa.event_mask = ExposureMask | StructureNotifyMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | KeyPressMask | FocusChangeMask;
    const int winW = std::max(900, qwPrefGetInt("win.w", 1240));
    const int winH = std::max(600, qwPrefGetInt("win.h", 840));
    g.win = XCreateWindow(g.dpy, RootWindow(g.dpy, g.screen), 60, 60, winW, winH, 0,
                          CopyFromParent, InputOutput, CopyFromParent,
                          CWBackPixel | CWEventMask, &swa);
    qwThemeLoadSaved();
    qwLanguageLoadSaved();
    for (int i = 1; i + 1 < argc; ++i) {
        if (strcmp(argv[i], "--lang") == 0)
            qwSetLanguage(strncmp(argv[i + 1], "en", 2) == 0 ? QW_LANG_EN : QW_LANG_ZH);
        if (strcmp(argv[i], "--theme") == 0)
            qwSetTheme(strncmp(argv[i + 1], "dark", 4) == 0 ? QW_THEME_DARK
                       : strncmp(argv[i + 1], "light", 5) == 0 ? QW_THEME_LIGHT : QW_THEME_AUTO);
    }
    // GNOME and friends announce the dark preference through GTK_THEME.
    {
        const char* gtk = getenv("GTK_THEME");
        qwSetSystemDark(gtk && strstr(gtk, "dark") != nullptr);
    }
    setTitle(g.dpy, g.win, T("QuadWarp"));
    g.gc = XCreateGC(g.dpy, g.win, 0, nullptr);
    g.wmDelete = XInternAtom(g.dpy, "WM_DELETE_WINDOW", False);
    g.clipAtom = XInternAtom(g.dpy, "CLIPBOARD", False);
    g.targetsAtom = XInternAtom(g.dpy, "TARGETS", False);
    g.pngAtom = XInternAtom(g.dpy, "image/png", False);
    XSetWMProtocols(g.dpy, g.win, &g.wmDelete, 1);

    if (!initFont(g)) fprintf(stderr, T("Warning: no usable font found, UI text will be missing\n"));
    resizeFb(g, 1240, 840);
    XMapWindow(g.dpy, g.win);

    // Paths on the command line open right away: one image, several images, or a folder
    bool haveArg = false;
    {
        std::vector<std::string> inputs;
        for (int i = 1; i < argc; ++i)
            if (argv[i][0] != '-') inputs.push_back(argv[i]);
        std::vector<std::string> files;
        std::string err;
        if (!inputs.empty() && qwCollectImages(inputs, files)) {
            if (files.size() == 1) haveArg = ui.loadFile(files[0].c_str(), err);
            else haveArg = ui.openList(files, err);
            if (!haveArg) ui.note(err);
        } else if (!inputs.empty()) {
            ui.note(T("That selection has no images"));
        }
    }
    if (!haveArg) ui.note(T("Ctrl+O to open an image (or pass a path on the command line), then click the four corners"));

    bool firstFocus = true;
    bool running = true;
    while (running) {
        while (XPending(g.dpy)) {
            XEvent ev;
            XNextEvent(g.dpy, &ev);
            switch (ev.type) {
                case Expose:
                    if (ev.xexpose.count == 0) {
                        std::vector<QwCmd> cmds;
                        ui.build(cmds);
                        setTitle(g.dpy, g.win, ui.title().c_str());
                        render(g, cmds);
                        XPutImage(g.dpy, g.win, g.gc, g.xi, 0, 0, 0, 0, g.w, g.h);
                    }
                    break;
                case ConfigureNotify: {
                    int nw = ev.xconfigure.width, nh = ev.xconfigure.height;
                    if (nw > 0 && nh > 0) {
                        qwPrefSetInt("win.w", nw);
                        qwPrefSetInt("win.h", nh);
                        resizeFb(g, nw, nh);
                        ui.resize(nw, nh);
                        std::vector<QwCmd> cmds;
                        ui.build(cmds);
                        setTitle(g.dpy, g.win, ui.title().c_str());
                        render(g, cmds);
                        XPutImage(g.dpy, g.win, g.gc, g.xi, 0, 0, 0, 0, g.w, g.h);
                    }
                    break;
                }
                case FocusIn:
                    if (firstFocus) firstFocus = false;
                    else ui.suppressNextClick();   // The click that activates the window does not place a point
                    break;
                case MotionNotify:
                    ui.mouseMove((float)ev.xmotion.x, (float)ev.xmotion.y);
                    // Ctrl flips the magnet for this one point, so a corner can be placed
                    // freely without switching the toggle off.
                    if (ev.xmotion.state & Button1Mask)
                        ui.mouseDrag((float)ev.xmotion.x, (float)ev.xmotion.y, (ev.xmotion.state & ControlMask) != 0);
                    else if (ev.xmotion.state & Button3Mask)
                        ui.mouseDrag((float)ev.xmotion.x, (float)ev.xmotion.y);
                    break;
                case ButtonPress:
                    if (ev.xbutton.button == Button4 || ev.xbutton.button == Button5) {
                        ui.wheel(ev.xbutton.button == Button4 ? 1.f : -1.f,
                                 (float)ev.xbutton.x, (float)ev.xbutton.y);
                    } else {
                        ui.mouseDown((float)ev.xbutton.x, (float)ev.xbutton.y,
                                     ev.xbutton.button == Button3, (ev.xbutton.state & ControlMask) != 0);
                    }
                    break;
                case ButtonRelease:
                    if (ev.xbutton.button != Button4 && ev.xbutton.button != Button5)
                        ui.mouseUp((float)ev.xbutton.x, (float)ev.xbutton.y);
                    break;
                case KeyPress: {
                    KeySym ks = XLookupKeysym(&ev.xkey, 0);
                    bool ctrl = (ev.xkey.state & ControlMask) != 0;
                    if (ev.xkey.state & Mod1Mask) {                 // Alt: page operations
                        const int pk = mapPageKey(ks);
                        if (pk) { ui.key(pk, false); break; }
                    }
                    if (ctrl && (ks == XK_c || ks == XK_C)) {          // copy the warped result
                        copyResult(g, ui);
                        break;
                    }
                    if (ctrl && (ks == XK_Right || ks == XK_Left)) {   // step through the batch
                        std::string err;
                        const bool ok = (ks == XK_Right) ? ui.selectNext(err) : ui.selectPrev(err);
                        if (!ok && !err.empty()) ui.note(err);
                        break;
                    }
                    int k = mapKey(ks);
                    const bool shift = (ev.xkey.state & ShiftMask) != 0;
                    if (k) ui.key(k, shift);
                    break;
                }
                case SelectionRequest:
                    serveSelection(g, ev.xselectionrequest);
                    break;
                case SelectionClear:
                    gClipPng.clear();   // another app owns the clipboard now
                    break;
                case ClientMessage:
                    if ((Atom)ev.xclient.data.l[0] == g.wmDelete) running = false;
                    break;
                default: break;
            }
        }

        ui.tick();
        int req = ui.takeRequest();
        if (req == QW_REQ_OPEN) ui.chooserOpen();
        else if (req == QW_REQ_PASTE)
            ui.note(T("Clipboard paste is not available on Linux yet; please use Ctrl+O"));

        if (ui.redrawPending()) {
            std::vector<QwCmd> cmds;
            ui.build(cmds);
            render(g, cmds);
            XPutImage(g.dpy, g.win, g.gc, g.xi, 0, 0, 0, 0, g.w, g.h);
            XFlush(g.dpy);
        }

        // Idle for 12 ms so the model's debounced preview tick still fires on time
        struct timespec ts { 0, 12 * 1000 * 1000 };
        nanosleep(&ts, nullptr);
    }

    if (g.xi) { g.xi->data = nullptr; XDestroyImage(g.xi); }
    if (g.face) FT_Done_Face(g.face);
    if (g.ft) FT_Done_FreeType(g.ft);
    XFreeGC(g.dpy, g.gc);
    XDestroyWindow(g.dpy, g.win);
    XCloseDisplay(g.dpy);
    return 0;
}
