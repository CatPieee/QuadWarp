#include "qw_core.h"
#include <cmath>
#include <algorithm>
#include <cstring>
#include <queue>
#include <array>
#include <cstdio>
#include <cstdlib>

static bool qwDebug() {
    static int d = -1;
    if (d < 0) d = getenv("QW_DEBUG") ? 1 : 0;
    return d == 1;
}

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

struct Pt { float x = 0, y = 0; };
typedef std::vector<unsigned char> Mask;   // 0 / 255

// ---------------------------------------------------------------- basics

void orderPoints(const float in[8], float out[8]) {
    Pt p[4];
    for (int i = 0; i < 4; i++) { p[i].x = in[i * 2]; p[i].y = in[i * 2 + 1]; }
    float cx = 0, cy = 0;
    for (int i = 0; i < 4; i++) { cx += p[i].x; cy += p[i].y; }
    cx /= 4; cy /= 4;

    // Sort by polar angle, which is clockwise in screen coordinates
    int idx[4] = {0, 1, 2, 3};
    float ang[4];
    for (int i = 0; i < 4; i++) ang[i] = atan2f(p[i].y - cy, p[i].x - cx);
    std::sort(idx, idx + 4, [&](int a, int b) { return ang[a] < ang[b]; });

    Pt s[4];
    for (int i = 0; i < 4; i++) s[i] = p[idx[i]];
    // The top-left-most point becomes the starting corner
    int start = 0;
    float best = 1e30f;
    for (int i = 0; i < 4; i++) {
        float v = s[i].x + s[i].y;
        if (v < best) { best = v; start = i; }
    }
    for (int i = 0; i < 4; i++) {
        Pt q = s[(start + i) % 4];
        out[i * 2] = q.x;
        out[i * 2 + 1] = q.y;
    }
}

void orderHandles(const float quadIn[8], const float midsIn[8], float quadOut[8], float midsOut[8]) {
    // The same ordering orderPoints uses, written out again so the permutation is visible:
    // sort by polar angle around the centre, then start at the top-left-most point.
    Pt p[4];
    for (int i = 0; i < 4; i++) { p[i].x = quadIn[i * 2]; p[i].y = quadIn[i * 2 + 1]; }
    float cx = 0, cy = 0;
    for (int i = 0; i < 4; i++) { cx += p[i].x; cy += p[i].y; }
    cx /= 4; cy /= 4;

    int idx[4] = {0, 1, 2, 3};
    float ang[4];
    for (int i = 0; i < 4; i++) ang[i] = atan2f(p[i].y - cy, p[i].x - cx);
    std::sort(idx, idx + 4, [&](int a, int b) { return ang[a] < ang[b]; });

    int start = 0;
    float best = 1e30f;
    for (int i = 0; i < 4; i++) {
        const float v = p[idx[i]].x + p[idx[i]].y;
        if (v < best) { best = v; start = i; }
    }
    // The sort is a cyclic walk, never a reversal, so a bend point belongs to the corner it
    // starts from: order stays (perm[k], perm[k+1]).
    for (int i = 0; i < 4; i++) {
        const int from = idx[(start + i) % 4];
        quadOut[i * 2] = quadIn[from * 2];
        quadOut[i * 2 + 1] = quadIn[from * 2 + 1];
        midsOut[i * 2] = midsIn[from * 2];
        midsOut[i * 2 + 1] = midsIn[from * 2 + 1];
    }
}

void autoSize(const float quad[8], int& outW, int& outH) {
    float q[8];
    orderPoints(quad, q);
    Pt tl{q[0], q[1]}, tr{q[2], q[3]}, br{q[4], q[5]}, bl{q[6], q[7]};
    auto d = [](Pt a, Pt b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); };
    float w = std::max(d(tr, tl), d(br, bl));
    float h = std::max(d(bl, tl), d(br, tr));
    outW = std::max(1, (int)lroundf(w));
    outH = std::max(1, (int)lroundf(h));
}

// Solve an 8x8 linear system (Gaussian elimination with partial pivoting)
static bool solve8(double A[8][9]) {
    for (int col = 0; col < 8; col++) {
        int piv = col;
        for (int r = col + 1; r < 8; r++)
            if (fabs(A[r][col]) > fabs(A[piv][col])) piv = r;
        if (fabs(A[piv][col]) < 1e-12) return false;
        if (piv != col)
            for (int k = col; k < 9; k++) std::swap(A[piv][k], A[col][k]);
        double d = A[col][col];
        for (int k = col; k < 9; k++) A[col][k] /= d;
        for (int r = 0; r < 8; r++) {
            if (r == col) continue;
            double f = A[r][col];
            if (f == 0) continue;
            for (int k = col; k < 9; k++) A[r][k] -= f * A[col][k];
        }
    }
    return true;
}

// Solve for H (3x3, h8 = 1) mapping the four `from` points onto the four `to` points
static bool homography(const Pt from[4], const Pt to[4], double H[9]) {
    double A[8][9] = {{0}};
    for (int i = 0; i < 4; i++) {
        double x = from[i].x, y = from[i].y, u = to[i].x, v = to[i].y;
        A[2 * i][0] = x; A[2 * i][1] = y; A[2 * i][2] = 1;
        A[2 * i][6] = -u * x; A[2 * i][7] = -u * y; A[2 * i][8] = u;
        A[2 * i + 1][3] = x; A[2 * i + 1][4] = y; A[2 * i + 1][5] = 1;
        A[2 * i + 1][6] = -v * x; A[2 * i + 1][7] = -v * y; A[2 * i + 1][8] = v;
    }
    if (!solve8(A)) return false;
    for (int i = 0; i < 8; i++) H[i] = A[i][8];
    H[8] = 1.0;
    return true;
}

// ---------------------------------------------------------------- sampling

static inline void sampleBilinear(const Img& im, float x, float y, unsigned char* out) {
    x = clampf(x, 0.f, (float)(im.w - 1));
    y = clampf(y, 0.f, (float)(im.h - 1));
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < im.w ? x0 + 1 : x0;
    int y1 = y0 + 1 < im.h ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;
    const unsigned char* p00 = im.at(x0, y0);
    const unsigned char* p10 = im.at(x1, y0);
    const unsigned char* p01 = im.at(x0, y1);
    const unsigned char* p11 = im.at(x1, y1);
    int c = im.c;
    for (int k = 0; k < c; k++) {
        float a = p00[k] + (p10[k] - p00[k]) * fx;
        float b = p01[k] + (p11[k] - p01[k]) * fx;
        out[k] = (unsigned char)clampf(a + (b - a) * fy + 0.5f, 0.f, 255.f);
    }
}

static inline float cubicW(float t) {  // Catmull-Rom
    t = fabsf(t);
    if (t <= 1.f) return 1.5f * t * t * t - 2.5f * t * t + 1.f;
    if (t < 2.f) return -0.5f * t * t * t + 2.5f * t * t - 4.f * t + 2.f;
    return 0.f;
}

static inline void sampleBicubic(const Img& im, float x, float y, unsigned char* out) {
    x = clampf(x, 0.f, (float)(im.w - 1));
    y = clampf(y, 0.f, (float)(im.h - 1));
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0;
    int c = im.c;
    float acc[4] = {0, 0, 0, 0};
    for (int j = -1; j <= 2; j++) {
        float wy = cubicW(j - fy);
        int yy = clampi(y0 + j, 0, im.h - 1);
        for (int i = -1; i <= 2; i++) {
            float wgt = wy * cubicW(i - fx);
            int xx = clampi(x0 + i, 0, im.w - 1);
            const unsigned char* p = im.at(xx, yy);
            for (int k = 0; k < c; k++) acc[k] += wgt * p[k];
        }
    }
    for (int k = 0; k < c; k++) out[k] = (unsigned char)clampf(acc[k] + 0.5f, 0.f, 255.f);
}

// ---------------------------------------------------------------- resize / grayscale

