// Image I/O through ImageIO: reads HEIC/TIFF/WebP and applies the EXIF orientation.
#pragma once
#include "qw_core.h"
#ifdef __OBJC__
#import <CoreGraphics/CoreGraphics.h>
#endif

Img loadImageFile(const char* path);
#ifdef __OBJC__
// Build a CGImage from an RGB buffer (the caller releases it).
CGImageRef ImgToCGImage(const Img& img);
// Convert a CGImage into an RGB buffer (transparent areas composited on white).
Img ImgFromCGImage(CGImageRef cg);
#endif
bool saveImageFile(const Img& img, const char* path, bool jpeg, int quality = 95);
