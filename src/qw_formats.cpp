// Format table shared by every front end: extension <-> format, display names, and the
// "save in the format I opened" rule. The per-platform back ends answer what they can
// actually read and write (ImageIO on macOS, stb on Windows/Linux).
#include "qw_io.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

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

bool qwLooksLikeOutput(const char* path) {
    std::string name(path ? path : "");
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    const size_t dot = name.rfind('.');
    const std::string stem = (dot == std::string::npos) ? name : name.substr(0, dot);
    static const char* kSuffix[] = {"_rectified", "_校正"};
    for (const char* suf : kSuffix) {
        const std::string len(suf);
        size_t at = stem.rfind(suf);
        if (at == std::string::npos) continue;
        if (at + len.size() != stem.size() &&
            stem.find_first_not_of("0123456789", at + len.size()) != std::string::npos)
            continue;
        if (at == 0) continue;                       // "_rectified.png" alone is not ours
        return true;
    }
    return false;
}

bool qwNaturalLess(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[j];
        const bool da = ca >= '0' && ca <= '9', db = cb >= '0' && cb <= '9';
        if (da && db) {
            // The whole run, without its leading zeros: 007 and 7 are the same number.
            size_t ea = i, eb = j;
            while (ea < a.size() && a[ea] >= '0' && a[ea] <= '9') ea++;
            while (eb < b.size() && b[eb] >= '0' && b[eb] <= '9') eb++;
            size_t sa = i, sb = j;
            while (sa + 1 < ea && a[sa] == '0') sa++;
            while (sb + 1 < eb && b[sb] == '0') sb++;
            const size_t la = ea - sa, lb = eb - sb;
            if (la != lb) return la < lb;                    // more digits: a bigger number
            const int cmp = a.compare(sa, la, b, sb, lb);
            if (cmp != 0) return cmp < 0;
            i = ea;
            j = eb;
            continue;
        }
        const unsigned char la = (unsigned char)std::tolower(ca);
        const unsigned char lb = (unsigned char)std::tolower(cb);
        if (la != lb) return la < lb;
        i++;
        j++;
    }
    if ((a.size() - i) != (b.size() - j)) return (a.size() - i) < (b.size() - j);
    return false;                    // the same name as far as a person is concerned
}

bool qwCollectImages(const std::vector<std::string>& inputs, std::vector<std::string>& out) {
    namespace fs = std::filesystem;
    std::vector<std::string> result;
    for (const std::string& in : inputs) {
        std::error_code ec;
        fs::path p = fs::u8path(in);
        if (fs::is_directory(p, ec)) {
            std::vector<std::string> found;
            for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end;
                 !ec && it != end; it.increment(ec)) {
                std::error_code ec2;
                if (it->is_directory(ec2)) continue;
                const std::string name = it->path().u8string();
                if (qwFormatFromPath(name.c_str()) == QW_FMT_UNKNOWN) continue;
                if (qwLooksLikeOutput(name.c_str())) continue;   // our own results
                found.push_back(name);
            }
            std::sort(found.begin(), found.end(), qwNaturalLess);
            result.insert(result.end(), found.begin(), found.end());
        } else if (qwFormatFromPath(in.c_str()) != QW_FMT_UNKNOWN) {
            result.push_back(in);
        }
    }
    out.clear();
    for (const std::string& f : result)
        if (std::find(out.begin(), out.end(), f) == out.end()) out.push_back(f);
    return !out.empty();
}
