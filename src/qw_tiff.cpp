// QuadWarp -- the multi-page TIFF writer. Little-endian, baseline, uncompressed, one strip per page.
#include "qw_tiff.h"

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
