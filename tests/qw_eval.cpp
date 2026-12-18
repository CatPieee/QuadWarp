// QuadWarp -- detection benchmark on synthetic pictures with a known answer.
//
// Each case renders a page (white sheet, grey text lines, soft outline) onto a desk with
// its own brightness, using a known homography. detectQuad() must recover the corners.
// Both the truth and the detection are put through orderPoints(), so corner order can
// never be mistaken for corner error.
//
//   ./qw_eval [reps]        reps per case, default 4
//   QW_EVAL_VERBOSE=1       print truth and detection per case
//   QW_EVAL_DUMP=<png>      write the canvas of every case to <png>

#include "qw_core.h"
#include "qw_io.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// ---- homography -------------------------------------------------------------
// Maps the unit square (0,0) (1,0) (1,1) (0,1) onto quad q
struct Hom {
    double m[9];
    bool map(double u, double v, double& x, double& y) const;
    bool inv() const;
    Hom invert() const;
};

static bool solve(double A[8][9], double x[8]) {
    for (int c = 0; c < 8; c++) {
        int piv = c;
        for (int r = c + 1; r < 8; r++)
            if (fabs(A[r][c]) > fabs(A[piv][c])) piv = r;
        if (fabs(A[piv][c]) < 1e-12) return false;
        if (piv != c)
            for (int k = 0; k < 9; k++) std::swap(A[c][k], A[piv][k]);
        for (int r = 0; r < 8; r++) {
            if (r == c) continue;
            double f = A[r][c] / A[c][c];
            if (f == 0) continue;
            for (int k = c; k < 9; k++) A[r][k] -= f * A[c][k];
        }
    }
    for (int i = 0; i < 8; i++) x[i] = A[i][8] / A[i][i];
    return true;
}

static Hom unitSquareToQuad(const float q[8]) {
    Hom H{};
    const double u[4] = {0, 1, 1, 0}, v[4] = {0, 0, 1, 1};
    double A[8][9];
    for (int i = 0; i < 4; i++) {
        double x = q[i * 2], y = q[i * 2 + 1];
        A[i * 2][0] = u[i]; A[i * 2][1] = v[i]; A[i * 2][2] = 1;
        A[i * 2][3] = 0; A[i * 2][4] = 0; A[i * 2][5] = 0;
        A[i * 2][6] = -u[i] * x; A[i * 2][7] = -v[i] * x; A[i * 2][8] = x;
        A[i * 2 + 1][0] = 0; A[i * 2 + 1][1] = 0; A[i * 2 + 1][2] = 0;
        A[i * 2 + 1][3] = u[i]; A[i * 2 + 1][4] = v[i]; A[i * 2 + 1][5] = 1;
        A[i * 2 + 1][6] = -u[i] * y; A[i * 2 + 1][7] = -v[i] * y; A[i * 2 + 1][8] = y;
    }
    double h[8];
    if (!solve(A, h)) return H;
    H.m[0] = h[0]; H.m[1] = h[1]; H.m[2] = h[2];
    H.m[3] = h[3]; H.m[4] = h[4]; H.m[5] = h[5];
    H.m[6] = h[6]; H.m[7] = h[7]; H.m[8] = 1;
    return H;
}

bool Hom::map(double u, double v, double& x, double& y) const {
    double w = m[6] * u + m[7] * v + m[8];
    if (fabs(w) < 1e-12) return false;
    x = (m[0] * u + m[1] * v + m[2]) / w;
    y = (m[3] * u + m[4] * v + m[5]) / w;
    return true;
}

Hom Hom::invert() const {
    Hom R{};
    double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
    double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    double det = a * A + b * B + c * C;
    if (fabs(det) < 1e-12) return R;
    double id = 1.0 / det;
    R.m[0] = A * id;                 R.m[1] = -(b * i - c * h) * id; R.m[2] = (b * f - c * e) * id;
    R.m[3] = B * id;                 R.m[4] = (a * i - c * g) * id;  R.m[5] = -(a * f - c * d) * id;
    R.m[6] = C * id;                 R.m[7] = -(a * h - b * g) * id; R.m[8] = (a * e - b * d) * id;
    return R;
}

// ---- rendering --------------------------------------------------------------
static void setPx(Img& im, int x, int y, int r, int g, int b) {
    if (x < 0 || y < 0 || x >= im.w || y >= im.h) return;
    unsigned char* p = im.at(x, y);
    p[0] = (unsigned char)r; p[1] = (unsigned char)g; p[2] = (unsigned char)b;
}

static unsigned rngState = 1;
static unsigned rnd() { rngState = rngState * 1664525u + 1013904223u; return rngState >> 8; }
static float rndf() { return (float)(rnd() % 10000) / 10000.f; }

