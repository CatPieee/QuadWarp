// Image I/O. One header, two back ends:
//   macOS          ImageIO (HEIC, TIFF, WebP, PSD, GIF, BMP, ... and EXIF orientation)
//   Windows/Linux  stb_image + stb_image_write (JPEG, PNG, BMP, TGA, GIF, PSD, PNM, HDR)
//
// The pixel buffer keeps the channel count of the file it came from: 1 grayscale,
// 3 RGB, 4 RGBA. Saving writes that same layout back, in the format the file name asks
// for, so "open a PNG with alpha, get a PNG with alpha" needs no option anywhere.
#pragma once
#include "qw_core.h"
#ifdef __OBJC__
#import <CoreGraphics/CoreGraphics.h>
#endif

enum QwFormat {
    QW_FMT_UNKNOWN = 0,
    QW_FMT_PNG,
    QW_FMT_JPEG,
    QW_FMT_BMP,
    QW_FMT_TGA,
    QW_FMT_TIFF,
    QW_FMT_GIF,
    QW_FMT_WEBP,
    QW_FMT_HEIC,
    QW_FMT_PSD,
    QW_FMT_PNM,
    QW_FMT_HDR,
    QW_FMT_COUNT
};

// Expand a mix of image files and folders into a flat list of images: folders contribute
// their images (one level, name order), duplicates are dropped, input order is kept.
bool qwCollectImages(const std::vector<std::string>& inputs, std::vector<std::string>& out);

// Name order the way a person reads it: "scan 2" before "scan 10", digits compared as numbers,
// everything else case-insensitively. Used everywhere a folder is listed, so the page order of a
// scan job follows the order on the scanner, not the order of ASCII.
bool qwNaturalLess(const std::string& a, const std::string& b);

// Does this file name look like something QuadWarp wrote ("page_rectified.png",
// "page_校正2.jpg")? Folder scans skip those so a finished batch never lists its own
// results as work left to do.
bool qwLooksLikeOutput(const char* path);

// Extension (no dot) -> format, case-insensitive; QW_FMT_UNKNOWN when the name has none.
int qwFormatFromPath(const char* path);
// Format -> canonical extension ("png", "jpg", ...), "" for unknown.
const char* qwFormatExt(int fmt);
// Format -> display name ("PNG", "JPEG", ...), "" for unknown.
const char* qwFormatName(int fmt);
// What this build can decode / encode. Answered by the platform back end.
bool qwFormatCanRead(int fmt);
bool qwFormatCanWrite(int fmt);
// Format to save in when the user did not ask: the source's own, or PNG when that one
// cannot be written (e.g. a PSD that was only read).
int qwSaveFormatFor(const char* sourcePath);

Img loadImageFile(const char* path);
// A small copy for lists and thumbnails: at most maxSide pixels on the long edge, RGB.
// Grayscale files come back as 3 channels, because a list wants colour.
Img loadImageThumb(const char* path, int maxSide);
// Format comes from the extension of `path`; quality only matters for lossy formats.
// `dpi` writes the resolution into the file (PNG pHYs, JPEG/JFIF density) so a print comes
// out at the size a scan of that resolution should be; 0 leaves the file without one.
bool saveImageFile(const Img& img, const char* path, int quality = 95, int dpi = 0);

// The three saving presets, as a name rather than a number. JPEG is the only lossy format the
// writers produce, so a preset is a JPEG quality and nothing else: Small 70, Balanced 82,
// High 92. PNG, TIFF and BMP ignore it, which is why the status line only mentions it for JPEG.
enum QwQuality {
    QW_QUAL_SMALL = 0,
    QW_QUAL_BALANCED,
    QW_QUAL_HIGH,
    QW_QUAL_COUNT
};

inline int qwQualityJpeg(int quality) {
    switch (quality) {
        case QW_QUAL_SMALL: return 70;
        case QW_QUAL_BALANCED: return 82;
        default: return 92;
    }
}

// English label; the UI passes it through T() to translate ("Small", "Balanced", "High").
inline const char* qwQualityLabel(int quality) {
    switch (quality) {
        case QW_QUAL_SMALL: return "Small";
        case QW_QUAL_BALANCED: return "Balanced";
        default: return "High";
    }
}
// Encode into memory instead of a file, format from `ext` ("jpg", "png"). A PDF page wants
// JPEG bytes it can embed as they are, and nothing here should go through a temp file.
bool encodeImageToMemory(const Img& img, const char* ext, int quality,
                         std::vector<unsigned char>& out);
#ifndef __APPLE__
// PNG bytes in memory, for the clipboard. The macOS back end hands ImageIO the pixels
// instead, so this exists only where the stb writers do the work.
bool encodePngToMemory(const Img& img, std::vector<unsigned char>& out);
#endif

#ifdef __OBJC__
// Build a CGImage from a 1/3/4-channel buffer (the caller releases it).
CGImageRef ImgToCGImage(const Img& img);
// Convert a CGImage into a 1/3/4-channel buffer (alpha kept, transparent composited on white).
Img ImgFromCGImage(CGImageRef cg);
#endif
