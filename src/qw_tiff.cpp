// QuadWarp -- the multi-page TIFF writer. Little-endian, baseline, uncompressed, one strip per page.
#include "qw_tiff.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>   // MultiByteToWideChar, for a path with Chinese characters in it
#endif

namespace fs = std::filesystem;

namespace {

const uint16_t kShort = 3;
const uint16_t kLong = 4;
const uint16_t kRational = 5;

// One IFD entry before it is laid out: inline when it fits in four bytes, otherwise collected.
struct Entry {
    uint16_t tag = 0;
    uint16_t type = 0;
    uint32_t count = 1;
    uint32_t inlineValue = 0;
    std::vector<unsigned char> extra;   // used when typeSize * count > 4
    size_t patchAt = 0;                 // where the value field landed, for a late fix-up
    bool patched = false;
};

void put8(std::vector<unsigned char>& b, unsigned v) { b.push_back((unsigned char)(v & 0xFF)); }
void put16(std::vector<unsigned char>& b, unsigned v) {
    b.push_back((unsigned char)(v & 0xFF));
    b.push_back((unsigned char)((v >> 8) & 0xFF));
}
void put32(std::vector<unsigned char>& b, unsigned v) {
    b.push_back((unsigned char)(v & 0xFF));
    b.push_back((unsigned char)((v >> 8) & 0xFF));
    b.push_back((unsigned char)((v >> 16) & 0xFF));
    b.push_back((unsigned char)((v >> 24) & 0xFF));
}
void poke32(std::vector<unsigned char>& b, size_t at, unsigned v) {
    b[at + 0] = (unsigned char)(v & 0xFF);
    b[at + 1] = (unsigned char)((v >> 8) & 0xFF);
    b[at + 2] = (unsigned char)((v >> 16) & 0xFF);
    b[at + 3] = (unsigned char)((v >> 24) & 0xFF);
}

Entry shortEntry(uint16_t tag, uint32_t value) {
    Entry e;
    e.tag = tag;
    e.type = kShort;
    e.count = 1;
    e.inlineValue = value & 0xFFFF;
    return e;
}

Entry longEntry(uint16_t tag, uint32_t value) {
    Entry e;
    e.tag = tag;
    e.type = kLong;
    e.count = 1;
    e.inlineValue = value;
    return e;
}

Entry rationalEntry(uint16_t tag, uint32_t num, uint32_t den) {
    Entry e;
    e.tag = tag;
    e.type = kRational;
    e.count = 1;
    e.extra = {0, 0, 0, 0, 0, 0, 0, 0};
    const uint32_t vals[2] = {num, den};
    for (int i = 0; i < 8; i++) e.extra[(size_t)i] = (unsigned char)((vals[i / 4] >> ((i % 4) * 8)) & 0xFF);
    return e;
}

Entry shortArrayEntry(uint16_t tag, const std::vector<uint32_t>& values) {
    Entry e;
    e.tag = tag;
    e.type = kShort;
    e.count = (uint32_t)values.size();
    for (uint32_t v : values) {
        e.extra.push_back((unsigned char)(v & 0xFF));
        e.extra.push_back((unsigned char)((v >> 8) & 0xFF));
    }
    return e;
}

// One page: IFD (with its out-of-line values) followed by the pixels.
void writePage(std::vector<unsigned char>& buf, const Img& img, int dpi, size_t* ifdAt,
               size_t* nextPtrAt) {
    const int w = img.w, h = img.h;
    const bool gray = img.c == 1;
    const int samples = gray ? 1 : 3;

    std::vector<Entry> entries;
    entries.push_back(longEntry(256, (uint32_t)w));                     // ImageWidth
    entries.push_back(longEntry(257, (uint32_t)h));                     // ImageLength
    if (gray) entries.push_back(shortEntry(258, 8));                    // BitsPerSample
    else entries.push_back(shortArrayEntry(258, {8, 8, 8}));
    entries.push_back(shortEntry(259, 1));                              // Compression: none
    entries.push_back(shortEntry(262, gray ? 1 : 2));                   // Photometric
    entries.push_back(longEntry(273, 0));                               // StripOffsets, patched
    entries.push_back(shortEntry(277, (uint32_t)samples));              // SamplesPerPixel
    entries.push_back(longEntry(278, (uint32_t)h));                     // RowsPerStrip
    entries.push_back(longEntry(279, (uint32_t)((long long)w * h * samples)));   // StripByteCounts
    const uint32_t res = (uint32_t)(dpi > 0 ? dpi : 72);
    entries.push_back(rationalEntry(282, res, 1));                      // XResolution
    entries.push_back(rationalEntry(283, res, 1));                      // YResolution
    entries.push_back(shortEntry(296, 2));                              // ResolutionUnit: inch

    const size_t start = buf.size();
    *ifdAt = start;
    const size_t ifdSize = 2 + entries.size() * 12 + 4;
    size_t extraAt = start + ifdSize;

    put16(buf, (unsigned)entries.size());
    for (Entry& e : entries) {
        put16(buf, e.tag);
        put16(buf, e.type);
        put32(buf, e.count);
        e.patchAt = buf.size();
        if (e.extra.empty()) put32(buf, e.inlineValue);
        else {
            put32(buf, (unsigned)extraAt);                 // pointer, patched below when it is known
            extraAt += e.extra.size();
        }
    }
    *nextPtrAt = buf.size();
    put32(buf, 0);                                            // next IFD, patched after the loop

    // The out-of-line values, in the order the entries asked for them.
    size_t running = start + ifdSize;
    for (Entry& e : entries) {
        if (e.extra.empty()) continue;
        if (sizeof(unsigned) >= 4) poke32(buf, e.patchAt, (unsigned)running);
        buf.insert(buf.end(), e.extra.begin(), e.extra.end());
        running += e.extra.size();
    }

    const size_t dataAt = buf.size();
    // StripOffsets is the sixth entry; its value field sits at start + 2 + 5 * 12 + 8.
    poke32(buf, start + 2 + 5 * 12 + 8, (unsigned)dataAt);

    const size_t n = (size_t)w * h;
    buf.reserve(buf.size() + n * (size_t)samples);
    if (img.c == 1) {
        buf.insert(buf.end(), img.px.begin(), img.px.begin() + (std::ptrdiff_t)n);
    } else if (img.c == 3) {
        buf.insert(buf.end(), img.px.begin(), img.px.begin() + (std::ptrdiff_t)(n * 3));
    } else {
        // RGBA: drop the alpha rather than blending, a page is ink on paper
        for (size_t i = 0; i < n; i++) {
            buf.push_back(img.px[i * (size_t)img.c + 0]);
            buf.push_back(img.px[i * (size_t)img.c + 1]);
            buf.push_back(img.px[i * (size_t)img.c + 2]);
        }
    }
}

}  // namespace