Img resizeArea(const Img& src, int W, int H) {
    if (!src.ok()) return Img();
    W = std::max(1, W); H = std::max(1, H);
    if (W == src.w && H == src.h) return src;
    Img dst(W, H, src.c);
    float sx = (float)src.w / W, sy = (float)src.h / H;
    int c = src.c;
    for (int y = 0; y < H; y++) {
        float y0 = y * sy, y1 = y0 + sy;
        int iy0 = (int)floorf(y0), iy1 = (int)ceilf(y1);
        iy1 = std::min(iy1, src.h);
        for (int x = 0; x < W; x++) {
            float x0 = x * sx, x1 = x0 + sx;
            int ix0 = (int)floorf(x0), ix1 = (int)ceilf(x1);
            ix1 = std::min(ix1, src.w);
            double acc[4] = {0, 0, 0, 0};
            double wsum = 0;
            for (int yy = iy0; yy < iy1; yy++) {
                double wy = std::min((double)yy + 1, (double)y1) - std::max((double)yy, (double)y0);
                if (wy <= 0) continue;
                for (int xx = ix0; xx < ix1; xx++) {
                    double wx = std::min((double)xx + 1, (double)x1) - std::max((double)xx, (double)x0);
                    if (wx <= 0) continue;
                    double a = wx * wy;
                    const unsigned char* p = src.at(xx, yy);
                    for (int k = 0; k < c; k++) acc[k] += a * p[k];
                    wsum += a;
                }
            }
            unsigned char* o = dst.at(x, y);
            if (wsum <= 0) wsum = 1;
            for (int k = 0; k < c; k++) o[k] = (unsigned char)clampf((float)(acc[k] / wsum) + 0.5f, 0.f, 255.f);
        }
    }
    return dst;
}

Img toGray(const Img& src) {
    if (!src.ok()) return Img();
    Img g(src.w, src.h, 1);
    for (int y = 0; y < src.h; y++) {
        const unsigned char* s = src.row(y);
        unsigned char* d = g.row(y);
        if (src.c >= 3) {
            for (int x = 0; x < src.w; x++, s += src.c) {
                d[x] = (unsigned char)((s[0] * 299 + s[1] * 587 + s[2] * 114) / 1000);
            }
        } else {
            memcpy(d, s, src.w);
        }
    }
    return g;
}

// ---------------------------------------------------------------- perspective warp

Img warpByQuad(const Img& src, const float quad[8], int outW, int outH) {
    if (!src.ok()) return Img();
    outW = std::max(1, outW);
    outH = std::max(1, outH);
    float q[8];
    orderPoints(quad, q);
    Pt tl{q[0], q[1]}, tr{q[2], q[3]}, br{q[4], q[5]}, bl{q[6], q[7]};
    auto d = [](Pt a, Pt b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); };
    float sw = std::max(d(tr, tl), d(br, bl));
    float sh = std::max(d(bl, tl), d(br, tr));

    // At most 4x4 source samples per output pixel
    float k = std::min(4.f, std::max(1.f, std::min(sw / (float)outW, sh / (float)outH)));
    int W = (int)lroundf(outW * k), H = (int)lroundf(outH * k);
    if ((double)W * H > 60e6) {                      // keep the intermediate image from blowing up memory
        double f = sqrt(60e6 / ((double)W * H));
        W = std::max(1, (int)(W * f));
        H = std::max(1, (int)(H * f));
    }

    Pt dstPts[4] = {{0, 0}, {(float)(W - 1), 0}, {(float)(W - 1), (float)(H - 1)}, {0, (float)(H - 1)}};
    Pt srcPts[4] = {tl, tr, br, bl};
    double Hm[9];
    if (!homography(dstPts, srcPts, Hm)) return Img();

    Img mid(W, H, src.c);
    // Cubic interpolation (the expensive one) only pays off when clearly enlarging;
    // around 1:1 bilinear is enough and far cheaper
    double magnify = sqrt(((double)sw * sh) / ((double)outW * outH));
    bool cubic = (k < 1.001f) && (magnify > 1.6);
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            double den = Hm[6] * i + Hm[7] * j + Hm[8];
            if (fabs(den) < 1e-12) den = 1e-12;
            double sx = (Hm[0] * i + Hm[1] * j + Hm[2]) / den;
            double sy = (Hm[3] * i + Hm[4] * j + Hm[5]) / den;
            unsigned char* o = mid.at(i, j);
            if (cubic)
                sampleBicubic(src, (float)sx, (float)sy, o);
            else
                sampleBilinear(src, (float)sx, (float)sy, o);
        }
    }
    if (W != outW || H != outH) return resizeArea(mid, outW, outH);
    return mid;
}

// ---------------------------------------------------------------- eight handles

Img warpByMesh(const Img& src, const float quadIn[8], const float midsIn[8], int outW, int outH) {
    if (!src.ok()) return Img();
    outW = std::max(1, outW);
    outH = std::max(1, outH);

    float q[8], m[8];
    orderHandles(quadIn, midsIn, q, m);
    Pt tl{q[0], q[1]}, tr{q[2], q[3]}, br{q[4], q[5]}, bl{q[6], q[7]};
    auto d = [](Pt a, Pt b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); };
    float sw = std::max(d(tr, tl), d(br, bl));
    float sh = std::max(d(bl, tl), d(br, tr));

    // 3x3 grid of positions, row by row: corners, edge bend points, and a centre that makes
    // the four cells sit on one surface (Coons' centre: half the four edge points, minus a
    // quarter of the four corners).
    Pt g[3][3];
    g[0][0] = tl;
    g[0][1] = Pt{m[0], m[1]};     // top edge
    g[0][2] = tr;
    g[1][0] = Pt{m[6], m[7]};     // left edge
    g[1][2] = Pt{m[2], m[3]};     // right edge
    g[2][0] = bl;
    g[2][1] = Pt{m[4], m[5]};     // bottom edge
    g[2][2] = br;
    g[1][1] = Pt{0.5f * (g[0][1].x + g[2][1].x + g[1][0].x + g[1][2].x) -
                     0.25f * (tl.x + tr.x + br.x + bl.x),
                 0.5f * (g[0][1].y + g[2][1].y + g[1][0].y + g[1][2].y) -
                     0.25f * (tl.y + tr.y + br.y + bl.y)};

    float k = std::min(4.f, std::max(1.f, std::min(sw / (float)outW, sh / (float)outH)));
    int W = (int)lroundf(outW * k), H = (int)lroundf(outH * k);
    if ((double)W * H > 60e6) {
        double f = sqrt(60e6 / ((double)W * H));
        W = std::max(1, (int)(W * f));
        H = std::max(1, (int)(H * f));
    }

    const double magnify = sqrt(((double)sw * sh) / ((double)outW * outH));
    const bool cubic = (k < 1.001f) && (magnify > 1.6);

    Img mid(W, H, src.c);
    for (int j = 0; j < H; j++) {
        const double v = (H > 1) ? (double)j / (H - 1) : 0.5;
        const int j0 = v < 0.5 ? 0 : 1;
        const double t = v * 2.0 - j0;            // 0..1 inside the row of cells
        for (int i = 0; i < W; i++) {
            const double u = (W > 1) ? (double)i / (W - 1) : 0.5;
            const int i0 = u < 0.5 ? 0 : 1;
            const double s = u * 2.0 - i0;

            const Pt& a = g[j0][i0];
            const Pt& b = g[j0][i0 + 1];
            const Pt& c = g[j0 + 1][i0 + 1];
            const Pt& e = g[j0 + 1][i0];
            const double sx = (1 - s) * (1 - t) * a.x + s * (1 - t) * b.x + s * t * c.x + (1 - s) * t * e.x;
            const double sy = (1 - s) * (1 - t) * a.y + s * (1 - t) * b.y + s * t * c.y + (1 - s) * t * e.y;

            unsigned char* o = mid.at(i, j);
            if (cubic)
                sampleBicubic(src, (float)sx, (float)sy, o);
            else
                sampleBilinear(src, (float)sx, (float)sy, o);
        }
    }
    if (W != outW || H != outH) return resizeArea(mid, outW, outH);
    return mid;
}

