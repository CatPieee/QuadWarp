// Portable image I/O (non-Apple platforms): stb_image + stb_image_write, no system deps
// Apple platforms use qw_io.mm (ImageIO); both implement the same interface
#include "qw_io.h"
#include "qw_tiff.h"

#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/stb/stb_image.h"      // every format stb knows: JPEG, PNG, BMP, TGA,
                                               // GIF, PSD, PNM, HDR, PIC

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb/stb_image_write.h"

#include <cmath>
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
    // comp is the file's own channel count: 1 gray, 2 gray+alpha, 3 RGB, 4 RGBA
    unsigned char* data = stbi_load_from_memory(buf.data(), (int)buf.size(), &w, &h, &comp, 0);
    if (!data) {
        // stb has no TIFF decoder, so the file we wrote a moment ago needs our own reader
        Img tif;
        int pages = 0;
        if (qwReadTiffPage(path, 0, tif, &pages)) return tif;
        return Img();
    }

    const int c = (comp == 2) ? 4 : (comp == 0 ? 3 : comp);
    Img im(w, h, c);
    const unsigned char* src = data;
    unsigned char* dst = im.px.data();
    if (comp == c) {
        memcpy(dst, data, (size_t)w * h * c);
    } else {   // gray + alpha becomes RGBA, so the alpha survives
        for (size_t i = 0, n = (size_t)w * h; i < n; i++) {
            dst[i * 4 + 0] = src[i * 2 + 0];
            dst[i * 4 + 1] = src[i * 2 + 0];
            dst[i * 4 + 2] = src[i * 2 + 0];
            dst[i * 4 + 3] = src[i * 2 + 1];
        }
    }
    stbi_image_free(data);
    return applyOrientation(im, exifOrientation(buf.data(), buf.size()));
}

Img loadImageThumb(const char* path, int maxSide) {
    // stb decodes at full size, so the saving here is that the big buffer is dropped at
    // once and only a small one is kept; a 40 MP JPEG still costs ~100 ms per file
    Img full = loadImageFile(path);
    if (!full.ok()) return Img();
    const int side = maxSide > 0 ? maxSide : 64;
    // windows.h defines min/max as macros; the extra parentheses keep MSVC happy
    const int longEdge = (std::max)(full.w, full.h);
    float scale = (float)side / (float)longEdge;
    if (scale >= 1.f) return full;
    const int w = (std::max)(1, (int)lroundf(full.w * scale));
    const int h = (std::max)(1, (int)lroundf(full.h * scale));
    // "small" is a macro in rpcndr.h, so it cannot name a local on Windows
    Img thumb = resizeArea(full, w, h);       // area average: no aliasing on text
    if (thumb.c == 3) return thumb;
    Img flat(thumb.w, thumb.h, 3);
    for (int i = 0; i < thumb.w * thumb.h; i++) {
        const int a = thumb.c == 4 ? thumb.px[(size_t)i * 4 + 3] : 255;
        for (int k = 0; k < 3; k++) {
            const int v = thumb.c == 4 ? thumb.px[(size_t)i * 4 + k] : thumb.px[(size_t)i];
            flat.px[(size_t)i * 3 + k] = (unsigned char)((v * a + 255 * (255 - a)) / 255);
        }
    }
    return flat;
}

// What stb can decode and encode here. Anything else falls back to PNG on save.
bool qwFormatCanRead(int fmt) {
    switch (fmt) {
        case QW_FMT_JPEG:
        case QW_FMT_PNG:
        case QW_FMT_BMP:
        case QW_FMT_TGA:
        case QW_FMT_GIF:
        case QW_FMT_PSD:
        case QW_FMT_PNM:
        case QW_FMT_HDR:
        case QW_FMT_TIFF:   // our own baseline reader, in qw_tiff.cpp
            return true;
        default:
            return false;
    }
}

bool qwFormatCanWrite(int fmt) {
    switch (fmt) {
        case QW_FMT_JPEG:
        case QW_FMT_PNG:
        case QW_FMT_BMP:
        case QW_FMT_TGA:
        case QW_FMT_TIFF:   // our own baseline writer, in qw_tiff.cpp
            return true;
        default:
            return false;
    }
}

struct FileSink { FILE* f; bool ok; };

void writeToFile(void* ctx, void* data, int size) {
    FileSink* sink = (FileSink*)ctx;
    if (fwrite(data, 1, (size_t)size, sink->f) != (size_t)size) sink->ok = false;
}