bool qwWriteTiffMulti(const char* pathUtf8, const std::vector<Img>& pages, int dpi, std::string& err) {
    err.clear();
    if (!pathUtf8 || !*pathUtf8) {
        err = "no path";
        return false;
    }
    std::vector<const Img*> good;
    for (const Img& p : pages) {
        if (!p.ok()) continue;
        if (p.c != 1 && p.c != 3 && p.c != 4) continue;      // 2-channel images are not a document
        good.push_back(&p);
    }
    if (good.empty()) {
        err = "nothing to write";
        return false;
    }

    std::vector<unsigned char> buf;
    buf.reserve((size_t)good.size() * 4096);
    put8(buf, 'I');
    put8(buf, 'I');
    put16(buf, 42);
    put32(buf, 0);                                            // first IFD, patched at the end

    std::vector<size_t> ifds, nexts;
    for (const Img* p : good) {
        size_t ifdAt = 0, nextAt = 0;
        writePage(buf, *p, dpi, &ifdAt, &nextAt);
        ifds.push_back(ifdAt);
        nexts.push_back(nextAt);
    }
    for (size_t i = 0; i < ifds.size(); i++) {
        const unsigned next = (i + 1 < ifds.size()) ? (unsigned)ifds[i + 1] : 0u;
        poke32(buf, nexts[i], next);
    }
    poke32(buf, 4, (unsigned)ifds[0]);

    // std::ofstream takes a wide path on Windows; open the way the rest of the project does.
    const std::string path = pathUtf8;
    FILE* f = nullptr;
#ifdef _WIN32
    bool ascii = true;
    for (unsigned char c : path)
        if (c >= 0x80) { ascii = false; break; }
    if (!ascii) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
        std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], n);
        f = _wfopen(w.c_str(), L"wb");
    } else {
        f = fopen(path.c_str(), "wb");
    }
#else
    f = fopen(path.c_str(), "wb");
#endif
    if (!f) {
        err = "cannot open";
        return false;
    }
    const size_t written = fwrite(buf.data(), 1, buf.size(), f);
    const bool ok = (written == buf.size()) && (fclose(f) == 0);
    if (!ok) {
        err = "short write";
        std::error_code ec;
        fs::remove(fs::u8path(path), ec);
        return false;
    }
    return true;
}