// ---------------------------------------------------------------- detection

static float percentileOf(std::vector<float> v, float p) {
    if (v.empty()) return 0.f;
    size_t k = (size_t)((v.size() - 1) * p);
    std::nth_element(v.begin(), v.begin() + k, v.end());
    return v[k];
}

static float medianOf(std::vector<float> v) {
    if (v.empty()) return 0.f;
    size_t n = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + n, v.end());
    return v[n];
}

static Img gauss3(const Img& g) {
    Img o(g.w, g.h, 1);
    const float k[3] = {1.f, 2.f, 1.f};
    std::vector<float> tmp((size_t)g.w * g.h);
    for (int y = 0; y < g.h; y++)
        for (int x = 0; x < g.w; x++) {
            float s = 0, ws = 0;
            for (int t = -1; t <= 1; t++) {
                int xx = clampi(x + t, 0, g.w - 1);
                s += k[t + 1] * g.row(y)[xx];
                ws += k[t + 1];
            }
            tmp[(size_t)y * g.w + x] = s / ws;
        }
    for (int y = 0; y < g.h; y++)
        for (int x = 0; x < g.w; x++) {
            float s = 0, ws = 0;
            for (int t = -1; t <= 1; t++) {
                int yy = clampi(y + t, 0, g.h - 1);
                s += k[t + 1] * tmp[(size_t)yy * g.w + x];
                ws += k[t + 1];
            }
            o.row(y)[x] = (unsigned char)clampf(s / ws + 0.5f, 0.f, 255.f);
        }
    return o;
}

static Img gauss5(const Img& g) {
    Img tmp(g.w, g.h, 1), o(g.w, g.h, 1);
    const float k[5] = {1, 4, 6, 4, 1};
    for (int y = 0; y < g.h; y++)
        for (int x = 0; x < g.w; x++) {
            float s = 0;
            for (int t = -2; t <= 2; t++) s += k[t + 2] * g.row(y)[clampi(x + t, 0, g.w - 1)];
            tmp.row(y)[x] = (unsigned char)clampf(s / 16.f + 0.5f, 0.f, 255.f);
        }
    for (int y = 0; y < g.h; y++)
        for (int x = 0; x < g.w; x++) {
            float s = 0;
            for (int t = -2; t <= 2; t++) s += k[t + 2] * tmp.row(clampi(y + t, 0, g.h - 1))[x];
            o.row(y)[x] = (unsigned char)clampf(s / 16.f + 0.5f, 0.f, 255.f);
        }
    return o;
}

// Sobel gradient magnitude
static std::vector<float> gradMag(const Img& g) {
    std::vector<float> out((size_t)g.w * g.h, 0.f);
    for (int y = 0; y < g.h; y++) {
        for (int x = 0; x < g.w; x++) {
            int x0 = clampi(x - 1, 0, g.w - 1), x1 = clampi(x + 1, 0, g.w - 1);
            int y0 = clampi(y - 1, 0, g.h - 1), y1 = clampi(y + 1, 0, g.h - 1);
            int a = g.row(y0)[x0], b = g.row(y0)[x], c2 = g.row(y0)[x1];
            int d = g.row(y)[x0], f = g.row(y)[x1];
            int gi = g.row(y1)[x0], h2 = g.row(y1)[x], i2 = g.row(y1)[x1];
            int gx = (c2 + 2 * f + i2) - (a + 2 * d + gi);
            int gy = (gi + 2 * h2 + i2) - (a + 2 * b + c2);
            out[(size_t)y * g.w + x] = sqrtf((float)gx * gx + (float)gy * gy);
        }
    }
    return out;
}

static bool isConvex(const Pt q[4]) {
    int sign = 0;
    for (int i = 0; i < 4; i++) {
        Pt a = q[i], b = q[(i + 1) % 4], c = q[(i + 2) % 4];
        float cr = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
        int s = cr > 0 ? 1 : (cr < 0 ? -1 : 0);
        if (s == 0) continue;
        if (sign == 0) sign = s;
        else if (s != sign) return false;
    }
    return sign != 0;
}

static float polyArea(const Pt* q, int n) {
    float a = 0;
    for (int i = 0; i < n; i++) {
        Pt p0 = q[i], p1 = q[(i + 1) % n];
        a += p0.x * p1.y - p1.x * p0.y;
    }
    return fabsf(a) * 0.5f;
}

// Sample along the four edges and see how strong the gradient is right on them
static float edgeSupport(const Pt q[4], const std::vector<float>& grad, int gw, int gh, float scale) {
    std::vector<float> vals;
    for (int i = 0; i < 4; i++) {
        Pt p0 = q[i], p1 = q[(i + 1) % 4];
        float L = sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y));
        if (L < 4) continue;
        float dx = (p1.x - p0.x) / L, dy = (p1.y - p0.y) / L;
        float nx = -dy, ny = dx;
        int n = std::max(12, (int)(L / 6));
        for (int s = 0; s < n; s++) {
            float t = 0.06f + (0.94f - 0.06f) * (float)s / (float)(n - 1);
            float px = p0.x + (p1.x - p0.x) * t, py = p0.y + (p1.y - p0.y) * t;
            float best = 0;
            const float off[5] = {-2.f, -1.f, 0.f, 1.f, 2.f};
            for (int k = 0; k < 5; k++) {
                int x = (int)lroundf(px + nx * off[k]);
                int y = (int)lroundf(py + ny * off[k]);
                if (x >= 0 && x < gw && y >= 0 && y < gh)
                    best = std::max(best, grad[(size_t)y * gw + x]);
            }
            vals.push_back(std::min(1.f, best / scale));
        }
    }
    if (vals.empty()) return 0.f;
    return medianOf(vals);
}


// How much of the four edges actually sits on a one-pixel edge map: a page outline is
// continuous, a line of text or a shadow is not.
static float edgeCoverage(const Pt q[4], const Mask& edges, int gw, int gh) {
    int hits = 0, total = 0;
    for (int i = 0; i < 4; i++) {
        Pt p0 = q[i], p1 = q[(i + 1) % 4];
        float L = sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y));
        if (L < 8) continue;
        int n = std::max(16, (int)(L / 3));
        for (int sz = 0; sz < n; sz++) {
            float t = 0.02f + 0.96f * (float)sz / (float)(n - 1);
            int x = (int)lroundf(p0.x + (p1.x - p0.x) * t);
            int y = (int)lroundf(p0.y + (p1.y - p0.y) * t);
            bool hit = false;
            for (int dy = -1; dy <= 1 && !hit; dy++)
                for (int dx = -1; dx <= 1 && !hit; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && xx < gw && yy >= 0 && yy < gh && edges[(size_t)yy * gw + xx])
                        hit = true;
                }
            total++;
            if (hit) hits++;
        }
    }
    return total ? (float)hits / (float)total : 0.f;
}

// Brightness step across each edge, a few pixels in and out. A real sheet is uniformly
// lighter (or darker) than the desk behind it, so what matters is not how big the step is
// but that every edge agrees on its sign: paper on a white desk still gives a clean,
// consistent step where an arbitrary rectangle cuts through the desk gives noise.
static float edgeStepScore(const Img& gray, const Pt q[4]) {
    std::vector<float> steps;
    for (int i = 0; i < 4; i++) {
        Pt p0 = q[i], p1 = q[(i + 1) % 4];
        float L = sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y));
        if (L < 10) continue;
        float ux = (p1.x - p0.x) / L, uy = (p1.y - p0.y) / L;
        float nx = -uy, ny = ux;
        int n = std::max(10, (int)(L / 10));
        for (int sz = 1; sz < n - 1; sz++) {
            float t = (float)sz / (float)(n - 1);
            float cx = p0.x + (p1.x - p0.x) * t, cy = p0.y + (p1.y - p0.y) * t;
            float in = 0, out = 0;
            int ic = 0, oc = 0;
            for (int k = 3; k <= 6; k++) {
                float ix = cx - nx * k, iy = cy - ny * k, ox = cx + nx * k, oy = cy + ny * k;
                if (ix >= 0 && ix < gray.w && iy >= 0 && iy < gray.h) { in += gray.row((int)iy)[(int)ix]; ic++; }
                if (ox >= 0 && ox < gray.w && oy >= 0 && oy < gray.h) { out += gray.row((int)oy)[(int)ox]; oc++; }
            }
            if (ic && oc) steps.push_back(in / ic - out / oc);
        }
    }
    if (steps.size() < 8) return 0.f;
    int pos = 0;
    for (float v : steps) if (v > 0) pos++;
    const float frac = (float)std::max(pos, (int)steps.size() - pos) / (float)steps.size();
    const float sgn = (pos * 2 >= (int)steps.size()) ? 1.f : -1.f;
    std::vector<float> mags;
    for (float v : steps) if (v * sgn > 2.f) mags.push_back(fabsf(v));
    if (mags.size() < 8) return 0.f;
    const float mag = medianOf(mags);
    return clampf(frac - 0.5f, 0.f, 1.f) * 2.f * clampf(mag / 10.f, 0.f, 1.f);
}

