#include "qw_refine.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

const double kPi = 3.14159265358979323846;

Img grayOf(const Img& src) {
    if (src.c == 1) return src;
    Img g(src.w, src.h, 1);
    const int c = src.c;
    for (int y = 0; y < src.h; ++y) {
        const unsigned char* s = src.row(y);
        unsigned char* d = g.row(y);
        for (int x = 0; x < src.w; ++x) {
            const unsigned char* p = s + (size_t)x * c;
            const int lum = p[0] * 299 + p[1] * 587 + (c > 2 ? p[2] : p[1]) * 114;
            d[x] = (unsigned char)(lum / 1000);
        }
    }
    return g;
}

// Paper brightness: three quarters of the pixels are at or below it. On a document the page
// fills the frame, so this follows the lamp, not the ink.
int paperLevel(const Img& g) {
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

// Nearest-neighbour shrink, for measurement only: the estimate does not need full resolution.
Img shrink(const Img& g, int maxSide) {
    const int longSide = std::max(g.w, g.h);
    if (longSide <= maxSide || g.w < 2 || g.h < 2) return g;
    const double s = (double)maxSide / longSide;
    Img out(std::max(1, (int)std::lround(g.w * s)), std::max(1, (int)std::lround(g.h * s)), 1);
    for (int y = 0; y < out.h; ++y) {
        const int sy = std::min(g.h - 1, (int)((long long)y * g.h / out.h));
        const unsigned char* row = g.row(sy);
        unsigned char* d = out.row(y);
        for (int x = 0; x < out.w; ++x)
            d[x] = row[std::min(g.w - 1, (int)((long long)x * g.w / out.w))];
    }
    return out;
}

// Mean and range of a line, without copying it out.
void lineStats(const Img& g, bool vertical, int at, double& mean, int& lo, int& hi) {
    const int n = vertical ? g.h : g.w;
    double sum = 0;
    lo = 255;
    hi = 0;
    for (int i = 0; i < n; ++i) {
        const int v = vertical ? g.row(i)[at] : g.row(at)[i];
        sum += v;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    mean = n > 0 ? sum / n : 0;
}

inline void bilinear(const Img& src, double sx, double sy, unsigned char* out) {
    const int x0 = (int)std::floor(sx), y0 = (int)std::floor(sy);
    const double fx = sx - x0, fy = sy - y0;
    const int x1 = std::min(src.w - 1, x0 + 1), y1 = std::min(src.h - 1, y0 + 1);
    const unsigned char* r0 = src.row(y0);
    const unsigned char* r1 = src.row(y1);
    for (int k = 0; k < src.c; ++k) {
        const double a = r0[(size_t)x0 * src.c + k], b = r0[(size_t)x1 * src.c + k];
        const double c = r1[(size_t)x0 * src.c + k], d = r1[(size_t)x1 * src.c + k];
        const double v = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
        out[k] = (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v + 0.5));
    }
}

}  // namespace

const char* qwRefineLabel(int mode) {
    switch (mode) {
        case QW_REFINE_STRAIGHTEN: return "Straighten";
        case QW_REFINE_STRAIGHTEN_TRIM: return "Straighten + trim";
        default: return "Off";
    }
}

double qwEstimateSkew(const Img& img, double maxDeg) {
    if (!img.ok()) return 0;
    const Img g = shrink(grayOf(img), 640);
    if (g.w < 24 || g.h < 24) return 0;

    const int paper = paperLevel(g);
    const double ink = 0.55 * paper;   // clearly darker than the page

    std::vector<float> xs, ys;
    xs.reserve((size_t)g.w * g.h / 8);
    ys.reserve((size_t)g.w * g.h / 8);
    for (int y = 0; y < g.h; ++y) {
        const unsigned char* row = g.row(y);
        for (int x = 0; x < g.w; ++x) {
            if (row[x] < ink) {
                xs.push_back((float)x);
                ys.push_back((float)y);
            }
        }
    }
    if (xs.size() < 400) return 0;   // blank page: nothing to measure

    std::vector<double> hist((size_t)g.h * 2 + 8);
    double bestScore = -1, bestAngle = 0;
    for (double a = -maxDeg; a <= maxDeg + 1e-9; a += 0.2) {
        const double rad = a * kPi / 180.0, cs = std::cos(rad), sn = std::sin(rad);
        std::fill(hist.begin(), hist.end(), 0.0);
        for (size_t i = 0; i < xs.size(); ++i) {
            const double yy = ys[i] * cs - xs[i] * sn;
            const int bin = (int)std::lround(yy) + g.h;
            if (bin >= 0 && bin < (int)hist.size()) hist[(size_t)bin] += 1.0;
        }
        // Aligned rows give few deep peaks: the sum of squared neighbour differences is maximal
        // exactly when the ink stacks into lines instead of smearing across them.
        double score = 0;
        for (size_t i = 1; i < hist.size(); ++i) {
            const double d = hist[i] - hist[i - 1];
            score += d * d;
        }
        if (score > bestScore) {
            bestScore = score;
            bestAngle = a;
        }
    }
    return bestAngle;
}

