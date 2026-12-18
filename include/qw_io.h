// 图像读写：走系统 ImageIO，能读 HEIC/TIFF/WebP 等，自己处理 EXIF 方向
#pragma once
#include "qw_core.h"
#ifdef __OBJC__
#import <CoreGraphics/CoreGraphics.h>
#endif

Img loadImageFile(const char* path);
#ifdef __OBJC__
// 由 RGB 缓冲建立 CGImage（调用方负责 CGImageRelease）
CGImageRef ImgToCGImage(const Img& img);
// 由 CGImage 转成 RGB 缓冲（透明处按白底合成）
Img ImgFromCGImage(CGImageRef cg);
#endif
bool saveImageFile(const Img& img, const char* path, bool jpeg, int quality = 95);