static float quadScore(const Pt q[4], float imgArea, const std::vector<float>& grad,
                       int gw, int gh, float scale, const Mask* edges = nullptr,
                       const Img* gray = nullptr) {
    if (!isConvex(q)) return 0.f;
    float area = polyArea(q, 4);
    if (area < imgArea * 0.05f) return 0.f;
    float a = std::min(1.f, area / (imgArea * 0.6f));

    // Fill ratio of the minimum-area bounding rectangle
    float bestRect = 1e30f;
    for (int i = 0; i < 4; i++) {
        Pt p0 = q[i], p1 = q[(i + 1) % 4];
        float L = sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y));
        if (L < 1e-3f) continue;
        float ux = (p1.x - p0.x) / L, uy = (p1.y - p0.y) / L;
        float vx = -uy, vy = ux;
        float minU = 1e30f, maxU = -1e30f, minV = 1e30f, maxV = -1e30f;
        for (int k = 0; k < 4; k++) {
            float pu = q[k].x * ux + q[k].y * uy;
            float pv = q[k].x * vx + q[k].y * vy;
            minU = std::min(minU, pu); maxU = std::max(maxU, pu);
            minV = std::min(minV, pv); maxV = std::max(maxV, pv);
        }
        bestRect = std::min(bestRect, (maxU - minU) * (maxV - minV));
    }
    float rect = std::max(0.f, std::min(1.f, area / std::max(bestRect, 1e-6f)));

    float angSum = 0;
    for (int i = 0; i < 4; i++) {
        Pt p0 = q[(i + 3) % 4], p1 = q[i], p2 = q[(i + 1) % 4];
        float v1x = p0.x - p1.x, v1y = p0.y - p1.y;
        float v2x = p2.x - p1.x, v2y = p2.y - p1.y;
        float dot = v1x * v2x + v1y * v2y;
        float n1 = sqrtf(v1x * v1x + v1y * v1y), n2 = sqrtf(v2x * v2x + v2y * v2y);
        float cs = dot / (n1 * n2 + 1e-9f);
        cs = clampf(cs, -1.f, 1.f);
        angSum += fabsf(acosf(cs) * 57.29578f - 90.f);
    }
    float ang = std::max(0.f, 1.f - (angSum / 4.f) / 35.f);

    const float sup = edgeSupport(q, grad, gw, gh, scale);
    if (!edges || !gray)
        return 0.45f * sup + 0.25f * a + 0.17f * rect + 0.13f * ang;

    // With a thin edge map available, a continuous outline and a visible brightness step
    // carry more weight than the raw gradient average
    const float cov = edgeCoverage(q, *edges, gw, gh);
    const float step = edgeStepScore(*gray, q);
    return 0.24f * sup + 0.14f * cov + 0.26f * step + 0.14f * a + 0.12f * rect + 0.10f * ang;
}

// mask helpers

static Mask dilate5(const Mask& m, int w, int h) {
    Mask o(m.size(), 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            unsigned char v = 0;
            for (int dy = -2; dy <= 2 && !v; dy++) {
                int yy = clampi(y + dy, 0, h - 1);
                for (int dx = -2; dx <= 2; dx++) {
                    int xx = clampi(x + dx, 0, w - 1);
                    if (m[(size_t)yy * w + xx]) { v = 255; break; }
                }
            }
            o[(size_t)y * w + x] = v;
        }
    return o;
}

// Hysteresis edge map (the Canny idea: a weak edge survives while it touches a strong
// one), which reconnects broken contours
static Mask hysteresisMask(const std::vector<float>& grad, int w, int h, float lo, float hi) {
    size_t n = (size_t)w * h;
    Mask edge(n, 0);
    std::vector<int> st;
    for (size_t i = 0; i < n; i++)
        if (grad[i] >= hi) { edge[i] = 255; st.push_back((int)i); }
    while (!st.empty()) {
        int p = st.back(); st.pop_back();
        int px = p % w, py = p / w;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                int nx = px + dx, ny = py + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                size_t id = (size_t)ny * w + nx;
                if (!edge[id] && grad[id] >= lo) { edge[id] = 255; st.push_back((int)id); }
            }
    }
    return edge;
}

// Fill the interior of closed contours: an edge mask is just a thin outline, only the
// filled version has an area to compare
static Mask fillHoles(const Mask& m, int w, int h) {
    Mask out = m;
    std::vector<unsigned char> seen(m.size(), 0);
    std::vector<int> st;
    auto push = [&](int x, int y) {
        size_t id = (size_t)y * w + x;
        if (!seen[id] && !m[id]) { seen[id] = 1; st.push_back((int)id); }
    };
    for (int x = 0; x < w; x++) { push(x, 0); push(x, h - 1); }
    for (int y = 0; y < h; y++) { push(0, y); push(w - 1, y); }
    while (!st.empty()) {
        int p = st.back(); st.pop_back();
        int px = p % w, py = p / w;
        if (px > 0) push(px - 1, py);
        if (px + 1 < w) push(px + 1, py);
        if (py > 0) push(px, py - 1);
        if (py + 1 < h) push(px, py + 1);
    }
    for (size_t i = 0; i < out.size(); i++)
        if (!out[i] && !seen[i]) out[i] = 255;
    return out;
}

static Mask close5(const Mask& m, int w, int h, int iters) {
    Mask cur = m;
    for (int it = 0; it < iters; it++) {
        // dilate first
        Mask d = dilate5(cur, w, h);
        // then erode
        Mask e(d.size(), 255);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                unsigned char v = 255;
                for (int dy = -2; dy <= 2 && v; dy++) {
                    int yy = clampi(y + dy, 0, h - 1);
                    for (int dx = -2; dx <= 2; dx++) {
                        int xx = clampi(x + dx, 0, w - 1);
                        if (!d[(size_t)yy * w + xx]) { v = 0; break; }
                    }
                }
                e[(size_t)y * w + x] = v;
            }
        cur = e;
    }
    return cur;
}

static float otsuThresh(const Img& g) {
    double hist[256] = {0};
    for (int y = 0; y < g.h; y++)
        for (int x = 0; x < g.w; x++) hist[g.row(y)[x]]++;
    double total = (double)g.w * g.h;
    double sum = 0;
    for (int i = 0; i < 256; i++) sum += i * hist[i];
    double sumB = 0, wB = 0, best = 0;
    int thr = 128;
    for (int t = 0; t < 256; t++) {
        wB += hist[t];
        if (wB == 0) continue;
        double wF = total - wB;
        if (wF == 0) break;
        sumB += t * hist[t];
        double mB = sumB / wB, mF = (sum - sumB) / wF;
        double between = wB * wF * (mB - mF) * (mB - mF);
        if (between > best) { best = between; thr = t; }
    }
    return (float)thr;
}

