// A PDF writer, small enough to read in one sitting.
//
// Every scanner ends up at "one file, many pages", and that is the one thing a folder of
// PNGs cannot do. A PDF page here is nothing but a JPEG embedded raw (DCTDecode): no
// re-encoding, no dependencies, and the page geometry is the pixel size divided by the
// scan resolution, so a 300 dpi A4 scan comes out exactly 595 x 842 pt.
#pragma once
#include <string>
#include <vector>

struct QwPdfPage {
    std::vector<unsigned char> jpeg;   // baseline JPEG bytes, exactly as stored in the file
    int w = 0, h = 0;
    int c = 3;                         // 1 = the JPEG is grayscale (DeviceGray)
    int dpi = 300;                     // decides the page size; 0 or less falls back to 300
};

// Write `pages` to `path` in order. Returns false and fills `err` if the file cannot be
// written; an empty page list is refused rather than producing a PDF no viewer will open.
bool qwWritePdf(const char* path, const std::vector<QwPdfPage>& pages, std::string& err);
