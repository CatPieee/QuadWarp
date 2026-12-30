#include "qw_enhance.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

inline unsigned char clamp8(double v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (unsigned char)(v + 0.5);
}

// Rec. 601 luma, the weighting the rest of the app already uses.
inline int luma(const unsigned char* p) { return (p[0] * 299 + p[1] * 587 + p[2] * 114) / 1000; }

Img grayOf(const Img& src) {
    if (src.c == 1) return src;
    Img g(src.w, src.h, 1);
    for (int y = 0; y < src.h; ++y) {
        const unsigned char* s = src.row(y);
        unsigned char* d = g.row(y);
        for (int x = 0; x < src.w; ++x) d[x] = (unsigned char)luma(s + (size_t)x * src.c);
    }
    return g;
}

// Summed-area tables, one entry per pixel plus a zero row and column: local mean and local
// deviation in four lookups, which is what makes a per-pixel threshold affordable.
struct Integral {
    int w = 0, h = 0;
    std::vector<double> s, q;

    void build(const Img& g) {
        w = g.w;
        h = g.h;
        s.assign((size_t)(w + 1) * (h + 1), 0.0);
        q.assign((size_t)(w + 1) * (h + 1), 0.0);
        for (int y = 0; y < h; ++y) {
            const unsigned char* row = g.row(y);
            double rs = 0, rq = 0;
            for (int x = 0; x < w; ++x) {
                const double v = row[x];
                rs += v;
                rq += v * v;
                const size_t i = (size_t)(y + 1) * (w + 1) + (x + 1);
                s[i] = s[i - (w + 1)] + rs;
                q[i] = q[i - (w + 1)] + rq;
            }
        }
    }
    double box(const std::vector<double>& t, int x0, int y0, int x1, int y1) const {
        const size_t a = (size_t)y0 * (w + 1) + x0, b = (size_t)y0 * (w + 1) + x1;
        const size_t c = (size_t)y1 * (w + 1) + x0, d = (size_t)y1 * (w + 1) + x1;
        return t[d] - t[b] - t[c] + t[a];
    }
};

// Brightness of the paper itself: the level three quarters of the pixels sit below. On a
// document the paper is most of the frame, so this follows the lamp rather than the ink.
// It exists because Sauvola alone turns a large solid black area white -- inside it the local
// deviation is zero, the threshold collapses to 0.66 of the area's own brightness, and the
// area classifies as paper. Anything below a fraction of the paper level is ink regardless.
double paperLevel(const Img& g) {
    double hist[256] = {0};
    for (int y = 0; y < g.h; ++y) {
        const unsigned char* row = g.row(y);
        for (int x = 0; x < g.w; ++x) hist[row[x]] += 1.0;
    }
    const double want = (double)g.w * g.h * 0.75;
    double seen = 0;
    for (int i = 0; i < 256; ++i) {
        seen += hist[i];
        if (seen >= want) return i;
    }
    return 200;
}

// Sauvola: t = m * (1 + k * (sd / R - 1)). On paper, sd is small, so the threshold sits a
// little under the local brightness; a shadow across the page lowers m and sd together and
// the type stays black instead of the whole half-page turning to ink.
Img sauvola(const Img& g, int radius, double k, double inkFloor) {
    Integral in;
    in.build(g);
    Img out(g.w, g.h, 1);
    radius = std::max(1, radius);
    const double R = 128.0;
    for (int y = 0; y < g.h; ++y) {
        const int y0 = std::max(0, y - radius), y1 = std::min(g.h, y + radius + 1);
        unsigned char* d = out.row(y);
        for (int x = 0; x < g.w; ++x) {
            const int x0 = std::max(0, x - radius), x1 = std::min(g.w, x + radius + 1);
            const double n = (double)(x1 - x0) * (double)(y1 - y0);
            const double m = in.box(in.s, x0, y0, x1, y1) / n;
            const double e2 = in.box(in.q, x0, y0, x1, y1) / n;
            const double sd = std::sqrt(std::max(0.0, e2 - m * m));
            const double t = m * (1.0 + k * (sd / R - 1.0));
            const double v = g.row(y)[x];
            d[x] = (v <= t || v < inkFloor) ? 0 : 255;
        }
    }
    return out;
}