// Adaptive threshold on a Gaussian-window mean (equivalent to adaptiveThreshold GAUSSIAN_C, 41, 8)
static Mask adaptiveMask(const Img& g, int win, float C) {
    int w = g.w, h = g.h;
    std::vector<double> integ((size_t)(w + 1) * (h + 1), 0);
    for (int y = 0; y < h; y++) {
        double rs = 0;
        for (int x = 0; x < w; x++) {
            rs += g.row(y)[x];
            integ[(size_t)(y + 1) * (w + 1) + (x + 1)] = integ[(size_t)y * (w + 1) + (x + 1)] + rs;
        }
    }
    Mask m((size_t)w * h, 0);
    int r = win / 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int x0 = std::max(0, x - r), x1 = std::min(w - 1, x + r);
            int y0 = std::max(0, y - r), y1 = std::min(h - 1, y + r);
            double s = integ[(size_t)(y1 + 1) * (w + 1) + (x1 + 1)]
                     - integ[(size_t)y0 * (w + 1) + (x1 + 1)]
                     - integ[(size_t)(y1 + 1) * (w + 1) + x0]
                     + integ[(size_t)y0 * (w + 1) + x0];
            double area = (double)(x1 - x0 + 1) * (y1 - y0 + 1);
            double mean = s / area;
            if (g.row(y)[x] < mean - C) m[(size_t)y * w + x] = 255;   // THRESH_BINARY_INV
        }
    return m;
}

// Connected-component labelling (8-neighbourhood)
struct Comp { std::vector<Pt> pts; float area = 0; };

static std::vector<Comp> components(const Mask& m, int w, int h, int minPix) {
    std::vector<int> lab((size_t)w * h, 0);
    std::vector<Comp> comps;
    std::vector<int> stack;
    int cur = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t id = (size_t)y * w + x;
            if (!m[id] || lab[id]) continue;
            cur++;
            comps.push_back(Comp());
            Comp& c = comps.back();
            stack.clear();
            stack.push_back((int)id);
            lab[id] = cur;
            while (!stack.empty()) {
                int p = stack.back();
                stack.pop_back();
                int px = p % w, py = p / w;
                c.pts.push_back(Pt{(float)px, (float)py});
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int nx = px + dx, ny = py + dy;
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                        size_t nid = (size_t)ny * w + nx;
                        if (m[nid] && !lab[nid]) { lab[nid] = cur; stack.push_back((int)nid); }
                    }
            }
            c.area = (float)c.pts.size();
        }
    std::vector<Comp> out;
    for (auto& c : comps)
        if ((int)c.pts.size() >= minPix) out.push_back(std::move(c));
    // sort by area, largest first
    std::sort(out.begin(), out.end(), [](const Comp& a, const Comp& b) { return a.area > b.area; });
    if (out.size() > 10) out.resize(10);
    return out;
}

static std::vector<Pt> convexHull(std::vector<Pt> p) {
    if (p.size() < 3) return p;
    std::sort(p.begin(), p.end(), [](const Pt& a, const Pt& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    auto cross = [](const Pt& o, const Pt& a, const Pt& b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    };
    std::vector<Pt> hull(2 * p.size());
    int k = 0;
    for (size_t i = 0; i < p.size(); i++) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], p[i]) <= 0) k--;
        hull[k++] = p[i];
    }
    for (int i = (int)p.size() - 2, t = k + 1; i >= 0; i--) {
        while (k >= t && cross(hull[k - 2], hull[k - 1], p[i]) <= 0) k--;
        hull[k++] = p[i];
    }
    hull.resize(std::max(0, k - 1));
    return hull;
}

// minimum-area bounding rectangle
static void minAreaRect(const std::vector<Pt>& hull, Pt out[4]) {
    float best = 1e30f;
    Pt bw[4];
    for (size_t i = 0; i < hull.size(); i++) {
        Pt p0 = hull[i], p1 = hull[(i + 1) % hull.size()];
        float L = sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y));
        if (L < 1e-4f) continue;
        float ux = (p1.x - p0.x) / L, uy = (p1.y - p0.y) / L;
        float vx = -uy, vy = ux;
        float minU = 1e30f, maxU = -1e30f, minV = 1e30f, maxV = -1e30f;
        for (auto& q : hull) {
            float pu = q.x * ux + q.y * uy, pv = q.x * vx + q.y * vy;
            minU = std::min(minU, pu); maxU = std::max(maxU, pu);
            minV = std::min(minV, pv); maxV = std::max(maxV, pv);
        }
        float area = (maxU - minU) * (maxV - minV);
        if (area < best) {
            best = area;
            Pt corners[4] = {
                {minU * ux + minV * vx, minU * uy + minV * vy},
                {maxU * ux + minV * vx, maxU * uy + minV * vy},
                {maxU * ux + maxV * vx, maxU * uy + maxV * vy},
                {minU * ux + maxV * vx, minU * uy + maxV * vy}};
            // Rotate to start at p0 so the corner order stays sane
            float bestd = 1e30f;
            int shift = 0;
            for (int s = 0; s < 4; s++) {
                float d = (corners[s].x - p0.x) * (corners[s].x - p0.x) + (corners[s].y - p0.y) * (corners[s].y - p0.y);
                if (d < bestd) { bestd = d; shift = s; }
            }
            for (int s = 0; s < 4; s++) bw[s] = corners[(shift + s) % 4];
        }
    }
    for (int i = 0; i < 4; i++) out[i] = bw[i];
}

// Collapse the hull down to four vertices (a rough approxPolyDP)
static bool reduceToQuad(const std::vector<Pt>& hull, Pt out[4]) {
    if (hull.size() < 4) return false;
    std::vector<Pt> v = hull;
    if (v.size() > 400) {                        // sample coarsely first, it saves time
        std::vector<Pt> s;
        for (size_t i = 0; i < v.size(); i += v.size() / 300) s.push_back(v[i]);
        v = s;
    }
    while (v.size() > 4) {
        size_t n = v.size();
        int worst = -1;
        float worstCost = 1e30f;
        for (size_t i = 0; i < n; i++) {
            Pt a = v[(i + n - 1) % n], b = v[i], c = v[(i + 1) % n];
            float tri = fabsf((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) * 0.5f;
            if (tri < worstCost) { worstCost = tri; worst = (int)i; }
        }
        v.erase(v.begin() + worst);
    }
    for (int i = 0; i < 4; i++) out[i] = v[i];
    return true;
}

// Find the strongest gradient along each edge and fit four lines
static bool fitLines(const Img& gray, const Pt quad[4], int r, int n,
                     Pt origin[4], Pt dir[4]) {
    int w = gray.w, h = gray.h;
    for (int i = 0; i < 4; i++) {
        Pt p0 = quad[i], p1 = quad[(i + 1) % 4];
        float L = sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y));
        if (L < 30) return false;
        float ux = (p1.x - p0.x) / L, uy = (p1.y - p0.y) / L;
        float nx = -uy, ny = ux;
        std::vector<Pt> pts;
        for (int j = 0; j < n; j++) {
            float sx = p0.x + (p1.x - p0.x) * ((j + 0.5f) / n);
            float sy = p0.y + (p1.y - p0.y) * ((j + 0.5f) / n);
            float bestG = 0;
            int bestK = -1000;
            float prev = 0;
            for (int k = -r; k <= r; k++) {
                float px = sx + nx * k, py = sy + ny * k;
                px = clampf(px, 0, (float)(w - 1));
                py = clampf(py, 0, (float)(h - 1));
                unsigned char c;
                sampleBilinear(gray, px, py, &c);
                float val = c;
                if (k > -r) {
                    float g2 = fabsf(val - prev);
                    if (g2 > bestG) { bestG = g2; bestK = k - 1; }
                }
                prev = val;
            }
            if (bestG > 12.f) {
                float px = sx + nx * bestK, py = sy + ny * bestK;
                pts.push_back(Pt{px, py});
            }
        }
        if (pts.size() < 8) return false;
        // Weighted total least squares (Huber)
        Pt c{0, 0};
        for (auto& p : pts) { c.x += p.x; c.y += p.y; }
        c.x /= pts.size(); c.y /= pts.size();
        float dx = ux, dy = uy;
        for (int it = 0; it < 3; it++) {
            double sxx = 0, sxy = 0, syy = 0;
            std::vector<float> res(pts.size());
            float nxv = -dy, nyv = dx;
            for (size_t k = 0; k < pts.size(); k++) {
                res[k] = (pts[k].x - c.x) * nxv + (pts[k].y - c.y) * nyv;
            }
            float medAbs = [&]() {
                std::vector<float> a;
                for (float v : res) a.push_back(fabsf(v));
                return medianOf(a);
            }();
            float sigma = medAbs * 1.4826f + 1e-6f;
            float dlt = 1.345f * sigma;
            for (size_t k = 0; k < pts.size(); k++) {
                float wgt = fabsf(res[k]) <= dlt ? 1.f : dlt / fabsf(res[k]);
                double px = pts[k].x - c.x, py = pts[k].y - c.y;
                sxx += wgt * px * px;
                sxy += wgt * px * py;
                syy += wgt * py * py;
            }
            double th = 0.5 * atan2(2 * sxy, sxx - syy);
            dx = (float)cos(th);
            dy = (float)sin(th);
        }
        origin[i] = c;
        dir[i] = Pt{dx, dy};
    }
    return true;
}