// ---- reading it back ----
//
// The portable back end has no TIFF decoder: stb reads JPEG, PNG, BMP, TGA, GIF, PSD, PNM and HDR
// and stops there. That left a hole -- a .tif written by our own writer could not be opened again
// on Windows or Linux, so "save as TIFF" was a one-way door. This is the reader that closes the
// loop. It is baseline TIFF only (8 bits a sample, strips, no tiles) but it takes both of the
// compressions a scan shop actually sends: none, and PackBits. LZW and Deflate are refused rather
// than half-decoded.

namespace {

struct TiffBytes {
    std::vector<unsigned char> p;
    bool big = false;
    bool has(size_t at, size_t len) const { return at <= p.size() && len <= p.size() - at; }
    unsigned u16(size_t at) const {
        if (!has(at, 2)) return 0;
        return big ? (((unsigned)p[at] << 8) | p[at + 1]) : (p[at] | ((unsigned)p[at + 1] << 8));
    }
    unsigned u32(size_t at) const {
        if (!has(at, 4)) return 0;
        return big ? (((unsigned)p[at] << 24) | ((unsigned)p[at + 1] << 16) | ((unsigned)p[at + 2] << 8) |
                     p[at + 3])
                   : (p[at] | ((unsigned)p[at + 1] << 8) | ((unsigned)p[at + 2] << 16) |
                      ((unsigned)p[at + 3] << 24));
    }
};

unsigned typeSize(unsigned type) {
    switch (type) {
        case 1:
        case 2:
        case 6:
        case 7:
            return 1;   // byte, ascii, sbyte, undefined
        case 3:
        case 8:
            return 2;   // short, sshort
        case 4:
        case 9:
        case 11:
            return 4;   // long, slong, float
        case 5:
        case 10:
        case 12:
            return 8;   // rational, srational, double
        default:
            return 0;
    }
}

// One numeric entry of an IFD. Values live either inline in the entry or behind an offset.
struct Field {
    unsigned type = 0;
    unsigned count = 0;
    size_t at = 0;
    bool ok = false;
};

Field fieldAt(const TiffBytes& b, size_t ifd, unsigned tag, unsigned idx = 0) {
    Field f;
    const unsigned n = b.u16(ifd);
    for (unsigned i = 0; i < n; i++) {
        const size_t e = ifd + 2 + (size_t)i * 12;
        if (!b.has(e, 12)) break;
        if (b.u16(e) != tag) continue;
        f.type = b.u16(e + 2);
        f.count = b.u32(e + 4);
        const unsigned ts = typeSize(f.type);
        if (ts == 0 || f.count == 0 || idx >= f.count) return f;   // there, but not a number we want
        const size_t total = (size_t)ts * f.count;
        f.at = (total <= 4) ? (e + 8 + (size_t)ts * idx) : (b.u32(e + 8) + (size_t)ts * idx);
        f.ok = b.has(f.at, ts);
        return f;
    }
    return f;
}

long long num(const TiffBytes& b, const Field& f) {
    if (!f.ok) return -1;
    switch (f.type) {
        case 1:
            return (long long)b.p[f.at];
        case 6:
            return (long long)(signed char)b.p[f.at];
        case 3:
            return (long long)b.u16(f.at);
        case 8:
            return (long long)(short)b.u16(f.at);
        case 4:
            return (long long)b.u32(f.at);
        case 9:
            return (long long)(int)b.u32(f.at);
        default:
            return -1;
    }
}

// PackBits: 0..127 is a literal run of n+1 bytes, -1..-127 a repeat of 1-n, -128 does nothing.
bool unpackPackBits(const unsigned char* src, size_t n, unsigned char* dst, size_t need) {
    size_t i = 0, o = 0;
    while (i < n && o < need) {
        const int c = (int)(signed char)src[i++];
        if (c >= 0) {
            const size_t run = (size_t)c + 1;
            if (i + run > n) return false;
            for (size_t k = 0; k < run && o < need; k++) dst[o++] = src[i + k];
            i += run;
        } else if (c != -128) {
            const size_t run = (size_t)(1 - c);
            if (i >= n) return false;
            for (size_t k = 0; k < run && o < need; k++) dst[o++] = src[i];
            i++;
        }
    }
    return o == need;
}

FILE* openForRead(const char* pathUtf8) {
    const std::string path = pathUtf8;
#ifdef _WIN32
    bool ascii = true;
    for (unsigned char c : path)
        if (c >= 0x80) {
            ascii = false;
            break;
        }
    if (!ascii) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
        std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], n);
        return _wfopen(w.c_str(), L"rb");
    }
    return fopen(path.c_str(), "rb");
#else
    return fopen(path.c_str(), "rb");
#endif
}

