// Algorithm regression test, command-line only (not part of the app).
#include "qw_core.h"
#include "qw_io.h"
#include "qw_progress.h"
#include "qw_job.h"
#include "qw_enhance.h"
#include "qw_pdf.h"
#include "qw_refine.h"
#include "qw_tiff.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <chrono>
#include <string>
#include <fstream>
#include <filesystem>

namespace fs = std::filesystem;

static void drawLine(Img& im, float x0, float y0, float x1, float y1,
                     unsigned char r, unsigned char g, unsigned char b, int thick) {
    float dx = x1 - x0, dy = y1 - y0;
    int n = (int)(std::max(fabsf(dx), fabsf(dy))) + 1;
    for (int i = 0; i <= n; i++) {
        float t = n ? (float)i / n : 0;
        int cx = (int)lroundf(x0 + dx * t), cy = (int)lroundf(y0 + dy * t);
        for (int oy = -thick; oy <= thick; oy++)
            for (int ox = -thick; ox <= thick; ox++) {
                int px = cx + ox, py = cy + oy;
                if (px < 0 || py < 0 || px >= im.w || py >= im.h) continue;
                unsigned char* p = im.at(px, py);
                p[0] = r; p[1] = g; p[2] = b;
            }
    }
}

static int fails = 0;
static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) fails++;
}

// Scratch files and reading them back, in a way that is the same on every platform.
//
// Two Windows-only traps live here, both of them in the test, not in the app:
//   * "C:\\tmp" does not exist on a CI runner, so a hard-coded "/tmp" silently fails to write.
//     fs::temp_directory_path() is /tmp on POSIX and %TEMP% on Windows.
//   * the name of a result carries a suffix in the language the app is set to ("_校正"), which is
//     UTF-8. A narrow fopen goes through the ANSI code page on Windows and misses the file, so
//     everything is read through fs::u8path instead.
static std::string scratchPath(const char* name) {
    std::error_code ec;
    fs::path dir = fs::temp_directory_path(ec);
    if (ec || dir.empty()) dir = fs::current_path();
    fs::create_directories(dir, ec);
    return (dir / name).u8string();
}

static std::string readAllBytes(const std::string& utf8Path) {
    std::string all;
    std::ifstream in(fs::u8path(utf8Path), std::ios::binary);
    if (!in) return all;
    char buf[4096];
    while (in.read(buf, sizeof buf) || in.gcount() > 0)
        all.append(buf, (size_t)in.gcount());
    return all;
}

static Img makeTestImage() {
    Img im(800, 600, 3);
    for (int y = 0; y < 600; y++)
        for (int x = 0; x < 800; x++) {
            unsigned char* p = im.at(x, y);
            p[0] = 40; p[1] = 40; p[2] = 46;
        }
    // Build a "sheet": a skewed quad with a different colour per quadrant
    float q[8] = {180, 120, 640, 90, 680, 500, 160, 520};
    for (int y = 0; y < 600; y++)
        for (int x = 0; x < 800; x++) {
            // simple inside test
            int inside = 1, sign = 0;
            for (int i = 0; i < 4; i++) {
                float x1 = q[i * 2], y1 = q[i * 2 + 1];
                float x2 = q[((i + 1) % 4) * 2], y2 = q[((i + 1) % 4) * 2 + 1];
                float cr = (x2 - x1) * (y - y1) - (y2 - y1) * (x - x1);
                int s = cr > 0 ? 1 : -1;
                if (sign == 0) sign = s;
                else if (s != sign) { inside = 0; break; }
            }
            if (!inside) continue;
            unsigned char* p = im.at(x, y);
            bool left = x < 410, top = y < 300;
            if (top && left) { p[0] = 240; p[1] = 60; p[2] = 60; }
            else if (top) { p[0] = 60; p[1] = 200; p[2] = 90; }
            else if (left) { p[0] = 70; p[1] = 110; p[2] = 240; }
            else { p[0] = 230; p[1] = 220; p[2] = 60; }
        }
    return im;
}