static bool lineIntersect(Pt a1, Pt d1, Pt a2, Pt d2, Pt& out);

static bool lineCross(float ax, float ay, float adx, float ady,
                      float bx, float by, float bdx, float bdy, Pt& out) {
    return lineIntersect(Pt{ax, ay}, Pt{adx, ady}, Pt{bx, by}, Pt{bdx, bdy}, out);
}

static bool lineIntersect(Pt a1, Pt d1, Pt a2, Pt d2, Pt& out) {
    double det = (double)d1.x * (-d2.y) - (double)d1.y * (-d2.x);
    if (fabs(det) < 1e-9) return false;
    double bx = a2.x - a1.x, by = a2.y - a1.y;
    double t = ((double)bx * (-d2.y) - (double)by * (-d2.x)) / det;
    out.x = (float)(a1.x + d1.x * t);
    out.y = (float)(a1.y + d1.y * t);
    return true;
}

static bool refineQuad(const Img& gray, const Pt quad[4], int r, Pt out[4]) {
    Pt org[4], dir[4];
    if (!fitLines(gray, quad, r, 40, org, dir)) return false;
    Pt q[4];
    for (int i = 0; i < 4; i++) {
        if (!lineIntersect(org[(i + 3) % 4], dir[(i + 3) % 4], org[i], dir[i], q[i])) return false;
    }
    if (!isConvex(q)) return false;
    if (polyArea(q, 4) < 0.03f * gray.w * gray.h) return false;
    for (int i = 0; i < 4; i++) out[i] = q[i];
    return true;
}


// ---------------------------------------------------------------- line candidates
//
// The component masks above need the page and the desk to differ in brightness. The
// line pass does not: it works on a one-pixel Canny map, finds the long straight edges
// of the whole picture, and pairs them into quadrilaterals. That is what keeps the
// detector working on white paper on a white desk, or a screenshot inside a dark slide.

static void cannyEdges(const Img& g, int w, int h, std::vector<float>& mag, Mask& edges,
                       float hiPercentile, float loFrac) {
    mag.assign((size_t)w * h, 0.f);
    Img b = gauss5(g);
    std::vector<float> ang((size_t)w * h, 0.f);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int x0 = clampi(x - 1, 0, w - 1), x1 = clampi(x + 1, 0, w - 1);
            int y0 = clampi(y - 1, 0, h - 1), y1 = clampi(y + 1, 0, h - 1);
            int a = b.row(y0)[x0], bb = b.row(y0)[x], c2 = b.row(y0)[x1];
            int d = b.row(y)[x0], f = b.row(y)[x1];
            int gi = b.row(y1)[x0], h2 = b.row(y1)[x], i2 = b.row(y1)[x1];
            float gx = (float)((c2 + 2 * f + i2) - (a + 2 * d + gi));
            float gy = (float)((gi + 2 * h2 + i2) - (a + 2 * bb + c2));
            mag[(size_t)y * w + x] = sqrtf(gx * gx + gy * gy);
            ang[(size_t)y * w + x] = atan2f(gy, gx);
        }
    }
    // non-maximum suppression across the gradient direction: one pixel per edge
    std::vector<float> thin((size_t)w * h, 0.f);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            size_t id = (size_t)y * w + x;
            float m = mag[id];
            if (m <= 0) continue;
            float t = ang[id];
            float dx = cosf(t), dy = sinf(t);
            auto at = [&](float ox, float oy) {
                int xx = clampi((int)lroundf(x + ox), 0, w - 1);
                int yy = clampi((int)lroundf(y + oy), 0, h - 1);
                return mag[(size_t)yy * w + xx];
            };
            if (m >= at(dx, dy) && m >= at(-dx, -dy)) thin[id] = m;
        }
    }
    // A flat picture has no real edges: without a floor the percentile would promote
    // sensor noise to "edges" and any rectangle would look well supported
    float hi = std::max(percentileOf(thin, hiPercentile), 16.f);
    float lo = hi * loFrac;
    edges.assign((size_t)w * h, 0);
    std::vector<int> st;
    for (size_t i = 0; i < thin.size(); i++)
        if (thin[i] >= hi) { edges[i] = 255; st.push_back((int)i); }
    while (!st.empty()) {
        int p = st.back(); st.pop_back();
        int px = p % w, py = p / w;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                int nx = px + dx, ny = py + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                size_t id = (size_t)ny * w + nx;
                if (!edges[id] && thin[id] >= lo) { edges[id] = 255; st.push_back((int)id); }
            }
    }
}

struct QwLine {
    float px, py;     // a point on the line
    float dx, dy;     // unit direction
    float len;        // span that actually sits on edges
    float support;    // 0..1, fraction of that span covered
};

// Walk the line through the image and measure how long it is and how continuous
static void lineSupport(const Mask& e, int w, int h, float px, float py, float dx, float dy,
                        float& lenOut, float& supportOut) {
    int hits = 0, samples = 0;
    float firstT = 0, lastT = 0;
    bool any = false;
    const int maxT = (int)(sqrtf((float)w * w + (float)h * h)) / 2 + 1;
    for (int s = -1; s <= 1; s += 2) {
        for (int t = 0; t <= maxT; t++) {
            if (s < 0 && t == 0) continue;
            float x = px + dx * (float)(t * s), y = py + dy * (float)(t * s);
            if (x < 0 || y < 0 || x >= w || y >= h) break;
            bool hit = false;
            int xi = (int)lroundf(x), yi = (int)lroundf(y);
            for (int oy = -1; oy <= 1 && !hit; oy++)
                for (int ox = -1; ox <= 1 && !hit; ox++) {
                    int xx = xi + ox, yy = yi + oy;
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    if (e[(size_t)yy * w + xx]) hit = true;
                }
            samples++;
            if (hit) {
                hits++;
                float tt = (float)(t * s);
                if (!any) { firstT = lastT = tt; any = true; }
                firstT = std::min(firstT, tt);
                lastT = std::max(lastT, tt);
            }
        }
    }
    lenOut = any ? (lastT - firstT + 1.f) : 0.f;
    supportOut = samples ? (float)hits / (float)samples : 0.f;
}