bool readPage(const TiffBytes& b, size_t ifd, Img& out) {
    const long long w = num(b, fieldAt(b, ifd, 256));
    const long long h = num(b, fieldAt(b, ifd, 257));
    if (w <= 0 || h <= 0 || w > 100000 || h > 100000) return false;
    const long long spp = fieldAt(b, ifd, 277).ok ? num(b, fieldAt(b, ifd, 277)) : 1;
    const long long compression = fieldAt(b, ifd, 259).ok ? num(b, fieldAt(b, ifd, 259)) : 1;
    const long long photometric =
        fieldAt(b, ifd, 262).ok ? num(b, fieldAt(b, ifd, 262)) : (spp >= 3 ? 2 : 1);
    const long long planar = fieldAt(b, ifd, 284).ok ? num(b, fieldAt(b, ifd, 284)) : 1;
    const long long bits = num(b, fieldAt(b, ifd, 258));
    if (spp != 1 && spp != 3 && spp != 4) return false;   // gray, RGB, RGBA -- not 2-channel
    if (planar != 1) return false;                        // chunky only
    if (bits != 8) return false;                          // 1-bit bilevel and 16-bit are other jobs
    if (compression != 1 && compression != 32773) return false;

    const Field offsets = fieldAt(b, ifd, 273);
    const Field counts = fieldAt(b, ifd, 279);
    if (!offsets.ok || !counts.ok || offsets.count == 0 || offsets.count != counts.count) return false;

    long long rowsPerStrip = fieldAt(b, ifd, 278).ok ? num(b, fieldAt(b, ifd, 278)) : h;
    if (rowsPerStrip <= 0 || rowsPerStrip > h) rowsPerStrip = h;

    Img im((int)w, (int)h, (int)spp);
    if (!im.ok()) return false;
    const size_t rowBytes = (size_t)w * (size_t)spp;
    std::vector<unsigned char> strip;
    for (unsigned s = 0; s < offsets.count; s++) {
        const long long off = num(b, fieldAt(b, ifd, 273, s));
        const long long len = num(b, fieldAt(b, ifd, 279, s));
        if (off < 0 || len <= 0 || !b.has((size_t)off, (size_t)len)) return false;
        const size_t firstRow = (size_t)s * (size_t)rowsPerStrip;
        if (firstRow >= (size_t)h) break;
        const size_t rows = (std::min)((size_t)rowsPerStrip, (size_t)h - firstRow);
        strip.resize(rows * rowBytes);
        if (compression == 1) {
            if ((size_t)len < strip.size()) return false;
            memcpy(strip.data(), b.p.data() + off, strip.size());
        } else if (!unpackPackBits(b.p.data() + off, (size_t)len, strip.data(), strip.size())) {
            return false;
        }
        memcpy(im.px.data() + firstRow * rowBytes, strip.data(), strip.size());
    }

    if (photometric == 0) {   // WhiteIsZero: flip, because everywhere else in the app 0 is black
        for (unsigned char& v : im.px) v = (unsigned char)(255 - v);
    } else if (photometric != 1 && photometric != 2) {
        return false;   // palette, CMYK, separated ink -- refused rather than guessed at
    }
    out = im;
    return true;
}

}  // namespace

bool qwReadTiffPage(const char* pathUtf8, int pageIndex, Img& out, int* pageCount) {
    out = Img();
    if (pageCount) *pageCount = 0;
    if (!pathUtf8 || !*pathUtf8 || pageIndex < 0) return false;
    FILE* f = openForRead(pathUtf8);
    if (!f) return false;
    TiffBytes b;
    unsigned char chunk[65536];
    for (;;) {
        const size_t n = fread(chunk, 1, sizeof chunk, f);
        if (n) b.p.insert(b.p.end(), chunk, chunk + n);
        if (n < sizeof chunk) break;
    }
    fclose(f);

    if (b.p.size() < 8) return false;
    if (b.p[0] == 'I' && b.p[1] == 'I') {
        b.big = false;
    } else if (b.p[0] == 'M' && b.p[1] == 'M') {
        b.big = true;
    } else {
        return false;
    }
    if (b.u16(2) != 42) return false;   // BigTIFF (43) is not a document format we meet

    size_t ifd = b.u32(4);
    int pages = 0;
    Img page;
    bool got = false;
    while (ifd && pages < 4096) {
        if (!b.has(ifd, 2)) break;
        if (pages == pageIndex) got = readPage(b, ifd, page);
        pages++;
        const unsigned n = b.u16(ifd);
        if (!b.has(ifd + 2 + (size_t)n * 12, 4)) break;
        ifd = b.u32(ifd + 2 + (size_t)n * 12);
    }
    if (pageCount) *pageCount = pages;
    if (!got) return false;
    out = page;
    return true;
}