namespace {
void writeToMemory(void* ctx, void* data, int size) {
    auto* out = static_cast<std::vector<unsigned char>*>(ctx);
    const unsigned char* p = static_cast<const unsigned char*>(data);
    out->insert(out->end(), p, p + size);
}

unsigned crc32Of(const unsigned char* p, size_t n) {
    static unsigned table[256];
    static bool ready = false;
    if (!ready) {
        for (unsigned i = 0; i < 256; ++i) {
            unsigned c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    unsigned c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void be32(std::vector<unsigned char>& v, unsigned x) {
    v.push_back((unsigned char)(x >> 24));
    v.push_back((unsigned char)(x >> 16));
    v.push_back((unsigned char)(x >> 8));
    v.push_back((unsigned char)x);
}

// stb writes no resolution chunk, so printing a PNG gave whatever the viewer guessed.
// pHYs is 9 bytes of payload: dots per metre, twice, then a "this is metres" flag.
// It goes straight after IHDR, which is always the first chunk.
bool addPngDpi(std::vector<unsigned char>& png, int dpi) {
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (png.size() < 33 || std::memcmp(png.data(), sig, 8) != 0) return false;
    if (std::memcmp(png.data() + 12, "IHDR", 4) != 0) return false;
    const unsigned perMetre = (unsigned)std::lround((double)dpi / 0.0254);

    std::vector<unsigned char> chunk;
    be32(chunk, 9);
    const char tag[4] = {'p', 'H', 'Y', 's'};
    chunk.insert(chunk.end(), tag, tag + 4);
    be32(chunk, perMetre);
    be32(chunk, perMetre);
    chunk.push_back(1);
    be32(chunk, crc32Of(chunk.data() + 4, chunk.size() - 4));

    const size_t at = 8 + 4 + 4 + 13 + 4;   // after sig, IHDR length+type+data+crc
    png.insert(png.begin() + (long)at, chunk.begin(), chunk.end());
    return true;
}
}  // namespace

bool encodePngToMemory(const Img& img, std::vector<unsigned char>& out) {
    if (!img.ok()) return false;
    out.clear();
    Img flat;
    const Img* src = &img;
    if (img.c != 1 && img.c != 3 && img.c != 4) {   // stb wants 1, 3 or 4 channels
        flat = Img(img.w, img.h, 3);
        for (size_t i = 0, n = (size_t)img.w * img.h; i < n; i++)
            for (int k = 0; k < 3; k++) flat.px[i * 3 + k] = img.px[i * img.c + k];
        src = &flat;
    }
    out.reserve((size_t)src->w * src->h / 2 + 1024);
    return stbi_write_png_to_func(writeToMemory, &out, src->w, src->h, src->c,
                                  src->px.data(), src->w * src->c) != 0;
}

bool saveImageFile(const Img& img, const char* path, int quality, int dpi) {
    if (!img.ok() || !path) return false;
    int fmt = qwFormatFromPath(path);
    if (!qwFormatCanWrite(fmt)) fmt = QW_FMT_PNG;   // unknown extension: PNG

    // A single-page TIFF is the same writer with one page: before this it fell through to PNG and
    // a .tif file held PNG bytes, which is a lie a file extension must not tell.
    if (fmt == QW_FMT_TIFF) {
        std::vector<Img> one{img};
        std::string err;
        return qwWriteTiffMulti(path, one, dpi, err);
    }

    // BMP has no grayscale or 6-byte pixel form here: expand gray to RGB once.
    Img gray3;
    const Img* src = &img;
    if (fmt == QW_FMT_BMP && img.c == 1) {
        gray3 = Img(img.w, img.h, 3);
        for (size_t i = 0, n = (size_t)img.w * img.h; i < n; i++)
            for (int k = 0; k < 3; k++) gray3.px[i * 3 + k] = img.px[i];
        src = &gray3;
    }
    // TGA stores 15/16/24/32 bits per pixel; 1 channel is not one of them.
    if (fmt == QW_FMT_TGA && src->c == 1) {
        gray3 = Img(src->w, src->h, 3);
        for (size_t i = 0, n = (size_t)src->w * src->h; i < n; i++)
            for (int k = 0; k < 3; k++) gray3.px[i * 3 + k] = src->px[i];
        src = &gray3;
    }

    // PNG carries its resolution best, and stb has no way to ask: build the bytes, patch in a
    // pHYs chunk, then write.
    if (fmt == QW_FMT_PNG && dpi > 0) {
        std::vector<unsigned char> bytes;
        if (!encodePngToMemory(*src, bytes)) return false;
        addPngDpi(bytes, dpi);
        FILE* f = openUtf8(path, "wb");
        if (!f) return false;
        const bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        fclose(f);
        return ok;
    }

    FILE* f = openUtf8(path, "wb");
    if (!f) return false;
    FileSink sink{f, true};
    int rc = 0;
    const int stride = src->w * src->c;
    switch (fmt) {
        case QW_FMT_JPEG:
            if (quality < 1) quality = 1;
            if (quality > 100) quality = 100;
            rc = stbi_write_jpg_to_func(writeToFile, &sink, src->w, src->h, src->c,
                                        src->px.data(), quality);
            break;
        case QW_FMT_BMP:
            rc = stbi_write_bmp_to_func(writeToFile, &sink, src->w, src->h, src->c,
                                        src->px.data());
            break;
        case QW_FMT_TGA:
            rc = stbi_write_tga_to_func(writeToFile, &sink, src->w, src->h, src->c,
                                        src->px.data());
            break;
        default:
            rc = stbi_write_png_to_func(writeToFile, &sink, src->w, src->h, src->c,
                                        src->px.data(), stride);
            break;
    }
    fclose(f);
    return rc != 0 && sink.ok;
}

bool encodeImageToMemory(const Img& img, const char* ext, int quality,
                         std::vector<unsigned char>& out) {
    out.clear();
    if (!img.ok() || !ext) return false;
    const std::string name = std::string("x.") + ext;
    const int fmt = qwFormatFromPath(name.c_str());
    if (fmt == QW_FMT_PNG || fmt == QW_FMT_UNKNOWN) return encodePngToMemory(img, out);
    if (fmt != QW_FMT_JPEG) return false;

    Img flat;
    const Img* src = &img;
    if (img.c != 1 && img.c != 3) {   // stb wants 1 or 3 for JPEG
        flat = Img(img.w, img.h, 3);
        for (size_t i = 0, n = (size_t)img.w * img.h; i < n; i++)
            for (int k = 0; k < 3; k++) flat.px[i * 3 + k] = img.px[i * img.c + k];
        src = &flat;
    }
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    out.reserve((size_t)src->w * src->h / 4 + 1024);
    return stbi_write_jpg_to_func(writeToMemory, &out, src->w, src->h, src->c, src->px.data(),
                                  quality) != 0;
}
