#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#include "qw_io.h"

#include <algorithm>
#include <cstring>
#include <vector>

static void freeBuf(void* info, const void* data, size_t size) { free((void*)data); }

Img ImgFromCGImage(CGImageRef cg) {
    Img out;
    if (!cg) return out;
    size_t w = CGImageGetWidth(cg), h = CGImageGetHeight(cg);
    if (w == 0 || h == 0 || w > 40000 || h > 40000) return out;

    const CGImageAlphaInfo ai = CGImageGetAlphaInfo(cg);
    const bool hasAlpha = !(ai == kCGImageAlphaNone || ai == kCGImageAlphaNoneSkipLast ||
                            ai == kCGImageAlphaNoneSkipFirst);

    // The bitmap context is always 32bpp RGBA; afterwards the buffer is narrowed to the
    // layout the file actually had, so a grayscale scan stays grayscale and a cut-out
    // keeps its transparency. A file without alpha is drawn on white, which is what the
    // rest of the pipeline assumes for opaque pixels.
    std::vector<unsigned char> rgba((size_t)w * h * 4, 0);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(rgba.data(), w, h, 8, w * 4, cs,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) return Img();
    if (!hasAlpha) {
        CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
        CGContextFillRect(ctx, CGRectMake(0, 0, w, h));
    }
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), cg);
    CGContextRelease(ctx);
    CGColorSpaceRef srcCs = CGImageGetColorSpace(cg);
    const bool mono = srcCs && CGColorSpaceGetModel(srcCs) == kCGColorSpaceModelMonochrome;

    const int c = hasAlpha ? 4 : (mono ? 1 : 3);
    out = Img((int)w, (int)h, c);
    for (size_t i = 0, n = w * h; i < n; i++) {
        const unsigned char* s4 = &rgba[i * 4];
        unsigned char* d = &out.px[i * (size_t)c];
        if (c == 4) {
            const unsigned a = s4[3];
            if (a == 255 || a == 0) {
                d[0] = s4[0]; d[1] = s4[1]; d[2] = s4[2];
            } else {   // the context premultiplied; the file did not
                d[0] = (unsigned char)(((s4[0] * 255u + a / 2) / a > 255u) ? 255u : (s4[0] * 255u + a / 2) / a);
                d[1] = (unsigned char)(((s4[1] * 255u + a / 2) / a > 255u) ? 255u : (s4[1] * 255u + a / 2) / a);
                d[2] = (unsigned char)(((s4[2] * 255u + a / 2) / a > 255u) ? 255u : (s4[2] * 255u + a / 2) / a);
            }
            d[3] = s4[3];
        } else if (c == 1) {
            d[0] = s4[0];
        } else {
            const unsigned a = s4[3];
            if (a == 255) { d[0] = s4[0]; d[1] = s4[1]; d[2] = s4[2]; }
            else {   // flatten transparency onto white
                d[0] = (unsigned char)((s4[0] * a + 255 * (255 - a)) / 255);
                d[1] = (unsigned char)((s4[1] * a + 255 * (255 - a)) / 255);
                d[2] = (unsigned char)((s4[2] * a + 255 * (255 - a)) / 255);
            }
        }
    }
    return out;
}

// Turn the EXIF orientation into an actual pixel layout
static CGImageRef applyOrientation(CGImageRef src, int o) {
    if (o <= 1 || o > 8) return CGImageRetain(src);
    size_t w = CGImageGetWidth(src), h = CGImageGetHeight(src);
    bool swap = (o >= 5);
    size_t ow = swap ? h : w, oh = swap ? w : h;
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL, ow, oh, 8, 0, cs,
                                             kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    if (!ctx) return CGImageRetain(src);
    CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, ow, oh));
    // build the transform step by step
    switch (o) {
        case 2: CGContextTranslateCTM(ctx, ow, 0); CGContextScaleCTM(ctx, -1, 1); break;
        case 3: CGContextTranslateCTM(ctx, ow, oh); CGContextRotateCTM(ctx, M_PI); break;
        case 4: CGContextTranslateCTM(ctx, 0, oh); CGContextScaleCTM(ctx, 1, -1); break;
        case 5: CGContextRotateCTM(ctx, M_PI / 2); CGContextScaleCTM(ctx, 1, -1); break;
        case 6: CGContextTranslateCTM(ctx, ow, 0); CGContextRotateCTM(ctx, M_PI / 2); break;
        case 7: CGContextTranslateCTM(ctx, ow, oh); CGContextRotateCTM(ctx, M_PI / 2);
                CGContextScaleCTM(ctx, -1, 1); break;
        case 8: CGContextTranslateCTM(ctx, 0, oh); CGContextRotateCTM(ctx, -M_PI / 2); break;
        default: break;
    }
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), src);
    CGImageRef out = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    return out;
}