struct Case {
    const char* name;
    int desk;        // desk brightness
    int paper;       // paper brightness
    int textInk;     // darkness of the printed lines
    float margin;    // paper margin, fraction of the sheet
    float blur;      // softness of the paper outline, in pixels
    bool texture;    // add noise / gradient to the desk
};

// Render one synthetic photograph. q receives the truth corners in TL,TR,BR,BL order.
static Img renderCase(const Case& cs, int W, int H, float q[8], float rot, float persp) {
    Img im(W, H, 3);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float v = (float)cs.desk;
            if (cs.texture) {
                v += 26.f * ((float)x / W - 0.5f) + 14.f * ((float)y / H - 0.5f);
                v += (rndf() - 0.5f) * 8.f;
            }
            int c = (int)std::max(0.f, std::min(255.f, v));
            setPx(im, x, y, c, c, c);
        }

    // page corners: a rectangle scaled, rotated and pushed by perspective
    float cx = W * 0.5f, cy = H * 0.5f;
    float hw = W * 0.34f, hh = H * 0.36f;
    // shrink the sheet until it sits fully inside the picture, so the answer always exists
    const float cr = cosf(rot), sr = sinf(rot);
    auto corners = [&](float scale, float out[8]) {
        for (int i = 0; i < 4; i++) {
            float bx = (i == 0 || i == 3 ? -hw : hw) * scale;
            float by = (i < 2 ? -hh : hh) * scale;
            float f = 1.f + persp * ((i < 2 ? -1.f : 1.f));
            float x = bx * f, y = by * f;
            out[i * 2] = cx + (x * cr - y * sr);
            out[i * 2 + 1] = cy + (x * sr + y * cr);
        }
    };
    float scale = 1.f;
    for (int attempt = 0; attempt < 40; attempt++) {
        corners(scale, q);
        bool fits = true;
        for (int i = 0; i < 4 && fits; i++)
            if (q[i * 2] < 10 || q[i * 2 + 1] < 10 || q[i * 2] > W - 10 || q[i * 2 + 1] > H - 10)
                fits = false;
        if (fits) break;
        scale *= 0.95f;
    }
    corners(scale, q);

    // draw the sheet with 2x2 supersampling for a soft edge
    Hom Hm = unitSquareToQuad(q);
    Hom Hi = Hm.invert();
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int inside = 0, total = 0;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    double u, v;
                    if (!Hi.map(x + 0.25 + sx * 0.5, y + 0.25 + sy * 0.5, u, v)) continue;
                    total++;
                    if (u >= 0 && u <= 1 && v >= 0 && v <= 1) inside++;
                }
            if (!total || !inside) continue;
            float cov = (float)inside / (float)total;
            unsigned char* p = im.at(x, y);
            int pv = cs.paper + (int)((rndf() - 0.5f) * 4.f);
            p[0] = (unsigned char)(p[0] + (pv - p[0]) * cov);
            p[1] = (unsigned char)(p[1] + (pv - p[1]) * cov);
            p[2] = (unsigned char)(p[2] + (pv - p[2]) * cov);
        }

    // printed text: rows of short grey bars inside the margin
    const int rows = 12;
    for (int r = 0; r < rows; r++) {
        double v = cs.margin + (1.0 - 2.0 * cs.margin) * (r + 0.5) / rows;
        int bars = 6 + (int)(rnd() % 4);
        for (int b = 0; b < bars; b++) {
            // bar occupies part of a row
            double u0 = cs.margin + (1.0 - 2.0 * cs.margin) * (b / (double)bars);
            double u1 = u0 + (1.0 - 2.0 * cs.margin) / bars * 0.7;
            for (int t = 0; t < 24; t++) {
                double uu = u0 + (u1 - u0) * (t / 23.0);
                for (int k = -1; k <= 1; k++) {
                    double vv = v + k * 0.004;
                    double px, py;
                    if (!Hm.map(uu, vv, px, py)) continue;
                    int ix = (int)lround(px), iy = (int)lround(py);
                    if (ix < 0 || iy < 0 || ix >= W || iy >= H) continue;
                    unsigned char* p = im.at(ix, iy);
                    int ink = cs.textInk + (int)((rndf() - 0.5f) * 6.f);
                    p[0] = (unsigned char)(p[0] * 0.25f + ink * 0.75f);
                    p[1] = (unsigned char)(p[1] * 0.25f + ink * 0.75f);
                    p[2] = (unsigned char)(p[2] * 0.25f + ink * 0.75f);
                }
            }
        }
    }
    return im;
}

