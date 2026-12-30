// Document cleanup, applied after the quad is squared up.
//
// A phone photo of a page is rarely ready to print: the paper carries the lamp's shadow,
// the white is grey, and thin type has gone soft from the resampling the warp just did.
// These three modes are the whole vocabulary a scan app needs, and each one is a few
// passes over the pixels -- no library, no model, nothing to download.
//
//   Original       untouched
//   Grayscale      luminance only, a mild unsharp mask on top
//   Black & white  Sauvola local threshold: paper goes white, type goes black, and uneven
//                  lighting does not turn half the page into ink
//   Shadow off     divide by a blurred copy of itself, so the lamp gradient and the
//                  vignetting flatten out while the type stays
#pragma once
#include "qw_core.h"

enum QwEnhance {
    QW_ENH_OFF = 0,
    QW_ENH_GRAY,
    QW_ENH_BW,
    QW_ENH_SHADOW,
    QW_ENH_COUNT
};

// i18n key for the mode ("Original", "Grayscale", "Black & white", "Shadow off").
const char* qwEnhanceLabel(int mode);

// Clean the image up in place. Keeps the channel count except for Grayscale and Black &
// white, which become 1-channel -- a document scan does not need three copies of the same
// number, and the PNG gets smaller for it.
void qwEnhance(Img& img, int mode);

// Unsharp mask, in place, on a 1- or 3-channel image. `amount` 0..1.
void qwSharpen(Img& img, float amount);