Img loadImageFile(const char* path) {
    @autoreleasepool {
        NSString* p = [NSString stringWithUTF8String:path];
        NSURL* url = [NSURL fileURLWithPath:p];
        CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        if (!src) return Img();
        CGImageRef cg = CGImageSourceCreateImageAtIndex(src, 0, NULL);
        int orient = 1;
        CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(src, 0, NULL);
        if (props) {
            CFTypeRef v = CFDictionaryGetValue(props, kCGImagePropertyOrientation);
            if (v) {
                int o = 1;
                CFNumberGetValue((CFNumberRef)v, kCFNumberIntType, &o);
                orient = o;
            }
            CFRelease(props);
        }
        CFRelease(src);
        if (!cg) return Img();
        CGImageRef fixed = applyOrientation(cg, orient);
        CGImageRelease(cg);
        Img out = ImgFromCGImage(fixed);
        CGImageRelease(fixed);
        return out;
    }
}

Img loadImageThumb(const char* path, int maxSide) {
    @autoreleasepool {
        NSString* p = [NSString stringWithUTF8String:path];
        NSURL* url = [NSURL fileURLWithPath:p];
        CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        if (!src) return Img();
        // ImageIO decodes straight to the small size: a 40 MP JPEG costs a few
        // milliseconds here instead of a hundred
        NSDictionary* opts = @{
            (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
            (id)kCGImageSourceCreateThumbnailWithTransform : @YES,
            (id)kCGImageSourceThumbnailMaxPixelSize : @(maxSide > 0 ? maxSide : 64)
        };
        CGImageRef cg = CGImageSourceCreateThumbnailAtIndex(src, 0, (__bridge CFDictionaryRef)opts);
        CFRelease(src);
        if (!cg) return Img();
        Img out = ImgFromCGImage(cg);
        CGImageRelease(cg);
        if (out.c == 4) {          // lists want flat colour: composite alpha on white
            Img flat(out.w, out.h, 3);
            for (int i = 0; i < out.w * out.h; i++) {
                const unsigned char* s = &out.px[(size_t)i * 4];
                unsigned char* d = &flat.px[(size_t)i * 3];
                const int a = s[3];
                for (int k = 0; k < 3; k++) d[k] = (unsigned char)((s[k] * a + 255 * (255 - a)) / 255);
            }
            return flat;
        }
        if (out.c == 1) {
            Img rgb(out.w, out.h, 3);
            for (int i = 0; i < out.w * out.h; i++) {
                const unsigned char v = out.px[(size_t)i];
                for (int k = 0; k < 3; k++) rgb.px[(size_t)i * 3 + k] = v;
            }
            return rgb;
        }
        return out;
    }
}

// Which format each kind of file is on this system. Both directions go through the same
// table, and the write side is checked at run time: ImageIO only gained WebP writing in
// macOS 14, so it must not be advertised on an older system.
static CFStringRef typeForFormat(int fmt) {
    switch (fmt) {
        case QW_FMT_PNG: return CFSTR("public.png");
        case QW_FMT_JPEG: return CFSTR("public.jpeg");
        case QW_FMT_TIFF: return CFSTR("public.tiff");
        case QW_FMT_BMP: return CFSTR("com.microsoft.bmp");
        case QW_FMT_GIF: return CFSTR("com.compuserve.gif");
        case QW_FMT_WEBP: return CFSTR("org.webmproject.webp");
        case QW_FMT_HEIC: return CFSTR("public.heic");
        case QW_FMT_PSD: return CFSTR("com.adobe.photoshop-image");
        case QW_FMT_TGA: return CFSTR("com.truevision.tga-image");
        default: return NULL;
    }
}

static bool systemKnows(CFArrayRef types, CFStringRef wanted) {
    if (!types || !wanted) return false;
    const CFIndex n = CFArrayGetCount(types);
    for (CFIndex i = 0; i < n; i++) {
        CFStringRef t = (CFStringRef)CFArrayGetValueAtIndex(types, i);
        if (CFEqual(t, wanted)) return true;
    }
    return false;
}

bool qwFormatCanRead(int fmt) {
    CFStringRef type = typeForFormat(fmt);
    if (!type) return false;
    CFArrayRef types = CGImageSourceCopyTypeIdentifiers();
    const bool ok = systemKnows(types, type);
    if (types) CFRelease(types);
    return ok;
}

bool qwFormatCanWrite(int fmt) {
    CFStringRef type = typeForFormat(fmt);
    if (!type) return false;
    CFArrayRef types = CGImageDestinationCopyTypeIdentifiers();
    const bool ok = systemKnows(types, type);
    if (types) CFRelease(types);
    return ok;
}

CGImageRef ImgToCGImage(const Img& img) {
    if (!img.ok()) return NULL;
    if (img.c == 1) {   // grayscale, 8 bits per pixel
        const size_t n = (size_t)img.w * img.h;
        unsigned char* buf = (unsigned char*)malloc(n);
        if (!buf) return NULL;
        memcpy(buf, img.px.data(), n);
        CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, buf, n, freeBuf);
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray();
        CGImageRef cg = CGImageCreate(img.w, img.h, 8, 8, (size_t)img.w, cs,
                                      kCGImageAlphaNone, provider, NULL, false,
                                      kCGRenderingIntentDefault);
        CGColorSpaceRelease(cs);
        CGDataProviderRelease(provider);
        return cg;
    }
    if (img.c == 4) {   // RGBA, straight (not premultiplied) alpha
        const size_t n = (size_t)img.w * img.h * 4;
        unsigned char* buf = (unsigned char*)malloc(n);
        if (!buf) return NULL;
        memcpy(buf, img.px.data(), n);
        CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, buf, n, freeBuf);
        CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGImageRef cg = CGImageCreate(img.w, img.h, 8, 32, (size_t)img.w * 4, cs,
                                      kCGImageAlphaLast | kCGBitmapByteOrderDefault, provider,
                                      NULL, false, kCGRenderingIntentDefault);
        CGColorSpaceRelease(cs);
        CGDataProviderRelease(provider);
        return cg;
    }
    const size_t nbytes = (size_t)img.w * img.h * 3;
    unsigned char* buf = (unsigned char*)malloc(nbytes);
    if (!buf) return NULL;
    memcpy(buf, img.px.data(), nbytes);
    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, buf, nbytes, freeBuf);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGImageRef cg = CGImageCreate(img.w, img.h, 8, 24, (size_t)img.w * 3, cs,
                                  kCGImageAlphaNone | kCGBitmapByteOrderDefault,
                                  provider, NULL, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(cs);
    CGDataProviderRelease(provider);
    return cg;
}