Img qwRotate(const Img& src, double deg) {
    if (!src.ok() || std::fabs(deg) < 1e-6) return src;
    const double rad = -deg * kPi / 180.0;   // turn the picture back by `deg`
    const double cs = std::cos(rad), sn = std::sin(rad);
    const double cx = (src.w - 1) * 0.5, cy = (src.h - 1) * 0.5;
    Img out(src.w, src.h, src.c);
    for (int y = 0; y < src.h; ++y) {
        unsigned char* d = out.row(y);
        const double dy = y - cy;
        for (int x = 0; x < src.w; ++x) {
            const double dx = x - cx;
            const double sx = cx + dx * cs - dy * sn;
            const double sy = cy + dx * sn + dy * cs;
            if (sx < 0 || sy < 0 || sx > src.w - 1 || sy > src.h - 1) {
                std::fill(d + (size_t)x * src.c, d + (size_t)x * src.c + src.c, (unsigned char)255);
            } else {
                bilinear(src, sx, sy, d + (size_t)x * src.c);
            }
        }
    }
    return out;
}

bool qwTrimMargins(Img& img, int inset, int cut[4]) {
    if (!img.ok()) return false;
    const Img g = grayOf(img);
    const int paper = paperLevel(g);
    if (cut) cut[0] = cut[1] = cut[2] = cut[3] = 0;

    // A line is a candidate for the knife when it is flat (one colour across) and either looks
    // like paper or is a thin dark sliver -- a fold shadow. A thick dark block (a stamp, a photo
    // in the corner) is flat too, and must not be eaten, so flatness alone is not enough.
    auto flat = [](int lo, int hi) { return hi - lo <= 28; };
    auto trimmable = [&](bool vertical, int at, int already) {
        double mean;
        int lo, hi;
        lineStats(g, vertical, at, mean, lo, hi);
        if (!flat(lo, hi)) return false;
        const bool paperish = std::fabs(mean - paper) <= 45;
        return paperish || already < 24;
    };

    const int maxCutY = std::max(0, g.h / 3), maxCutX = std::max(0, g.w / 3);
    int t = 0, b = 0, l = 0, r = 0;
    while (t < maxCutY && trimmable(false, t, t)) ++t;
    while (b < maxCutY && trimmable(false, g.h - 1 - b, b)) ++b;
    while (l < maxCutX && trimmable(true, l, l)) ++l;
    while (r < maxCutX && trimmable(true, g.w - 1 - r, r)) ++r;

    // keep a little paper: a scan cut to the exact ink line looks broken
    t = t > inset ? t - inset : 0;
    b = b > inset ? b - inset : 0;
    l = l > inset ? l - inset : 0;
    r = r > inset ? r - inset : 0;

    const int newW = img.w - l - r, newH = img.h - t - b;
    if (newW < 32 || newH < 32) return false;
    if (l + r + t + b < 4) return false;

    Img out(newW, newH, img.c);
    for (int y = 0; y < newH; ++y)
        std::memcpy(out.row(y), img.row(y + t) + (size_t)l * img.c, (size_t)newW * img.c);
    img = std::move(out);
    if (cut) { cut[0] = l; cut[1] = t; cut[2] = r; cut[3] = b; }
    return true;
}

QwRefineResult qwRefine(Img& img, int mode) {
    QwRefineResult out;
    if (!img.ok() || mode == QW_REFINE_OFF) return out;

    if (mode == QW_REFINE_STRAIGHTEN || mode == QW_REFINE_STRAIGHTEN_TRIM) {
        const double skew = qwEstimateSkew(img, 6.0);
        if (std::fabs(skew) >= 0.25) {   // below that the resampling costs more than it fixes
            img = qwRotate(img, -skew);   // turn the picture back by what it was off
            out.skewDeg = skew;
        }
    }
    if (mode == QW_REFINE_STRAIGHTEN_TRIM) {
        int cut[4] = {0, 0, 0, 0};
        if (qwTrimMargins(img, 2, cut)) {
            out.cutL = cut[0];
            out.cutT = cut[1];
            out.cutR = cut[2];
            out.cutB = cut[3];
        }
    }
    return out;
}