int main(int argc, char** argv) {
    // never write into the real settings of the machine running the tests
    {
        std::error_code tec;
        fs::path base = fs::temp_directory_path(tec);
        if (tec || base.empty()) base = ".";
        const fs::path scratch = base / "qw_test_settings";
        fs::create_directories(scratch, tec);
        const std::string cfg = scratch.string();
#ifdef _WIN32
        _putenv_s("QW_CONFIG_DIR", cfg.c_str());
#else
        setenv("QW_CONFIG_DIR", cfg.c_str(), 1);
#endif
    }
    // portable temp directory
    std::error_code ec;
    std::filesystem::path tmp = std::filesystem::temp_directory_path(ec);
    if (ec) tmp = ".";
    std::string warpOut = (tmp / "qw_detect_warp.png").string();
    std::string ovlOut = (tmp / "qw_overlay.png").string();

    // 1. point ordering
    {
        float in[8] = {680, 500, 180, 120, 160, 520, 640, 90};   // shuffled on purpose
        float out[8];
        orderPoints(in, out);
        bool ok = fabsf(out[0] - 180) < 1 && fabsf(out[1] - 120) < 1 &&
                  fabsf(out[2] - 640) < 1 && fabsf(out[3] - 90) < 1 &&
                  fabsf(out[4] - 680) < 1 && fabsf(out[5] - 500) < 1 &&
                  fabsf(out[6] - 160) < 1 && fabsf(out[7] - 520) < 1;
        printf("ordering: (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f)\n",
               out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
        check(ok, "orderPoints sorts to TL/TR/BR/BL");
    }

    // 2. size estimate
    {
        float q[8] = {180, 120, 640, 90, 680, 500, 160, 520};
        int w, h;
        autoSize(q, w, h);
        printf("auto size: %d x %d\n", w, h);
        check(w > 480 && w < 560 && h > 370 && h < 450, "autoSize estimate is in the right range");
    }

    // 3. warp: each quadrant colour must land in its own corner
    Img test = makeTestImage();
    {
        float q[8] = {180, 120, 640, 90, 680, 500, 160, 520};
        Img out = warpByQuad(test, q, 400, 320);
        check(out.w == 400 && out.h == 320, "warp output has the requested size");
        unsigned char tl[3], tr[3], br[3], bl[3];
        memcpy(tl, out.at(12, 12), 3);
        memcpy(tr, out.at(388, 12), 3);
        memcpy(br, out.at(388, 308), 3);
        memcpy(bl, out.at(12, 308), 3);
        printf("corner colours TL(%d,%d,%d) TR(%d,%d,%d) BR(%d,%d,%d) BL(%d,%d,%d)\n",
               tl[0], tl[1], tl[2], tr[0], tr[1], tr[2], br[0], br[1], br[2], bl[0], bl[1], bl[2]);
        check(tl[0] > 200 && tl[1] < 120, "top-left is the red quadrant");
        check(tr[1] > 150 && tr[0] < 120, "top-right is the green quadrant");
        check(bl[2] > 200 && bl[0] < 120, "bottom-left is the blue quadrant");
        check(br[0] > 190 && br[1] > 180 && br[2] < 120, "bottom-right is the yellow quadrant");
    }

    // 4. shuffled corner order must give the same result
    {
        float a[8] = {180, 120, 640, 90, 680, 500, 160, 520};
        float b[8] = {680, 500, 160, 520, 640, 90, 180, 120};
        Img o1 = warpByQuad(test, a, 200, 160);
        Img o2 = warpByQuad(test, b, 200, 160);
        int diff = 0;
        for (size_t i = 0; i < o1.px.size(); i += 97)
            diff += abs((int)o1.px[i] - (int)o2.px[i]);
        check(diff == 0, "corner order does not change the result");
    }

    // 5. downscale quality: a halftone screen must not turn into moire
    {
        Img ht(1200, 1700, 3);
        for (int y = 0; y < ht.h; y++)
            for (int x = 0; x < ht.w; x++) {
                int v = ((x % 4 == 0) || (y % 4 == 0)) ? 120 : 240;
                unsigned char* p = ht.at(x, y);
                p[0] = p[1] = p[2] = (unsigned char)v;
            }
        float q[8] = {0, 0, 1199, 0, 1199, 1699, 0, 1699};
        Img small = warpByQuad(ht, q, 300, 425);
        double sum = 0, sq = 0;
        int n = 0;
        for (int y = 100; y < small.h - 100; y++)
            for (int x = 100; x < small.w - 100; x++) {
                double v = small.at(x, y)[0];
                sum += v; sq += v * v; n++;
            }
        double mean = sum / n, var = sq / n - mean * mean;
        printf("downscaled mean %.1f, stddev %.2f\n", mean, sqrt(var));
        check(sqrt(var) < 3.0, "supersampled downscale stays uniform (no moire)");
    }

    // 6. formats: the channel count survives a save/load round trip, and the extension
    //    decides the format on the way out
    {
        Img gray(64, 48, 1);
        for (int y = 0; y < 48; y++)
            for (int x = 0; x < 64; x++) *gray.at(x, y) = (unsigned char)(x * 4);
        Img rgb(64, 48, 3);
        for (int y = 0; y < 48; y++)
            for (int x = 0; x < 64; x++) {
                unsigned char* p = rgb.at(x, y);
                p[0] = (unsigned char)(x * 4); p[1] = 80; p[2] = 160;
            }
        Img alpha(64, 48, 4);
        for (int y = 0; y < 48; y++)
            for (int x = 0; x < 64; x++) {
                unsigned char* p = alpha.at(x, y);
                p[0] = (unsigned char)(x * 4); p[1] = 80; p[2] = 160;
                p[3] = (unsigned char)(y * 5);
            }

        struct Case { const char* ext; int channels; };
        const Case cases[] = {{"png", 1}, {"png", 4}, {"jpg", 3}, {"bmp", 3}, {"tga", 3}};
        for (const Case& c : cases) {
            int fmt = qwFormatFromPath((std::string("x.") + c.ext).c_str());
            if (!qwFormatCanWrite(fmt)) continue;
            const Img& src = c.channels == 1 ? gray : (c.channels == 4 ? alpha : rgb);
            std::string out = (tmp / (std::string("qw_fmt_") + std::to_string(c.channels) + "." +
                                      c.ext)).string();
            bool wrote = saveImageFile(src, out.c_str(), 95);
            Img back = wrote ? loadImageFile(out.c_str()) : Img();
            char what[160];
            snprintf(what, sizeof what, "%s write+read, %d channel(s)", c.ext, c.channels);
            check(wrote && back.ok(), what);
            if (back.ok() && c.ext[0] != 'j') {   // JPEG is lossy, so only its size is checked
                snprintf(what, sizeof what, "%s keeps %d channel(s)", c.ext, c.channels);
                check(back.c == c.channels, what);
            }
        }
        // The default save format follows the source file, and falls back to PNG
        check(qwSaveFormatFor("photo.TIFF") == QW_FMT_TIFF ||
                  !qwFormatCanWrite(QW_FMT_TIFF),
              "a TIFF source keeps TIFF when TIFF can be written");
        check(qwSaveFormatFor("scan.psd") == (qwFormatCanWrite(QW_FMT_PSD) ? QW_FMT_PSD : QW_FMT_PNG),
              "an unwritable source format falls back to PNG");
        check(qwSaveFormatFor("noext") == QW_FMT_PNG, "no extension means PNG");
        check(qwFormatFromPath("a/b/c.JPEG") == QW_FMT_JPEG, "extensions are case-insensitive");
    }

    // 7. detection on a real sample
    if (argc > 1) {
        Img im = loadImageFile(argv[1]);
        if (!im.ok()) { printf("cannot read image: %s\n", argv[1]); fails++; }
        else {
            auto t0 = std::chrono::steady_clock::now();
            float q[8], sc = 0;
            bool ok = detectQuad(im, q, sc);
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            printf("detect %dx%d -> %s confidence %.2f\n", im.w, im.h, ok ? "ok" : "(none)", sc);
            if (ok) {
                printf("corners: (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f), %.0f ms\n",
                       q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], ms);
                Img out = warpByQuad(im, q, 800, 600);
                saveImageFile(out, warpOut.c_str());
                Img ov = im;
                for (int i = 0; i < 4; i++)
                    drawLine(ov, q[i * 2], q[i * 2 + 1],
                             q[((i + 1) % 4) * 2], q[((i + 1) % 4) * 2 + 1], 255, 60, 0, 4);
                for (int i = 0; i < 4; i++) {
                    int cx = (int)q[i * 2], cy = (int)q[i * 2 + 1];
                    for (int oy = -12; oy <= 12; oy++)
                        for (int ox = -12; ox <= 12; ox++) {
                            if (ox * ox + oy * oy > 144) continue;
                            int px = cx + ox, py = cy + oy;
                            if (px < 0 || py < 0 || px >= ov.w || py >= ov.h) continue;
                            unsigned char* p = ov.at(px, py);
                            p[0] = 0; p[1] = 220; p[2] = 255;
                        }
                }
                saveImageFile(ov, ovlOut.c_str());
            }
            check(ok && sc > 0.4f, "detectQuad finds a confident quad");
        }
    }
    // Magnetic corners: a sheet on a dark table, one corner at a known spot. A click a few
    // pixels off must land back on the corner, and a click on plain paper must not move.
    {
        Img page(320, 240, 1);
        for (int y = 0; y < page.h; y++)
            for (int x = 0; x < page.w; x++) {
                const bool in = x >= 60 && x < 260 && y >= 50 && y < 190;
                page.at(x, y)[0] = in ? 245 : 40;
            }
        QwCorners cm;
        buildCorners(page, cm, 1400);
        check(cm.ok() && cm.peak > 0.f, "corner map is built");

        float sx = 66.f, sy = 55.f;
        const bool got = snapToCorner(cm, sx, sy, 14.f, sx, sy);
        check(got, "a corner is found near the page edge");
        check(std::fabs(sx - 60.f) <= 2.5f && std::fabs(sy - 50.f) <= 2.5f, "the point lands on the corner");

        float fx = 160.f, fy = 120.f;   // middle of the paper: nothing to grab
        const float bx = fx, by = fy;
        snapToCorner(cm, fx, fy, 14.f, fx, fy);
        check(fx == bx && fy == by, "flat paper does not move the point");
    }

    // Document cleanup: the three modes have to be visible in the pixels, not just run.
    {
        // A grey page with a black bar and a lamp gradient across it.
        Img shot(240, 180, 1);
        for (int y = 0; y < shot.h; y++)
            for (int x = 0; x < shot.w; x++) {
                const double lamp = 1.0 - 0.35 * (double)x / shot.w;   // light falls off to the right
                const bool ink = y > 70 && y < 90;
                shot.at(x, y)[0] = (unsigned char)((ink ? 40 : 200) * lamp);
            }

        Img col = Img(shot.w, shot.h, 3);
        for (int y = 0; y < shot.h; y++)
            for (int x = 0; x < shot.w; x++)
                for (int k = 0; k < 3; k++) col.at(x, y)[k] = shot.at(x, y)[0];

        Img gray = col;
        qwEnhance(gray, QW_ENH_GRAY);
        check(gray.c == 1, "grayscale drops to one channel");
        check(gray.w == col.w && gray.h == col.h, "grayscale keeps the size");

        Img bw = col;
        qwEnhance(bw, QW_ENH_BW);
        bool binary = true;
        for (size_t i = 0; i < bw.px.size(); i++)
            if (bw.px[i] != 0 && bw.px[i] != 255) binary = false;
        check(bw.c == 1 && binary, "black & white is exactly two values");
        // The bar is ink everywhere: the shadow must not have swallowed it on either side.
        check(bw.at(20, 80)[0] == 0 && bw.at(220, 80)[0] == 0, "the shadow does not erase ink on either edge");
        check(bw.at(20, 20)[0] == 255 && bw.at(220, 20)[0] == 255, "paper stays white on both edges");

        Img flat = col;
        qwEnhance(flat, QW_ENH_SHADOW);
        check(flat.c == 3, "shadow off keeps colour");
        // Left/right paper should end up much closer in brightness than they started.
        const int before = std::abs((int)col.at(20, 20)[0] - (int)col.at(220, 20)[0]);
        const int after = std::abs((int)flat.at(20, 20)[0] - (int)flat.at(220, 20)[0]);
        check(before > 50 && after < 25, "shadow off flattens the lamp gradient");

        // The blur must be wider than the ink, not the other way round: a blur narrower than
        // the black bar would take the bar for background and delete it.
        check((int)flat.at(20, 80)[0] + 40 < (int)flat.at(20, 20)[0],
              "shadow off keeps the ink darker than the paper");

        Img untouched = col;
        qwEnhance(untouched, QW_ENH_OFF);
        check(untouched.px == col.px, "Original leaves the pixels alone");
    }

    // PDF: two pages, right geometry, and a file a viewer will accept (header, xref, EOF).
    {
        Img a(400, 200, 3);
        for (size_t i = 0; i < a.px.size(); i += 3) { a.px[i] = 200; a.px[i + 1] = 60; a.px[i + 2] = 60; }
        Img b(200, 400, 3);
        for (size_t i = 0; i < b.px.size(); i += 3) { b.px[i] = 60; b.px[i + 1] = 200; b.px[i + 2] = 60; }

        std::vector<QwPdfPage> pages;
        for (Img* im : {&a, &b}) {
            QwPdfPage p;
            p.w = im->w;
            p.h = im->h;
            p.c = im->c;
            p.dpi = 200;
            const bool enc = encodeImageToMemory(*im, "jpg", 92, p.jpeg);
            check(enc && !p.jpeg.empty(), "a page encodes to JPEG in memory");
            pages.push_back(std::move(p));
        }

        std::string err;
        std::vector<QwPdfPage> none;
        const std::string emptyPath = scratchPath("qw_no_pages.pdf");
        check(!qwWritePdf(emptyPath.c_str(), none, err), "an empty PDF is refused");

        const std::string pdfPath = scratchPath("qw_two_pages.pdf");
        const bool wrote = qwWritePdf(pdfPath.c_str(), pages, err);
        check(wrote, "two pages are written");
        const std::string all = readAllBytes(pdfPath);
        check(all.rfind("%PDF-1.4", 0) == 0, "PDF starts with a version header");
        check(all.find("/Count 2") != std::string::npos, "PDF says it has two pages");
        check(all.find("%%EOF") != std::string::npos, "PDF ends with the EOF marker");
        check(all.find("startxref") != std::string::npos, "PDF carries an xref offset");
        // 400 x 200 at 200 dpi is 144 x 72 pt.
        check(all.find("/MediaBox [0 0 144.00 72.00]") != std::string::npos,
              "page size follows the resolution");
        check(all.find("/Filter /DCTDecode") != std::string::npos, "pages are embedded as JPEG, not re-encoded twice");
    }

    // A PNG saved with a resolution carries it in a pHYs chunk (portable and macOS alike).
    {
        Img p(64, 64, 3);
        for (size_t i = 0; i < p.px.size(); ++i) p.px[i] = (unsigned char)(i % 255);
        const std::string dpiPath = scratchPath("qw_dpi.png");
        const bool wrote = saveImageFile(p, dpiPath.c_str(), 95, 300);
        check(wrote, "PNG with a resolution is written");
        if (wrote) {
            Img back = loadImageFile(dpiPath.c_str());
            check(back.ok() && back.w == 64, "a PNG with pHYs still opens");
        }
    }

    // Straighten: text drawn at +2.5 degrees must come back level, and the estimate has to say so.
    {
        Img page(600, 800, 1);
        for (int y = 0; y < page.h; y++)
            for (int x = 0; x < page.w; x++) page.at(x, y)[0] = 245;
        const double slope = std::tan(2.5 * 3.14159265358979 / 180.0);
        for (int line = 0; line < 12; ++line) {
            const int y0 = 60 + line * 55;
            for (int x = 80; x < 520; x++) {
                const int yy = y0 + (int)std::lround((x - 80) * slope);
                for (int t = 0; t < 4; t++) {
                    const int y2 = yy + t;
                    if (y2 >= 0 && y2 < page.h) page.at(x, y2)[0] = 40;
                }
            }
        }
        const double skew = qwEstimateSkew(page);
        check(std::fabs(skew - 2.5) <= 0.5, "the skew estimate finds the 2.5° tilt");
        check(std::fabs(qwEstimateSkew(qwRotate(page, -skew))) <= 0.4, "rotating it back leaves it level");

        Img upright = page;
        const QwRefineResult r = qwRefine(upright, QW_REFINE_STRAIGHTEN);
        check(std::fabs(r.skewDeg - 2.5) <= 0.5, "refine reports what it straightened");
        check(std::fabs(qwEstimateSkew(upright)) <= 0.4, "and the page really is level now");

        // A page that is already square must not be turned just for the sake of it.
        Img flat(400, 500, 1);
        for (int y = 0; y < flat.h; y++)
            for (int x = 0; x < flat.w; x++) flat.at(x, y)[0] = 245;
        for (int y = 100; y < 400; y++)
            for (int x = 60; x < 340; x++) flat.at(x, y)[0] = 30;
        const QwRefineResult straight = qwRefine(flat, QW_REFINE_STRAIGHTEN);
        check(std::fabs(straight.skewDeg) < 0.3, "a square page is left alone");
    }

    // Trim: the margin goes, the content stays, and a thin dark sliver goes with it.
    {
        Img page(400, 500, 1);
        for (int y = 0; y < page.h; y++)
            for (int x = 0; x < page.w; x++) page.at(x, y)[0] = 245;
        for (int y = 120; y < 380; y++)
            for (int x = 90; x < 310; x++) page.at(x, y)[0] = 40;
        int cut[4] = {0, 0, 0, 0};
        const bool trimmed = qwTrimMargins(page, 2, cut);
        check(trimmed, "a white margin is trimmed");
        check(cut[0] >= 84 && cut[0] <= 92, "the left margin is cut back to the ink");
        check(cut[1] >= 114 && cut[1] <= 122, "and the top, with a little paper left");
        check(page.w == 400 - cut[0] - cut[2] && page.h == 500 - cut[1] - cut[3],
              "the image is the size the cuts say");
        check(page.at(4, 4)[0] == 40, "content still starts at the new corner");

        Img sliver(400, 500, 1);
        for (int y = 0; y < sliver.h; y++)
            for (int x = 0; x < sliver.w; x++) sliver.at(x, y)[0] = 245;
        for (int y = 0; y < sliver.h; y++)
            for (int x = 0; x < 10; x++) sliver.at(x, y)[0] = 60;
        for (int y = 120; y < 380; y++)
            for (int x = 90; x < 310; x++) sliver.at(x, y)[0] = 40;
        int cut2[4] = {0, 0, 0, 0};
        qwTrimMargins(sliver, 2, cut2);
        check(cut2[0] >= 86, "a thin dark sliver at the edge goes with the margin");

        // a full painted page has nothing to trim
        Img full(200, 200, 1);
        for (size_t i = 0; i < full.px.size(); ++i) full.px[i] = 128;
        int cut3[4] = {0, 0, 0, 0};
        qwTrimMargins(full, 2, cut3);
        check(cut3[0] + cut3[1] + cut3[2] + cut3[3] == 0 || full.w < 200,
              "trimming a uniform page cannot eat it whole");
    }

    // PDF sheet: A4 puts the scan on A4 paper, at the right orientation, with a margin.
    {
        Img img(2000, 2800, 3);
        for (size_t i = 0; i < img.px.size(); ++i) img.px[i] = (unsigned char)(i % 255);
        QwPdfPage p;
        p.w = img.w;
        p.h = img.h;
        p.c = 3;
        p.dpi = 300;
        check(encodeImageToMemory(img, "jpg", 85, p.jpeg), "a page encodes for the sheet test");
        std::vector<QwPdfPage> one{p};

        QwPdfLayout a4;
        a4.size = QW_PDF_A4;
        a4.marginPt = 18;
        std::string err;
        const std::string a4Path = scratchPath("qw_a4.pdf");
        check(qwWritePdfWith(a4Path.c_str(), one, a4, "invoice page", err), "A4 export writes");
        std::string all = readAllBytes(a4Path);
        check(all.find("/MediaBox [0 0 595.28 841.89]") != std::string::npos,
              "the page is A4 in points");
        check(all.find("/Title (invoice page)") != std::string::npos, "the title reaches the info dictionary");
        check(all.find("/Producer (QuadWarp)") != std::string::npos, "and the producer does too");
        check(all.find("/Info 3 0 R") != std::string::npos, "the trailer points at the info object");

        // landscape scan, landscape sheet
        double wPt = 0, hPt = 0;
        qwPdfSheet(QW_PDF_A4, 2800, 2000, wPt, hPt);
        check(wPt > hPt && std::fabs(wPt - 841.89) < 0.1, "a landscape scan gets a landscape sheet");
    }

    // Eight handles: the surface passes through every handle, straight bend points give the
    // plain square-up back, and the corners can be clicked in any order.
    {
        // A source that encodes its own coordinates: R = x / 4, G = y / 4. Whatever the warp
        // samples, the pixel says where it came from.
        Img src(800, 600, 3);
        for (int y = 0; y < src.h; ++y)
            for (int x = 0; x < src.w; ++x) {
                unsigned char* px = src.at(x, y);
                px[0] = (unsigned char)(x / 4);
                px[1] = (unsigned char)(y / 4);
                px[2] = 0;
            }
        float quad[8] = {100, 80, 700, 60, 720, 520, 90, 540};
        float mids[8];
        for (int e = 0; e < 4; ++e) {
            const int n = (e + 1) % 4;
            mids[e * 2] = 0.5f * (quad[e * 2] + quad[n * 2]);
            mids[e * 2 + 1] = 0.5f * (quad[e * 2 + 1] + quad[n * 2 + 1]);
        }

        // straight bend points: the mesh is the square-up again, to within the difference
        // between a bilinear patch and one projective map over the same quad
        Img plain = warpByQuad(src, quad, 300, 200);
        Img straight = warpByMesh(src, quad, mids, 300, 200);
        int worst = 0;
        if (plain.ok() && straight.ok()) {
            for (size_t i = 0; i < plain.px.size(); ++i)
                worst = std::max(worst, std::abs((int)plain.px[i] - (int)straight.px[i]));
        }
        check(plain.ok() && straight.ok(), "both warps produce an image");
        check(worst <= 6, "straight bend points come out the same as the plain square-up");

        // bend the top edge up by 60 px: the middle of the output's top row has to come from
        // that exact point, so the green channel reads (mid.y) / 4
        float bent[8];
        for (int i = 0; i < 8; ++i) bent[i] = mids[i];
        bent[1] -= 60.f;
        Img m = warpByMesh(src, quad, bent, 300, 200);
        bool sampleOk = false;
        int sampledY = -1;
        if (m.ok()) {
            const unsigned char* px = m.at(150, 0);
            sampledY = px[1] * 4;
            sampleOk = std::abs(sampledY - (int)bent[1]) <= 6;
        }
        check(sampleOk, "the bent edge really is where the handle says it is");

        // and the bend has to change something: same handles, one moved, different picture
        bool differs = false;
        if (m.ok() && straight.ok()) {
            for (size_t i = 0; i < m.px.size() && !differs; ++i)
                differs = m.px[i] != straight.px[i];
        }
        check(differs, "bending an edge changes the result");

        // corners clicked in a shuffled order keep their own bend points
        float shuffled[8] = {quad[4], quad[5], quad[0], quad[1], quad[6], quad[7], quad[2], quad[3]};
        float shuffledMids[8] = {mids[4], mids[5], mids[0], mids[1], mids[6], mids[7], mids[2], mids[3]};
        float qo[8], mo[8], ref[8];
        orderHandles(shuffled, shuffledMids, qo, mo);
        orderPoints(shuffled, ref);
        bool sameCorners = true, midsFollow = true;
        for (int i = 0; i < 8; ++i) sameCorners = sameCorners && qo[i] == ref[i];
        for (int e = 0; e < 4; ++e) {
            const int n = (e + 1) % 4;
            midsFollow = midsFollow &&
                         std::fabs(mo[e * 2] - 0.5f * (qo[e * 2] + qo[n * 2])) < 0.001f &&
                         std::fabs(mo[e * 2 + 1] - 0.5f * (qo[e * 2 + 1] + qo[n * 2 + 1])) < 0.001f;
        }
        check(sameCorners, "orderHandles orders the corners like orderPoints");
        check(midsFollow, "and each bend point stays on its own edge");
    }

    // PDF text strings: ASCII stays readable, everything else becomes UTF-16BE, which is the
    // only form a reader decodes on its own. A file name dropped in raw used to read as mojibake.
    {
        check(qwPdfTextString("invoice page") == "(invoice page)", "plain ASCII stays a literal");
        check(qwPdfTextString("a(b)\\c") == "(a\\(b\\)\\\\c)", "the three specials are escaped");
        check(qwPdfTextString("\u4e2d\u6587") == "<FEFF4E2D6587>", "Chinese becomes UTF-16BE with a BOM");
        check(qwPdfTextString("\U0001F600") == "<FEFFD83DDE00>", "an emoji becomes a surrogate pair");
        check(qwPdfTextString(std::string("ok\xff")) == "<FEFF006F006BFFFD>",
              "a byte that is not UTF-8 becomes one replacement character, not a lost name");
        std::string err;
        Img img(640, 480, 3);
        for (size_t i = 0; i < img.px.size(); ++i) img.px[i] = (unsigned char)(i * 7 % 255);
        QwPdfPage page;
        page.w = img.w;
        page.h = img.h;
        page.dpi = 300;
        const bool enc = encodeImageToMemory(img, "jpg", 85, page.jpeg);
        QwPdfLayout fit;
        fit.size = QW_PDF_FIT;
        const std::string zhTitlePath = scratchPath("qw_zh_title.pdf");
        check(enc && qwWritePdfWith(zhTitlePath.c_str(), {page}, fit, "\u626b\u63cf\u4ef6", err),
              "a PDF with a Chinese title writes");
        const std::string all = readAllBytes(zhTitlePath);
        check(all.find("/Title <FEFF") != std::string::npos, "and the title is the hex form, not raw bytes");
        check(all.find("/Title (") == std::string::npos, "no literal title is left behind");
    }

    // Saving presets: the numbers behind the three names, and the bytes they actually produce.
    {
        check(qwQualityJpeg(QW_QUAL_HIGH) == 92, "High is 92");
        check(qwQualityJpeg(QW_QUAL_BALANCED) == 82, "Balanced is 82");
        check(qwQualityJpeg(QW_QUAL_SMALL) == 70, "Small is 70");
        check(qwQualityJpeg(-5) == 92 && qwQualityJpeg(99) == 92, "a preset out of range reads as High");
        check(std::string(qwQualityLabel(QW_QUAL_SMALL)) == "Small", "the label is the word the UI shows");

        // A noisy page is the case where the preset has something to do; a flat one is not.
        Img noise(600, 400, 3);
        unsigned int seed = 12345;
        for (size_t i = 0; i < noise.px.size(); ++i) {
            seed = seed * 1664525u + 1013904223u;
            noise.px[i] = (unsigned char)(120 + ((seed >> 16) & 63));
        }
        std::vector<unsigned char> small, balanced, high;
        check(encodeImageToMemory(noise, "jpg", qwQualityJpeg(QW_QUAL_SMALL), small), "Small encodes");
        check(encodeImageToMemory(noise, "jpg", qwQualityJpeg(QW_QUAL_BALANCED), balanced), "Balanced encodes");
        check(encodeImageToMemory(noise, "jpg", qwQualityJpeg(QW_QUAL_HIGH), high), "High encodes");
        check(small.size() < balanced.size(), "Small is smaller than Balanced");
        check(balanced.size() < high.size(), "Balanced is smaller than High");
    }

    // The ledger keeps the corners a page was left with, next to the result it produced.
    {
        printf("-- remembered corners --\n");
        std::error_code ec;
        const std::string src = scratchPath("crop_unit_src.jpg");
        {
            std::ofstream out(fs::u8path(src), std::ios::binary);
            out << "not really a jpeg";
        }
        // A ledger written by an older build has only two fields and must still parse. The store
        // is read once per process, so this has to be on disk before anything else touches it.
        const std::string legacy = scratchPath("crop_unit_legacy.jpg");
        const std::string legacyOut = legacy + ".png";
        {
            std::ofstream out(fs::u8path(qwProgressFilePath()), std::ios::binary);
            out << legacy << '\t' << legacyOut << '\n';
        }
        {
            std::ofstream out(fs::u8path(legacy), std::ios::binary);
            out << "src";
        }
        {
            std::ofstream out(fs::u8path(legacyOut), std::ios::binary);
            out << "result";
        }
        check(qwProgressDone(legacy), "a two-field row is still a done mark");
        QwCropRecord none;
        check(!qwProgressCrop(legacy, &none), "and it simply has no corners");

        QwCropRecord gone;
        check(!qwProgressCrop(src, &gone), "no record before one is written");

        QwCropRecord rec;
        rec.imgW = 2480;
        rec.imgH = 3508;
        rec.mtime = qwFileStamp(src);
        for (int i = 0; i < 8; i++) rec.pts[i] = 10.5f * (float)i + 0.25f;
        rec.mids[0] = -12.75f;
        rec.mids[5] = 3.5f;
        qwProgressCropSave(src, rec);

        QwCropRecord back;
        check(qwProgressCrop(src, &back), "the record comes back");
        check(back.imgW == 2480 && back.imgH == 3508, "the size survives");
        check(back.mtime == rec.mtime, "the modification time survives");
        bool same = true;
        for (int i = 0; i < 8; i++) {
            if (std::fabs(back.pts[i] - rec.pts[i]) > 0.01f) same = false;
            if (std::fabs(back.mids[i] - rec.mids[i]) > 0.01f) same = false;
        }
        check(same, "every corner and every bend survives the round trip");

        // the crop fields share a line with the result path: writing one keeps the other
        qwProgressMark(src, "");
        check(qwProgressDone(src), "the result mark still lands on the same row");
        QwCropRecord again;
        check(qwProgressCrop(src, &again) && again.imgW == 2480, "the corners are still there");

        // a row can be sent back to the queue: the mark becomes a tombstone, so a result file
        // still sitting next to the source does not tick the row off again on the next open
        qwProgressForget(src);
        check(!qwProgressDone(src), "a forgotten row is not done any more");
        qwProgressForget(src);
        check(!qwProgressDone(src), "forgetting it twice is the same as once");
        qwProgressMark(src, "");
        check(qwProgressDone(src), "and saving it again ticks it off");

        for (const auto& p : {src, legacy, legacyOut, qwProgressFilePath()})
            fs::remove(fs::u8path(p), ec);
    }


    // -- name order the way a person reads a folder: scan 2 before scan 10 --
    {
        printf("\n-- folder order --\n");
        check(qwNaturalLess("scan 2.jpg", "scan 10.jpg"), "2 comes before 10");
        check(!qwNaturalLess("scan 10.jpg", "scan 2.jpg"), "and not the other way round");
        check(qwNaturalLess("007.jpg", "8.jpg"), "leading zeros do not change the number");
        check(!qwNaturalLess("7.jpg", "007.jpg") && !qwNaturalLess("007.jpg", "7.jpg"),
              "7 and 007 are the same number, so neither is less");
        check(qwNaturalLess("Scan 3.JPG", "scan 4.jpg"), "case does not decide the order");
        check(qwNaturalLess("page9.jpg", "page10.jpg"), "a number at the end still counts as a number");
        check(qwNaturalLess("a1b10.jpg", "a1b9.jpg") == false, "the run after the second number too");
        check(qwNaturalLess("a1b9.jpg", "a1b10.jpg"), "a1b9 before a1b10");
        check(qwNaturalLess("page.jpg", "page2.jpg"), "a name with no number sorts first");
        check(qwNaturalLess("scan 1.jpg", "scan 1 (2).jpg") != qwNaturalLess("scan 1 (2).jpg", "scan 1.jpg"),
              "a copy next to its original still has one order, not both");

        // and the folder listing uses it
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path(ec) / "qw_order_dir";
        fs::create_directories(dir, ec);
        const std::vector<std::string> names = {"p1.jpg", "p10.jpg", "p2.jpg", "p20.jpg", "p3.jpg"};
        for (const auto& n : names) {
            std::ofstream f(dir / n, std::ios::binary);
            f << "x";
        }
        std::vector<std::string> found;
        std::vector<std::string> inputs{dir.u8string()};
        check(qwCollectImages(inputs, found) && found.size() == 5, "the folder lists five images");
        if (found.size() == 5) {
            const std::string want = "p1.jpg,p2.jpg,p3.jpg,p10.jpg,p20.jpg";
            std::string got;
            for (size_t i = 0; i < found.size(); i++) {
                if (i) got += ",";
                got += fs::u8path(found[i]).filename().u8string();
            }
            if (got != want) printf("     order was %s\n", got.c_str());
            check(got == want, "and in the order the scanner produced them");
        }
        for (const auto& n : names) fs::remove(dir / n, ec);
        fs::remove(dir, ec);
    }


    // -- a folder's habits: one line each, in one file next to the settings --
    {
        printf("\n-- folder habits --\n");
        std::error_code hec;
        fs::remove(fs::u8path(qwHabitPath()), hec);
        QwHabit h;
        check(!qwHabitLoad("/nowhere/at/all", &h), "a folder nobody taught has no habit");
        check(qwHabitSave("/nowhere/at/all", 1, 0, 200), "teaching it writes the file");
        check(fs::exists(fs::u8path(qwHabitPath()), hec), "which lands next to the settings");
        check(qwHabitLoad("/nowhere/at/all", &h) && h.valid, "and it reads back");
        check(h.sheet == 1 && h.quality == 0 && h.dpi == 200, "with the three it was given");

        check(qwHabitSave("/somewhere/else", 2, 1, 600), "a second folder gets its own line");
        check(qwHabitLoad("/nowhere/at/all", &h) && h.dpi == 200, "the first one is untouched");
        check(qwHabitLoad("/somewhere/else", &h) && h.dpi == 600 && h.sheet == 2,
              "and the second reads its own");

        check(qwHabitSave("/nowhere/at/all", 0, 2, 300), "teaching the first one again");
        check(qwHabitLoad("/nowhere/at/all", &h) && h.sheet == 0 && h.quality == 2 && h.dpi == 300,
              "replaces its line instead of adding a second");
        {
            std::ifstream in(fs::u8path(qwHabitPath()), std::ios::binary);
            int lines = 0;
            std::string line;
            while (std::getline(in, line)) lines++;
            check(lines == 2, "two folders, two lines");
        }
        check(!qwHabitSave("", 1, 1, 300), "an empty folder path is refused");
        fs::remove(fs::u8path(qwHabitPath()), hec);
    }

    // -- one TIFF holding several pages: the container the scanner world hands over --
    {
        printf("\n-- multi-page TIFF --\n");
        namespace fs = std::filesystem;
        std::error_code ec;
        const std::string path = (fs::temp_directory_path(ec) / "qw_pages.tif").u8string();
        fs::remove(fs::u8path(path), ec);

        Img a(64, 48, 3);
        for (size_t i = 0; i < a.px.size(); i++) a.px[i] = (unsigned char)(i * 7 % 251);
        Img b(32, 16, 1);
        for (size_t i = 0; i < b.px.size(); i++) b.px[i] = (unsigned char)(i * 3 % 200);
        Img c(10, 10, 3);
        for (size_t i = 0; i < c.px.size(); i++) c.px[i] = 128;
        std::vector<Img> pages{a, b, c};

        std::string err;
        check(qwWriteTiffMulti(path.c_str(), pages, 300, err), "three pages are written as one TIFF");
        if (!err.empty()) printf("     error: %s\n", err.c_str());

        const std::string all = readAllBytes(path);
        const std::vector<unsigned char> bytes(all.begin(), all.end());
        check(bytes.size() > 8 && bytes[0] == 'I' && bytes[1] == 'I', "it starts like a little-endian TIFF");
        const int magic = bytes.size() > 4 ? (bytes[2] | (bytes[3] << 8)) : 0;
        check(magic == 42, "with the TIFF magic number");

        // Walk the IFD chain the way a reader does: how many pages, and are the fields right?
        auto u16 = [&](size_t at) {
            return (int)((unsigned char)bytes[at] | ((unsigned char)bytes[at + 1] << 8));
        };
        auto u32 = [&](size_t at) {
            return (long long)((unsigned char)bytes[at] | ((unsigned char)bytes[at + 1] << 8) |
                               ((unsigned char)bytes[at + 2] << 16) |
                               ((long long)(unsigned char)bytes[at + 3] << 24));
        };
        size_t ifd = (size_t)u32(4);
        int count = 0, pagesSeen = 0;
        bool fieldsOk = true;
        long long stripBytes = 0;
        while (ifd + 2 <= bytes.size() && count < 100) {
            const int n = u16(ifd);
            for (int i = 0; i < n; i++) {
                const size_t e = ifd + 2 + (size_t)i * 12;
                if (e + 12 > bytes.size()) { fieldsOk = false; break; }
                const int tag = u16(e);
                const int value = (int)u32(e + 8);
                if (tag == 256 && count == 0 && value != 64) fieldsOk = false;
                if (tag == 257 && count == 0 && value != 48) fieldsOk = false;
                if (tag == 259 && value != 1) fieldsOk = false;      // uncompressed
                if (tag == 277 && count == 1 && value != 1) fieldsOk = false;   // the gray page
                if (tag == 279 && count == 0) stripBytes = u32(e + 8);
            }
            pagesSeen++;
            const long long next = u32(ifd + 2 + (size_t)n * 12);
            count++;
            if (next <= 0) break;
            ifd = (size_t)next;
        }
        check(pagesSeen == 3, "the chain holds three pages");
        check(fieldsOk, "the first page keeps its size, and nothing is compressed");
        check(stripBytes == 64LL * 48 * 3, "the strip is exactly the pixels of the first page");

        // and a reader agrees: the first page comes back with the same pixels
        Img back = loadImageFile(path.c_str());
        check(back.ok() && back.w == 64 && back.h == 48 && back.c == 3,
              "the first page reads back at its own size");
        bool same = back.ok();
        for (size_t i = 0; same && i < a.px.size(); i += 97)
            if (back.px[i] != a.px[i]) same = false;
        check(same, "with the pixels that went in");

        // a gray page stays gray, and a page that is not an image is refused
        std::vector<Img> onlyGray{b};
        const std::string gpath = (fs::temp_directory_path(ec) / "qw_gray.tif").u8string();
        check(qwWriteTiffMulti(gpath.c_str(), onlyGray, 300, err), "a gray page is written too");
        Img g = loadImageFile(gpath.c_str());
        check(g.ok() && g.c == 1 && g.w == 32, "and reads back as one channel");
        std::vector<Img> none{Img()};
        check(!qwWriteTiffMulti(gpath.c_str(), none, 300, err) && !err.empty(),
              "an empty image is refused with a reason");

        // the portable back end has no stb TIFF decoder, so the reader has to stand on its own:
        // this is the assertion that also covers Windows and Linux, where ImageIO is not there
        Img rp;
        int rpages = 0;
        check(qwReadTiffPage(path.c_str(), 0, rp, &rpages) && rpages == 3,
              "our reader counts three pages in the file we just wrote");
        check(rp.ok() && rp.w == 64 && rp.h == 48 && rp.c == 3, "and returns page one at its own size");
        bool rsame = rp.ok();
        for (size_t i = 0; rsame && i < a.px.size(); i += 53)
            if (rp.px[i] != a.px[i]) rsame = false;
        check(rsame, "with the pixels that went in");
        Img rp2;
        check(qwReadTiffPage(path.c_str(), 2, rp2, &rpages) && rp2.ok() && rp2.w == 10,
              "page three comes back by index");
        Img rg;
        check(qwReadTiffPage(gpath.c_str(), 0, rg, &rpages) && rg.ok() && rg.c == 1 && rpages == 1,
              "a gray page reads back as one channel");
        Img past;
        check(!qwReadTiffPage(path.c_str(), 9, past, &rpages) && rpages == 3,
              "a page past the end fails but still reports the count");
        check(!qwReadTiffPage("no-such-file.tif", 0, past, &rpages) && rpages == 0,
              "a missing file is not a TIFF");

        // a PackBits file, laid out by hand: this is what a fax-shaped TIFF looks like
        std::string pberr;
        const std::string pbpath = (fs::temp_directory_path(ec) / "qw_packbits.tif").u8string();
        {
            std::vector<unsigned char> t;
            auto put8 = [&](unsigned v) { t.push_back((unsigned char)v); };
            auto put16 = [&](unsigned v) { put8(v & 0xFF); put8((v >> 8) & 0xFF); };
            auto put32 = [&](unsigned v) { put8(v & 0xFF); put8((v >> 8) & 0xFF);
                                           put8((v >> 16) & 0xFF); put8((v >> 24) & 0xFF); };
            const unsigned char pixels[8] = {10, 20, 30, 40, 50, 60, 70, 80};
            put8('I'); put8('I'); put16(42); put32(8);
            // one strip: literal run of 8 bytes, so the data is 8 + the run header
            const size_t pixAt = 8 + 2 + 8 * 12 + 4;   // after the IFD and its next pointer
            put16(8);                                              // eight entries
            // 256 width, 257 height, 258 bits, 259 compression, 262 photometric, 273 offset, 277 spp, 279 count
            const unsigned tags[8] = {256, 257, 258, 259, 262, 273, 277, 279};
            const unsigned vals[8] = {4, 2, 8, 32773, 1, (unsigned)pixAt, 1, 9};
            for (int i = 0; i < 8; i++) {
                put16(tags[i]); put16(3); put32(1); put16(vals[i]); put16(0);
            }
            put32(0);
            put8(7);
            for (unsigned char v : pixels) put8(v);
            FILE* f = fopen(pbpath.c_str(), "wb");
            if (f) {
                fwrite(t.data(), 1, t.size(), f);
                fclose(f);
            }
        }
        Img pbp;
        check(qwReadTiffPage(pbpath.c_str(), 0, pbp, &rpages) && pbp.ok() && pbp.w == 4 && pbp.h == 2,
              "a PackBits TIFF is unpacked, four by two");
        check(pbp.ok() && pbp.px.size() == 8 && pbp.px[0] == 10 && pbp.px[7] == 80,
              "and its pixels come out in order");
        fs::remove(fs::u8path(pbpath), ec);

        for (const auto& p : {path, gpath}) fs::remove(fs::u8path(p), ec);
    }

    printf("\n%s (%d failed)\n", fails ? "FAILED" : "all passed", fails);
    return fails ? 1 : 0;
}