bool saveImageFile(const Img& img, const char* path, int quality, int dpi) {
    if (!img.ok() || !path) return false;
    const int fmt = qwFormatFromPath(path);
    CFStringRef type = typeForFormat(fmt);
    if (!type) type = CFSTR("public.png");   // no extension: PNG, as everywhere else
    @autoreleasepool {
        NSString* p = [NSString stringWithUTF8String:path];
        NSURL* url = [NSURL fileURLWithPath:p];
        CGImageDestinationRef dst = CGImageDestinationCreateWithURL(
            (__bridge CFURLRef)url, type, 1, NULL);
        if (!dst) return false;

        CGImageRef cg = ImgToCGImage(img);
        if (!cg) { CFRelease(dst); return false; }

        NSMutableDictionary* opts = [NSMutableDictionary dictionary];
        if (fmt == QW_FMT_JPEG || fmt == QW_FMT_HEIC || fmt == QW_FMT_WEBP) {
            if (quality < 1) quality = 1;
            if (quality > 100) quality = 100;
            opts[(__bridge NSString*)kCGImageDestinationLossyCompressionQuality] =
                @(quality / 100.0);
        }
        if (dpi > 0) {   // PNG gets a pHYs chunk from this, JPEG a JFIF density
            opts[(__bridge NSString*)kCGImagePropertyDPIWidth] = @(dpi);
            opts[(__bridge NSString*)kCGImagePropertyDPIHeight] = @(dpi);
        }
        CGImageDestinationAddImage(dst, cg, (__bridge CFDictionaryRef)opts);
        bool ok = CGImageDestinationFinalize(dst);
        CGImageRelease(cg);
        CFRelease(dst);
        return ok;
    }
}

bool encodeImageToMemory(const Img& img, const char* ext, int quality,
                         std::vector<unsigned char>& out) {
    out.clear();
    if (!img.ok() || !ext) return false;
    const std::string name = std::string("x.") + ext;
    const int fmt = qwFormatFromPath(name.c_str());
    CFStringRef type = typeForFormat(fmt);
    if (!type) return false;
    @autoreleasepool {
        CGImageRef cg = ImgToCGImage(img);
        if (!cg) return false;
        CFMutableDataRef data = CFDataCreateMutable(NULL, 0);
        if (!data) { CGImageRelease(cg); return false; }
        CGImageDestinationRef dst = CGImageDestinationCreateWithData(data, type, 1, NULL);
        if (!dst) { CFRelease(data); CGImageRelease(cg); return false; }

        NSMutableDictionary* opts = [NSMutableDictionary dictionary];
        if (fmt == QW_FMT_JPEG || fmt == QW_FMT_HEIC || fmt == QW_FMT_WEBP) {
            if (quality < 1) quality = 1;
            if (quality > 100) quality = 100;
            opts[(__bridge NSString*)kCGImageDestinationLossyCompressionQuality] =
                @(quality / 100.0);
        }
        CGImageDestinationAddImage(dst, cg, (__bridge CFDictionaryRef)opts);
        const bool ok = CGImageDestinationFinalize(dst);
        if (ok) {
            const CFIndex n = CFDataGetLength(data);
            const UInt8* bytes = CFDataGetBytePtr(data);
            out.assign(bytes, bytes + n);
        }
        CFRelease(dst);
        CFRelease(data);
        CGImageRelease(cg);
        return ok && !out.empty();
    }
}