// Sample pairs of edge pixels, keep lines that are long and well covered, and suppress
// lines that say the same thing as one already kept
static std::vector<QwLine> ransacLines(const Mask& edges, int w, int h,
                                       const std::vector<Pt>& pool, int iterations,
                                       int maxLines, float minLen) {
    std::vector<QwLine> out;
    if (pool.size() < 8) return out;
    unsigned seed = 12345u;
    auto rnd = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return (unsigned)(seed >> 8);
    };
    for (int it = 0; it < iterations && (int)out.size() < maxLines; it++) {
        const Pt& a = pool[rnd() % pool.size()];
        const Pt& b = pool[rnd() % pool.size()];
        float dx = b.x - a.x, dy = b.y - a.y;
        float L = sqrtf(dx * dx + dy * dy);
        if (L < minLen * 0.6f) continue;
        dx /= L; dy /= L;
        float len = 0, sup = 0;
        lineSupport(edges, w, h, a.x, a.y, dx, dy, len, sup);
        if (len < minLen || sup < 0.55f) continue;
        QwLine ln{a.x, a.y, dx, dy, len, sup};
        bool dup = false;
        for (const QwLine& o : out) {
            if (fabsf(o.dx * ln.dx + o.dy * ln.dy) < 0.985f) continue;   // > ~10 degrees apart
            float nx = -ln.dx, ny = -ln.dy;
            float off = fabsf((o.px - ln.px) * nx + (o.py - ln.py) * ny);
            if (off < 8.f) { dup = true; break; }
        }
        if (!dup) out.push_back(ln);
    }
    std::sort(out.begin(), out.end(), [](const QwLine& a, const QwLine& b) {
        return a.len * a.support > b.len * b.support;
    });
    return out;
}

// Two roughly parallel lines make a side pair; two side pairs of clearly different
// direction make four lines, and four lines make a quadrilateral
static void linesToQuads(const std::vector<QwLine>& lines, float diag,
                         std::vector<std::array<Pt, 4>>* out) {
    struct Pair { int a, b; float angle; };
    std::vector<Pair> pairs;
    for (size_t i = 0; i < lines.size(); i++)
        for (size_t j = i + 1; j < lines.size(); j++) {
            const QwLine &A = lines[i], &B = lines[j];
            if (fabsf(A.dx * B.dx + A.dy * B.dy) < 0.965f) continue;     // not parallel enough
            float nx = -A.dx, ny = -A.dy;
            float off = fabsf((B.px - A.px) * nx + (B.py - A.py) * ny);
            if (off < diag * 0.12f) continue;                             // too close to be two sides
            pairs.push_back(Pair{(int)i, (int)j, atan2f(A.dy, A.dx)});
        }
    for (size_t i = 0; i < pairs.size(); i++)
        for (size_t j = i + 1; j < pairs.size(); j++) {
            float d = fabsf(pairs[i].angle - pairs[j].angle);
            while (d > 3.14159265f) d = 6.2831853f - d;
            if (d < 0.55f || d > 2.6f) continue;                          // roughly 30..150 degrees
            const QwLine &A0 = lines[pairs[i].a], &A1 = lines[pairs[i].b];
            const QwLine &B0 = lines[pairs[j].a], &B1 = lines[pairs[j].b];
            Pt p00, p01, p11, p10;
            if (!lineCross(A0.px, A0.py, A0.dx, A0.dy, B0.px, B0.py, B0.dx, B0.dy, p00)) continue;
            if (!lineCross(A0.px, A0.py, A0.dx, A0.dy, B1.px, B1.py, B1.dx, B1.dy, p01)) continue;
            if (!lineCross(A1.px, A1.py, A1.dx, A1.dy, B1.px, B1.py, B1.dx, B1.dy, p11)) continue;
            if (!lineCross(A1.px, A1.py, A1.dx, A1.dy, B0.px, B0.py, B0.dx, B0.dy, p10)) continue;
            out->push_back({p00, p01, p11, p10});
        }
}

bool detectQuad(const Img& rgb, float out[8], float& score, int work) {
    score = 0.f;
    if (!rgb.ok()) return false;
    Img grayFull = toGray(rgb);
    int W = grayFull.w, H = grayFull.h;
    float s = std::min(1.f, (float)work / (float)std::max(W, H));
    Img small = s < 1.f ? resizeArea(grayFull, std::max(1, (int)lroundf(W * s)),
                                    std::max(1, (int)lroundf(H * s))) : grayFull;

    Img smallBlur = gauss3(small);
    std::vector<float> gradS = gradMag(smallBlur);
    float scaleS = percentileOf(gradS, 0.995f);
    if (scaleS <= 0) scaleS = 1.f;
    float imgArea = (float)small.w * small.h;

    // candidate masks
    std::vector<Mask> masks;
    std::vector<bool> isEdge;
    {
        // Two hysteresis threshold pairs, for material of different contrast
        const float pairs[2][2] = {{0.08f, 0.30f}, {0.16f, 0.50f}};
        for (int i = 0; i < 2; i++) {
            float lo = std::max(10.f, pairs[i][0] * scaleS);
            float hi = std::max(24.f, pairs[i][1] * scaleS);
            masks.push_back(hysteresisMask(gradS, small.w, small.h, lo, hi));
            isEdge.push_back(true);
        }
    }
    {
        Img g5 = gauss5(small);
        masks.push_back(adaptiveMask(g5, 41, 8.f));
        isEdge.push_back(false);
        float ot = otsuThresh(g5);
        Mask a(g5.px.size(), 0), b(g5.px.size(), 0);
        for (size_t i = 0; i < g5.px.size(); i++) {
            a[i] = g5.px[i] > ot ? 255 : 0;
            b[i] = g5.px[i] > ot ? 0 : 255;
        }
        masks.push_back(a); isEdge.push_back(false);
        masks.push_back(b); isEdge.push_back(false);
    }

    // A shared one-pixel edge map on the working copy, used for scoring and for the
    // line pass below
    std::vector<float> magSmall;
    Mask edgeSmall;
    cannyEdges(small, small.w, small.h, magSmall, edgeSmall, 0.96f, 0.35f);

    Pt best[4];
    float bestScore = 0;
    bool found = false;
    auto consider = [&](const Pt q[4]) {
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (int i = 0; i < 4; i++) {
            x0 = std::min(x0, q[i].x); x1 = std::max(x1, q[i].x);
            y0 = std::min(y0, q[i].y); y1 = std::max(y1, q[i].y);
        }
        if ((x1 - x0) > 0.94f * small.w && (y1 - y0) > 0.94f * small.h) return;
        float sc = quadScore(q, imgArea, gradS, small.w, small.h, scaleS, &edgeSmall, &small);
        if (qwDebug()) fprintf(stderr, "   cand box=%.1fx%.1f score=%.3f\n", x1 - x0, y1 - y0, sc);
        if (sc > bestScore) {
            bestScore = sc;
            for (int i = 0; i < 4; i++) best[i] = q[i];
            found = true;
        }
    };
    for (size_t mi = 0; mi < masks.size(); mi++) {
        Mask m = isEdge[mi] ? fillHoles(dilate5(masks[mi], small.w, small.h), small.w, small.h)
                            : close5(masks[mi], small.w, small.h, 2);
        auto comps = components(m, small.w, small.h, (int)(imgArea * 0.02f));
        if (qwDebug()) fprintf(stderr, "[mask %zu/%zu edge=%d] %zu components, largest %0.f px\n",
                               mi + 1, masks.size(), (int)isEdge[mi], comps.size(),
                               comps.empty() ? 0.f : comps[0].area);
        for (auto& c : comps) {
            if (c.area < imgArea * 0.05f) continue;
            std::vector<Pt> hull = convexHull(c.pts);
            if (hull.size() < 4) continue;
            Pt cands[4][4];
            int nc = 0;
            Pt red[4];
            if (reduceToQuad(hull, red)) { for (int i = 0; i < 4; i++) cands[nc][i] = red[i]; nc++; }
            Pt mr[4];
            minAreaRect(hull, mr);
            for (int i = 0; i < 4; i++) cands[nc][i] = mr[i];
            nc++;
            for (int ci = 0; ci < nc; ci++) consider(cands[ci]);
        }
    }
    // Line pass: long straight edges of the picture, paired into quadrilaterals. Works
    // where brightness-based masks fail, e.g. white paper on a white desk.
    {
        std::vector<Pt> pool;
        for (int y = 0; y < small.h; y++)
            for (int x = (y & 1); x < small.w; x += 2)
                if (edgeSmall[(size_t)y * small.w + x]) pool.push_back(Pt{(float)x, (float)y});
        float diag = sqrtf((float)small.w * small.w + (float)small.h * small.h);
        std::vector<QwLine> lines = ransacLines(edgeSmall, small.w, small.h, pool, 2400, 22,
                                                diag * 0.28f);
        std::vector<std::array<Pt, 4>> quads;
        linesToQuads(lines, diag, &quads);
        if (qwDebug()) fprintf(stderr, "[line pass] %zu edge px, %zu lines, %zu quads\n",
                               pool.size(), lines.size(), quads.size());
        for (auto& qq : quads) {
            Pt q[4] = {qq[0], qq[1], qq[2], qq[3]};
            bool sane = true;
            for (int i = 0; i < 4 && sane; i++)
                if (!(q[i].x > -20 && q[i].y > -20 && q[i].x < small.w + 20 && q[i].y < small.h + 20))
                    sane = false;
            if (sane) consider(q);
        }
    }
    if (qwDebug()) fprintf(stderr, "best coarse score %.3f\n", bestScore);
    if (!found) return false;

    // Map back to full resolution and sort
    float q8[8];
    Pt quad[4];
    for (int i = 0; i < 4; i++) {
        quad[i] = best[i];
        q8[i * 2] = best[i].x / std::max(s, 1e-6f);
        q8[i * 2 + 1] = best[i].y / std::max(s, 1e-6f);
    }
    float ordered[8];
    orderPoints(q8, ordered);
    for (int i = 0; i < 4; i++) { quad[i].x = ordered[i * 2]; quad[i].y = ordered[i * 2 + 1]; }

    // refine against the actual edges
    {
        float s2 = std::min(1.f, 1600.f / (float)std::max(W, H));
        Img mid = s2 < 1.f ? resizeArea(grayFull, std::max(1, (int)lroundf(W * s2)),
                                        std::max(1, (int)lroundf(H * s2))) : grayFull;
        Pt qs[4];
        for (int i = 0; i < 4; i++) { qs[i].x = quad[i].x * s2; qs[i].y = quad[i].y * s2; }
        Pt rq[4];
        int rad = std::max(10, (int)(52 * s2));
        if (refineQuad(mid, qs, rad, rq)) {
            float tmp[8];
            for (int i = 0; i < 4; i++) { tmp[i * 2] = rq[i].x / std::max(s2, 1e-6f); tmp[i * 2 + 1] = rq[i].y / std::max(s2, 1e-6f); }
            orderPoints(tmp, ordered);
            for (int i = 0; i < 4; i++) { quad[i].x = ordered[i * 2]; quad[i].y = ordered[i * 2 + 1]; }

            Img gb = gauss3(grayFull);
            std::vector<float> gF = gradMag(gb);
            float sc = percentileOf(gF, 0.995f);
            if (sc <= 0) sc = 1.f;
            bestScore = quadScore(quad, (float)W * H, gF, W, H, sc);
        }
    }

    for (int i = 0; i < 4; i++) {
        quad[i].x = clampf(quad[i].x, 0, (float)(W - 1));
        quad[i].y = clampf(quad[i].y, 0, (float)(H - 1));
        out[i * 2] = quad[i].x;
        out[i * 2 + 1] = quad[i].y;
    }
    score = bestScore;
    return true;
}