static float cornerError(const float truth[8], const float found[8]) {
    float t[8], f[8];
    orderPoints(truth, t);
    orderPoints(found, f);
    float worst = 0;
    for (int i = 0; i < 4; i++) {
        float dx = t[i * 2] - f[i * 2], dy = t[i * 2 + 1] - f[i * 2 + 1];
        worst = std::max(worst, sqrtf(dx * dx + dy * dy));
    }
    return worst;
}

int main(int argc, char** argv) {
    int reps = argc > 1 ? atoi(argv[1]) : 4;
    if (reps < 1) reps = 1;
    const bool verbose = getenv("QW_EVAL_VERBOSE") != nullptr;
    const char* dump = getenv("QW_EVAL_DUMP");

    Case cases[] = {
        {"normal",           96, 224, 60, 0.10f, 1.f, true},
        {"rotated",          96, 224, 60, 0.10f, 1.f, true},
        {"steep perspective",96, 224, 60, 0.10f, 1.f, true},
        {"low contrast",    150, 186, 120, 0.10f, 1.f, true},
        {"white on white",  236, 244, 150, 0.10f, 1.f, false},
        {"textured desk",    88, 228, 70, 0.10f, 1.f, true},
        {"fills the frame",  96, 224, 60, 0.04f, 1.f, true},
    };
    const int nCases = (int)(sizeof(cases) / sizeof(cases[0]));

    int total = 0, bad = 0, miss = 0;
    float allErr = 0, worstErr = 0;

    for (int ci = 0; ci < nCases; ci++) {
        float sum = 0, worst = 0, sumConf = 0;
        int n = 0, badHere = 0, missHere = 0;
        for (int k = 0; k < reps; k++) {
            rngState = 977u + (unsigned)ci * 7919u + (unsigned)k * 104729u;
            float rot = 0, persp = 0;
            int W = 1100, H = 800;
            if (ci == 1) rot = ((k % 2) ? -1.f : 1.f) * (0.15f + 0.18f * (k % 3));
            if (ci == 2) persp = 0.20f + 0.06f * (float)(k % 4);
            if (ci == 6) { W = 1300; H = 900; }

            float q[8];
            Img canvas = renderCase(cases[ci], W, H, q, rot, persp);

            float found[8];
            float conf = 0;
            bool ok = detectQuad(canvas, found, conf, 1000);
            n++;
            if (!ok) { missHere++; continue; }
            float e = cornerError(q, found);
            sum += e;
            sumConf += conf;
            worst = std::max(worst, e);
            if (e > 8.f) badHere++;

            if (verbose) {
                float t[8], f[8];
                orderPoints(q, t);
                orderPoints(found, f);
                printf("  %-16s rep%d truth", cases[ci].name, k);
                for (int i = 0; i < 4; i++) printf(" (%.0f,%.0f)", t[i * 2], t[i * 2 + 1]);
                printf("\n                        found");
                for (int i = 0; i < 4; i++) printf(" (%.0f,%.0f)", f[i * 2], f[i * 2 + 1]);
                printf("  err %.1f conf %.2f\n", e, conf);
            }
            if (dump && k == 0) {
                std::string path = std::string(dump);
                size_t dot = path.rfind('.');
                if (dot != std::string::npos)
                    path = path.substr(0, dot) + "_" + cases[ci].name + path.substr(dot);
                for (int i = 0; i < 4; i++) {   // mark the detection
                    int px = (int)found[i * 2], py = (int)found[i * 2 + 1];
                    for (int dy = -3; dy <= 3; dy++)
                        for (int dx = -3; dx <= 3; dx++) {
                            int xx = px + dx, yy = py + dy;
                            if (xx < 0 || yy < 0 || xx >= canvas.w || yy >= canvas.h) continue;
                            unsigned char* p = canvas.at(xx, yy);
                            p[0] = 255; p[1] = 0; p[2] = 0;
                        }
                }
                for (char& c : path) if (c == ' ') c = '_';
                saveImageFile(canvas, path.c_str());
            }
        }
        int scored = n - missHere;
        float mean = scored ? sum / scored : 0;
        printf("%-18s mean %6.1f px  worst %6.1f px  conf %.2f  >8px %d/%d%s\n",
               cases[ci].name, mean, worst, scored ? sumConf / scored : 0.f, badHere, scored,
               missHere ? "  (miss)" : "");
        allErr += sum;
        worstErr = std::max(worstErr, worst);
        total += scored;
        bad += badHere;
        miss += missHere;
    }

    float rate = total ? (float)bad / (float)total : 1.f;
    printf("\noverall: %d/%d over 8 px (%.0f%%), missed %d, mean %.1f px, worst %.1f px\n",
           bad, total + miss, rate * 100.f, miss, total ? allErr / total : 0.f, worstErr);
    return (rate <= 0.15f && miss == 0) ? 0 : 1;
}