// Box blur per channel, separable, via the same summed-area trick.
Img boxBlur(const Img& src, int radius) {
    Img out(src.w, src.h, src.c);
    std::vector<double> t((size_t)(src.w + 1) * (src.h + 1));
    radius = std::max(1, radius);
    for (int ch = 0; ch < src.c; ++ch) {
        std::fill(t.begin(), t.end(), 0.0);
        for (int y = 0; y < src.h; ++y) {
            const unsigned char* row = src.row(y);
            double rs = 0;
            for (int x = 0; x < src.w; ++x) {
                rs += row[(size_t)x * src.c + ch];
                const size_t i = (size_t)(y + 1) * (src.w + 1) + (x + 1);
                t[i] = t[i - (src.w + 1)] + rs;
            }
        }
        for (int y = 0; y < src.h; ++y) {
            const int y0 = std::max(0, y - radius), y1 = std::min(src.h, y + radius + 1);
            unsigned char* d = out.row(y);
            for (int x = 0; x < src.w; ++x) {
                const int x0 = std::max(0, x - radius), x1 = std::min(src.w, x + radius + 1);
                const double n = (double)(x1 - x0) * (double)(y1 - y0);
                const double sum = t[(size_t)y1 * (src.w + 1) + x1] -
                                   t[(size_t)y0 * (src.w + 1) + x1] -
                                   t[(size_t)y1 * (src.w + 1) + x0] +
                                   t[(size_t)y0 * (src.w + 1) + x0];
                d[(size_t)x * src.c + ch] = clamp8(sum / n);
            }
        }
    }
    return out;
}

}  // namespace

void qwSharpen(Img& img, float amount) {
    if (!img.ok() || amount <= 0.f) return;
    const Img blur = boxBlur(img, 1);
    const int n = img.w * img.h * img.c;
    for (int i = 0; i < n; ++i) {
        const double v = img.px[i];
        const double b = blur.px[i];
        img.px[i] = clamp8(v + amount * (v - b));
    }
}

void qwEnhance(Img& img, int mode) {
    if (!img.ok() || mode == QW_ENH_OFF) return;
    switch (mode) {
        case QW_ENH_GRAY: {
            Img g = grayOf(img);
            qwSharpen(g, 0.5f);
            img = std::move(g);
            break;
        }
        case QW_ENH_BW: {
            const int r = std::max(3, std::min(img.w, img.h) / 25);
            const Img gray = grayOf(img);
            const double floor = std::max(40.0, 0.42 * paperLevel(gray));
            Img g = sauvola(gray, r, 0.34, floor);
            img = std::move(g);
            break;
        }
        case QW_ENH_SHADOW: {
            // Background = a heavily blurred copy. Dividing by it removes the lamp gradient
            // and the vignetting; the type survives because it is small compared to the blur.
            // The radius has to be bigger than anything that is meant to survive: a blur
            // narrower than a stamp or a thick rule treats it as background and erases it.
            // An eighth of the long edge still follows a lamp gradient smoothly.
            const int r = std::max(12, std::max(img.w, img.h) / 8);
            const Img bg = boxBlur(img, r);
            const int n = img.w * img.h * img.c;
            for (int i = 0; i < n; ++i) {
                const double p = img.px[i];
                const double b = std::max(8.0, (double)bg.px[i]);
                img.px[i] = clamp8(p * 235.0 / b);      // 235, not 255: keeps highlights off the clip
            }
            qwSharpen(img, 0.45f);
            break;
        }
        default: break;
    }
}

const char* qwEnhanceLabel(int mode) {
    switch (mode) {
        case QW_ENH_GRAY: return "Grayscale";
        case QW_ENH_BW: return "Black & white";
        case QW_ENH_SHADOW: return "Shadow off";
        default: return "Original";
    }
}
