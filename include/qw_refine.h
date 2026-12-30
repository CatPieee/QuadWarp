// The last two degrees, and the sliver of table.
//
// The warp puts the page square to the frame, but "square" is only as good as the four points
// the user placed: a degree or two of residual rotation is normal, and text that is almost
// level looks worse than text that is plainly crooked. After straightening, the edges of the
// warp usually still carry a band of desk or a fold shadow -- trimming the uniform frame is
// what turns the result from "a photo that was corrected" into "a scan".
#pragma once
#include "qw_core.h"

enum QwRefine {
    QW_REFINE_OFF = 0,             // the warp, untouched
    QW_REFINE_STRAIGHTEN,          // rotate out the residual skew
    QW_REFINE_STRAIGHTEN_TRIM,     // ... then cut the uniform border
    QW_REFINE_COUNT
};

// i18n key for the mode ("Off", "Straighten", "Straighten + trim").
const char* qwRefineLabel(int mode);

struct QwRefineResult {
    double skewDeg = 0;    // the skew it measured: positive = the ink ran downhill to the right
    int cutL = 0, cutT = 0, cutR = 0, cutB = 0;   // pixels removed per side
};

// Apply the mode in place. Returns what it did, for the status line and the tests.
QwRefineResult qwRefine(Img& img, int mode);

// Residual skew in degrees, positive when the ink runs downhill to the right. Measured on the
// projection profile: at the correct angle the rows of text stack into few, deep peaks, and the
// sum of squared differences between neighbouring row counts is maximal.
double qwEstimateSkew(const Img& img, double maxDeg = 6.0);

// Rotate about the centre by `deg` degrees, bilinear, same canvas (the corners go, which the
// trim then removes).
Img qwRotate(const Img& src, double deg);

// Cut paper-coloured bands off the four edges, keeping `inset` pixels of paper. False when
// there is nothing worth cutting.
bool qwTrimMargins(Img& img, int inset, int cut[4]);
