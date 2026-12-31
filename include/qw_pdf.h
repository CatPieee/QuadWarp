// A PDF writer, small enough to read in one sitting.
//
// Every scanner ends up at "one file, many pages", and that is the one thing a folder of
// PNGs cannot do. A PDF page here is nothing but a JPEG embedded raw (DCTDecode): no
// re-encoding, no dependencies, and the page geometry is the pixel size divided by the
// scan resolution, so a 300 dpi A4 scan comes out exactly 595 x 842 pt.
#pragma once
#include <string>
#include <vector>

// Page geometry. Fit makes the page exactly the scan; A4 and Letter put the scan on a sheet the
// printer actually has, centred, with a margin, and the orientation follows the scan.
enum QwPdfSize {
    QW_PDF_FIT = 0,
    QW_PDF_A4,
    QW_PDF_LETTER,
    QW_PDF_SIZE_COUNT
};

struct QwPdfLayout {
    int size = QW_PDF_FIT;
    double marginPt = 18.0;   // only used by A4 / Letter
};

struct QwPdfPage {
    std::vector<unsigned char> jpeg;   // baseline JPEG bytes, exactly as stored in the file
    int w = 0, h = 0;
    int c = 3;                         // 1 = the JPEG is grayscale (DeviceGray)
    int dpi = 300;                     // decides the page size; 0 or less falls back to 300
};

// A PDF text string, ready to be spliced after a key: plain ASCII goes in as a literal with the
// three characters that need escaping escaped, anything beyond that becomes a hex string of
// UTF-16BE with a BOM. PDF has no UTF-8 in that slot, and a file name dropped in raw comes out
// as mojibake in every reader -- which is what a Chinese scan title used to look like.
std::string qwPdfTextString(const std::string& utf8);

// Write `pages` to `path` in order. Returns false and fills `err` if the file cannot be
// written; an empty page list is refused rather than producing a PDF no viewer will open.
bool qwWritePdf(const char* path, const std::vector<QwPdfPage>& pages, std::string& err);
// Same, with a page size and margin. `title` goes into the document info dictionary; pass an
// empty string to have the file name used instead.
bool qwWritePdfWith(const char* path, const std::vector<QwPdfPage>& pages, const QwPdfLayout& layout,
                    const char* title, std::string& err);

// i18n key for a page size ("Fit the scan", "A4", "Letter").
const char* qwPdfSizeLabel(int size);
// Sheet size in points, orientation already applied to `w` x `h`.
void qwPdfSheet(int size, int imgW, int imgH, double& wPt, double& hPt);
