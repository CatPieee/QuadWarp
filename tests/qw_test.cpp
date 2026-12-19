// Algorithm regression test, command-line only (not part of the app).
#include "qw_core.h"
#include "qw_io.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <chrono>
#include <string>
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

    printf("\n%s (%d failed)\n", fails ? "FAILED" : "all passed", fails);
    return fails ? 1 : 0;
}
