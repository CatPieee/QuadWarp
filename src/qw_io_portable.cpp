// Portable image I/O (non-Apple platforms): stb_image + stb_image_write, no system deps
// Apple platforms use qw_io.mm (ImageIO); both implement the same interface
#include "qw_io.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_PNM
#include "../third_party/stb/stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb/stb_image_write.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef _WIN32
#  include <windows.h>
#endif

namespace {

// On Windows fopen reads the file name in the local code page, which corrupts
// non-ASCII paths. Convention: every incoming path is UTF-8, and on Windows it is
// widened before the file is opened.
#ifdef _WIN32
std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
#endif

FILE* openUtf8(const char* path, const char* mode) {
#ifdef _WIN32
    std::wstring wpath = utf8ToWide(path);
    std::wstring wmode;
    for (const char* p = mode; *p; p++) wmode.push_back((wchar_t)*p);
    return _wfopen(wpath.c_str(), wmode.c_str());
#else
    return fopen(path, mode);
#endif
}

std::vector<unsigned char> readAll(const char* path, bool& ok) {
    ok = false;
    FILE* f = openUtf8(path, "rb");
    if (!f) return {};
    std::vector<unsigned char> buf;
    unsigned char tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0)
        buf.insert(buf.end(), tmp, tmp + n);
    fclose(f);
    ok = !buf.empty();
    return buf;
}

// Read 0x0112 Orientation from the JPEG APP1/EXIF segment; returns 1 when absent
int exifOrientation(const unsigned char* d, size_t n) {
    if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return 1;
    size_t i = 2;
    while (i + 4 <= n) {
        if (d[i] != 0xFF) { i++; continue; }
        unsigned char marker = d[i + 1];
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) { i += 2; continue; }
        if (marker == 0xDA) break;                       // reached the image data
        size_t len = (size_t)d[i + 2] * 256 + d[i + 3];
        const unsigned char* seg = d + i + 4;
        size_t segLen = len >= 2 ? len - 2 : 0;
        if (marker == 0xE1 && segLen > 6 && memcmp(seg, "Exif\0\0", 6) == 0) {
            const unsigned char* t = seg + 6;
            size_t tn = segLen - 6;
            if (tn < 8) return 1;
            bool le;
            if (t[0] == 'I' && t[1] == 'I') le = true;
            else if (t[0] == 'M' && t[1] == 'M') le = false;
            else return 1;
            auto rd16 = [&](size_t o) -> unsigned {
                if (o + 2 > tn) return 0;
                return le ? (t[o] | (t[o + 1] << 8)) : ((t[o] << 8) | t[o + 1]);
            };
            auto rd32 = [&](size_t o) -> unsigned {
                if (o + 4 > tn) return 0;
                return le ? (t[o] | (t[o + 1] << 8) | (t[o + 2] << 16) | ((unsigned)t[o + 3] << 24))
                          : (((unsigned)t[o] << 24) | (t[o + 1] << 16) | (t[o + 2] << 8) | t[o + 3]);
            };
            unsigned ifd = rd32(4);
            unsigned count = rd16(ifd);
            for (unsigned k = 0; k < count; k++) {
                size_t e = ifd + 2 + (size_t)k * 12;
                if (e + 12 > tn) break;
                if (rd16(e) == 0x0112) {
                    unsigned v = rd16(e + 8);
                    if (v >= 1 && v <= 8) return (int)v;
                    return 1;
                }
            }
            return 1;
        }
        i += 2 + len;
    }
    return 1;
}

// Apply the EXIF orientation to the pixels
Img applyOrientation(const Img& src, int o) {
    if (o <= 1 || o > 8 || !src.ok()) return src;
    bool swap = (o >= 5);                                  // 5..8 swap width and height
    Img dst(swap ? src.h : src.w, swap ? src.w : src.h, src.c);
    for (int y = 0; y < src.h; y++) {
        for (int x = 0; x < src.w; x++) {
            int dx, dy;
            switch (o) {
                case 2: dx = src.w - 1 - x; dy = y; break;
                case 3: dx = src.w - 1 - x; dy = src.h - 1 - y; break;
                case 4: dx = x; dy = src.h - 1 - y; break;
                case 5: dx = y; dy = x; break;
                case 6: dx = src.h - 1 - y; dy = x; break;
                case 7: dx = src.h - 1 - y; dy = src.w - 1 - x; break;
                default: dx = y; dy = src.w - 1 - x; break;    // 8
            }
            memcpy(dst.at(dx, dy), src.at(x, y), src.c);
        }
    }
    return dst;
}

}  // namespace

Img loadImageFile(const char* path) {
    bool ok = false;
    std::vector<unsigned char> buf = readAll(path, ok);
    if (!ok) return Img();
    int w = 0, h = 0, comp = 0;
    unsigned char* data = stbi_load_from_memory(buf.data(), (int)buf.size(), &w, &h, &comp, 3);
    if (!data) return Img();
    Img im(w, h, 3);
    memcpy(im.px.data(), data, (size_t)w * h * 3);
    stbi_image_free(data);
    return applyOrientation(im, exifOrientation(buf.data(), buf.size()));
}

struct FileSink { FILE* f; bool ok; };

void writeToFile(void* ctx, void* data, int size) {
    FileSink* sink = (FileSink*)ctx;
    if (fwrite(data, 1, (size_t)size, sink->f) != (size_t)size) sink->ok = false;
}

bool saveImageFile(const Img& img, const char* path, bool jpeg, int quality) {
    if (!img.ok()) return false;
    FILE* f = openUtf8(path, "wb");
    if (!f) return false;
    FileSink sink{f, true};
    int rc;
    if (jpeg)
        rc = stbi_write_jpg_to_func(writeToFile, &sink, img.w, img.h, img.c, img.px.data(), quality);
    else
        rc = stbi_write_png_to_func(writeToFile, &sink, img.w, img.h, img.c, img.px.data(), img.w * img.c);
    fclose(f);
    return rc != 0 && sink.ok;
}