// ---------------------------------------------------------------- magnetic corners
//
// A small Harris detector, run once per image. The map is coarse on purpose: it only
// has to answer "is there a real corner a dozen pixels away", and the sub pixel step
// makes the answer land on the edge intersection rather than the middle of a cell.
void buildCorners(const Img& rgb, QwCorners& out, int work) {
    out = QwCorners();
    if (!rgb.ok()) return;
    if (work < 200) work = 200;
    const int longSide = rgb.w > rgb.h ? rgb.w : rgb.h;
    int step = (longSide + work - 1) / work;
    if (step < 1) step = 1;

    const Img gray = rgb.c == 1 ? rgb : toGray(rgb);
    const int mw = (gray.w + step - 1) / step, mh = (gray.h + step - 1) / step;
    if (mw < 3 || mh < 3) return;

    // gradients on the sampled grid
    std::vector<float> ix((size_t)mw * mh, 0.f), iy((size_t)mw * mh, 0.f);
    const auto gx = [&](int mx) { return mx < 0 ? 0 : (mx >= gray.w ? gray.w - 1 : mx); };
    const auto gy = [&](int my) { return my < 0 ? 0 : (my >= gray.h ? gray.h - 1 : my); };
    for (int my = 0; my < mh; my++) {
        const int py = gy(my * step);
        for (int mx = 0; mx < mw; mx++) {
            const int px = gx(mx * step);
            const int x0 = gx(px - 1), x1 = gx(px + 1);
            const int y0 = gy(py - 1), y1 = gy(py + 1);
            const float dx = (float)gray.at(x1, py)[0] - (float)gray.at(x0, py)[0];
            const float dy = (float)gray.at(px, y1)[0] - (float)gray.at(px, y0)[0];
            ix[(size_t)my * mw + mx] = dx;
            iy[(size_t)my * mw + mx] = dy;
        }
    }

    out.w = mw;
    out.h = mh;
    out.step = step;
    out.r.assign((size_t)mw * mh, 0.f);
    const auto ixAt = [&](int mx, int my) {
        mx = mx < 0 ? 0 : (mx >= mw ? mw - 1 : mx);
        my = my < 0 ? 0 : (my >= mh ? mh - 1 : my);
        return ix[(size_t)my * mw + mx];
    };
    const auto iyAt = [&](int mx, int my) {
        mx = mx < 0 ? 0 : (mx >= mw ? mw - 1 : mx);
        my = my < 0 ? 0 : (my >= mh ? mh - 1 : my);
        return iy[(size_t)my * mw + mx];
    };

    float peak = 0;
    for (int my = 0; my < mh; my++) {
        for (int mx = 0; mx < mw; mx++) {
            float sxx = 0, syy = 0, sxy = 0;
            for (int b = -1; b <= 1; b++) {
                for (int a = -1; a <= 1; a++) {
                    const float dx = ixAt(mx + a, my + b), dy = iyAt(mx + a, my + b);
                    sxx += dx * dx;
                    syy += dy * dy;
                    sxy += dx * dy;
                }
            }
            const float det = sxx * syy - sxy * sxy;
            const float tr = sxx + syy;
            float r = det - 0.05f * tr * tr;
            if (r < 0) r = 0;
            out.r[(size_t)my * mw + mx] = r;
            if (r > peak) peak = r;
        }
    }
    out.peak = peak;
}

bool snapToCorner(const QwCorners& c, float x, float y, float radius, float& ox, float& oy) {
    if (!c.ok() || c.peak <= 0.f || radius <= 1.f) return false;
    const int range = (int)std::ceil(radius / (float)c.step);
    const int cx = (int)std::lround(x / (float)c.step), cy = (int)std::lround(y / (float)c.step);

    int bx = -1, by = -1;
    float best = -1.f;
    for (int my = cy - range; my <= cy + range; my++) {
        for (int mx = cx - range; mx <= cx + range; mx++) {
            const float v = c.at(mx, my);
            if (v > best) { best = v; bx = mx; by = my; }
        }
    }
    // Relative to the strongest corner in the whole image: a faint ripple on paper or a
    // soft shadow should never pull the point, a real page corner always does.
    if (bx < 0 || best < c.peak * 0.04f) return false;

    // Sub pixel: fit a parabola through the cell and its two neighbours.
    const auto refine = [](float vm, float v0, float vp) {
        const float d = vm - 2.f * v0 + vp;
        if (std::fabs(d) < 1e-6f) return 0.f;
        const float t = 0.5f * (vm - vp) / d;
        return t > 0.6f ? 0.6f : (t < -0.6f ? -0.6f : t);
    };
    const float fx = refine(c.at(bx - 1, by), best, c.at(bx + 1, by));
    const float fy = refine(c.at(bx, by - 1), best, c.at(bx, by + 1));
    ox = (bx + fx) * (float)c.step;
    oy = (by + fy) * (float)c.step;
    return true;
}
