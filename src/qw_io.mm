#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#include "qw_io.h"

static void freeBuf(void* info, const void* data, size_t size) { free((void*)data); }

Img ImgFromCGImage(CGImageRef cg) {
    Img out;
    if (!cg) return out;
    size_t w = CGImageGetWidth(cg), h = CGImageGetHeight(cg);
    if (w == 0 || h == 0 || w > 40000 || h > 40000) return out;
    // The CoreGraphics bitmap context is 32bpp only, so draw into RGBA and strip alpha after
    std::vector<unsigned char> rgba((size_t)w * h * 4, 255);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(rgba.data(), w, h, 8, w * 4, cs,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) { out = Img(); return out; }
    CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, w, h));
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), cg);
    CGContextRelease(ctx);

    out = Img((int)w, (int)h, 3);
    for (size_t i = 0, n = w * h; i < n; i++) {
        const unsigned char* s4 = &rgba[i * 4];
        unsigned char* d3 = &out.px[i * 3];
        unsigned a = s4[3];
        if (a == 255) { d3[0] = s4[0]; d3[1] = s4[1]; d3[2] = s4[2]; }
        else {  // composite transparent areas on white
            d3[0] = (unsigned char)((s4[0] * a + 255 * (255 - a)) / 255);
            d3[1] = (unsigned char)((s4[1] * a + 255 * (255 - a)) / 255);
            d3[2] = (unsigned char)((s4[2] * a + 255 * (255 - a)) / 255);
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

CGImageRef ImgToCGImage(const Img& img) {
    if (!img.ok()) return NULL;
    size_t nbytes = (size_t)img.w * img.h * img.c;
    unsigned char* buf = (unsigned char*)malloc(nbytes);
    if (!buf) return NULL;
    memcpy(buf, img.px.data(), nbytes);
    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, buf, nbytes, freeBuf);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGImageRef cg = CGImageCreate(img.w, img.h, 8, 24, (size_t)img.w * img.c, cs,
                                  kCGImageAlphaNone | kCGBitmapByteOrderDefault,
                                  provider, NULL, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(cs);
    CGDataProviderRelease(provider);
    return cg;
}

bool saveImageFile(const Img& img, const char* path, bool jpeg, int quality) {
    if (!img.ok()) return false;
    @autoreleasepool {
        NSString* p = [NSString stringWithUTF8String:path];
        CFStringRef type = jpeg ? CFSTR("public.jpeg") : CFSTR("public.png");
        NSURL* url = [NSURL fileURLWithPath:p];
        CGImageDestinationRef dst = CGImageDestinationCreateWithURL(
            (__bridge CFURLRef)url, type, 1, NULL);
        if (!dst) return false;

        CGImageRef cg = ImgToCGImage(img);
        if (!cg) { CFRelease(dst); return false; }

        NSMutableDictionary* opts = [NSMutableDictionary dictionary];
        if (jpeg) {
            opts[(__bridge NSString*)kCGImageDestinationLossyCompressionQuality] =
                @(quality / 100.0);
        }
        CGImageDestinationAddImage(dst, cg, (__bridge CFDictionaryRef)opts);
        bool ok = CGImageDestinationFinalize(dst);
        CGImageRelease(cg);
        CFRelease(dst);
        return ok;
    }
}
