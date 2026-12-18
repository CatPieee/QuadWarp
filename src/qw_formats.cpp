// Format table shared by every front end: extension <-> format, display names, and the
// "save in the format I opened" rule. The per-platform back ends answer what they can
// actually read and write (ImageIO on macOS, stb on Windows/Linux).
#include "qw_io.h"

#include <cctype>
#include <cstring>
#include <string>

namespace {

struct Entry {
    int fmt;
    const char* ext;    // canonical extension
    const char* name;   // display name
};

// Order matters only for display; lookups go through the tables below.
const Entry kEntries[] = {
    {QW_FMT_PNG, "png", "PNG"},
    {QW_FMT_JPEG, "jpg", "JPEG"},
    {QW_FMT_TIFF, "tif", "TIFF"},
    {QW_FMT_BMP, "bmp", "BMP"},
    {QW_FMT_TGA, "tga", "TGA"},
    {QW_FMT_GIF, "gif", "GIF"},
    {QW_FMT_WEBP, "webp", "WebP"},
    {QW_FMT_HEIC, "heic", "HEIC"},
    {QW_FMT_PSD, "psd", "PSD"},
    {QW_FMT_PNM, "pnm", "PNM"},
    {QW_FMT_HDR, "hdr", "HDR"},
};

const Entry* entryOf(int fmt) {
    for (const Entry& e : kEntries)
        if (e.fmt == fmt) return &e;
    return nullptr;
}

const char* extOfPath(const char* path) {
    static thread_local std::string buf;
    buf.clear();
    if (!path) return nullptr;
    const char* dot = strrchr(path, '.');
    if (!dot || !dot[1]) return nullptr;
    for (const char* p = dot + 1; *p; ++p) buf.push_back((char)tolower((unsigned char)*p));
    return buf.c_str();
}

}  // namespace

int qwFormatFromPath(const char* path) {
    const char* ext = extOfPath(path);
    if (!ext || !*ext) return QW_FMT_UNKNOWN;
    if (!strcmp(ext, "jpeg") || !strcmp(ext, "jpe") || !strcmp(ext, "jfif")) return QW_FMT_JPEG;
    if (!strcmp(ext, "tiff")) return QW_FMT_TIFF;
    if (!strcmp(ext, "heif")) return QW_FMT_HEIC;
    if (!strcmp(ext, "ppm") || !strcmp(ext, "pgm") || !strcmp(ext, "pbm")) return QW_FMT_PNM;
    if (!strcmp(ext, "pic")) return QW_FMT_HDR;      // stb treats .pic as Radiance HDR
    for (const Entry& e : kEntries)
        if (!strcmp(ext, e.ext)) return e.fmt;
    return QW_FMT_UNKNOWN;
}

const char* qwFormatExt(int fmt) {
    const Entry* e = entryOf(fmt);
    return e ? e->ext : "";
}

const char* qwFormatName(int fmt) {
    const Entry* e = entryOf(fmt);
    return e ? e->name : "";
}

int qwSaveFormatFor(const char* sourcePath) {
    const int fmt = qwFormatFromPath(sourcePath);
    if (fmt != QW_FMT_UNKNOWN && qwFormatCanWrite(fmt)) return fmt;
    return QW_FMT_PNG;
}
