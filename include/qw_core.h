// QuadWarp -- algorithm core (plain C++, no third-party libraries)
#pragma once
#include <vector>
#include <cstdint>
#include <string>

// 8-bit RGB image. c == 1 means grayscale.
struct Img {
    int w = 0, h = 0, c = 3;
    std::vector<unsigned char> px;

    Img() {}
    Img(int W, int H, int C = 3) : w(W), h(H), c(C), px((size_t)W * H * C, 0) {}
    bool ok() const { return w > 0 && h > 0 && px.size() >= (size_t)w * h * c; }
    unsigned char* row(int y) { return px.data() + (size_t)y * w * c; }
    const unsigned char* row(int y) const { return px.data() + (size_t)y * w * c; }
    unsigned char* at(int x, int y) { return row(y) + (size_t)x * c; }
    const unsigned char* at(int x, int y) const { return row(y) + (size_t)x * c; }
};

// Sort four points given in any order into [top-left, top-right, bottom-right, bottom-left]
void orderPoints(const float in[8], float out[8]);

// Estimate the output size from the edge lengths of the quad
void autoSize(const float quad[8], int& outW, int& outH);

// Perspective transform: quad are the four corners in image coordinates, the output is
// the squared-up outW x outH rectangle. When shrinking it supersamples first and then
// area-averages, so printed halftones do not turn into moire.
Img warpByQuad(const Img& src, const float quad[8], int outW, int outH);

// Eight handles: the four corners plus one bend point per edge, `mids` in corner order --
// mids[0] sits on the edge from corner 0 to corner 1, and so on. Passing all four bend points
// on their plain midpoints gives the ordinary square-up.
//
// orderHandles sorts the corners the way orderPoints does and carries the bend points with
// them, so a quad clicked in any order still lines up.
void orderHandles(const float quadIn[8], const float midsIn[8], float quadOut[8], float midsOut[8]);

// Warp through the eight handles. The surface is a 2x2 patch of bilinear cells: continuous
// across every cell border and passing exactly through all eight points. Not one homography
// per cell, because two projective maps sharing an edge disagree on how that edge is
// parameterised and the seam shows as a doubled line of pixels.
Img warpByMesh(const Img& src, const float quad[8], const float mids[8], int outW, int outH);

Img resizeArea(const Img& src, int W, int H);
Img toGray(const Img& src);

// Detection: find the quadrilateral that looks most like one sheet or screen.
// Returns whether one was found; score is the confidence, 0..1.
bool detectQuad(const Img& rgb, float out[8], float& score, int work = 1000);

// Magnetic snapping. A Harris response map is built once per image; while a corner is
// dragged the front end asks for the strongest corner inside a small radius and jumps
// there, so a click never lands two pixels off the real edge intersection.
struct QwCorners {
    int w = 0, h = 0;          // map size in cells
    int step = 1;              // image pixels per cell
    float peak = 0;            // strongest response, for the relative threshold
    std::vector<float> r;      // Harris response per cell

    bool ok() const { return w > 2 && h > 2 && r.size() == (size_t)w * h; }
    float at(int mx, int my) const {
        mx = mx < 0 ? 0 : (mx >= w ? w - 1 : mx);
        my = my < 0 ? 0 : (my >= h ? h - 1 : my);
        return r[(size_t)my * w + mx];
    }
};

// Downscale to roughly "work" pixels on the long side, then score every cell.
void buildCorners(const Img& rgb, QwCorners& out, int work = 1400);

// Strongest corner within "radius" image pixels of (x, y). Returns false when the
// neighbourhood is flat, so plain sky or paper never grabs the pointer.
bool snapToCorner(const QwCorners& c, float x, float y, float radius, float& ox, float& oy);
