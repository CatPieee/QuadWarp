// QuadWarp -- batch progress: which source images are already done.
#include "qw_progress.h"

#include "qw_io.h"
#include "qw_prefs.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {

fs::path fromUtf8(const std::string& s) { return fs::u8path(s); }
std::string toUtf8(const fs::path& p) { return p.u8string(); }

struct Store {
    bool loaded = false;
    std::map<std::string, std::string> kv;     // source path -> result path ("" = copied)
    std::map<std::string, std::string> crop;   // source path -> "crop\t..." tail, raw
};

// The value a forgotten row carries: not a path, so it can never be mistaken for one.
const char* const kNotDone = "-";

Store& store() {
    static Store s;
    return s;
}

std::string filePath() { return qwConfigDir() + "/progress.txt"; }

void load() {
    Store& s = store();
    if (s.loaded) return;
    s.loaded = true;
    std::ifstream in(fromUtf8(filePath()));
    if (!in) return;                          // first run
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::string src = line.substr(0, tab);
        if (src.empty()) continue;
        std::string rest = line.substr(tab + 1);
        // Everything from the third field on is the crop record; an older file has none, and a
        // newer one may carry fields this build does not know -- both are kept verbatim.
        const size_t tab2 = rest.find('\t');
        if (tab2 != std::string::npos) {
            s.crop[src] = rest.substr(tab2 + 1);
            rest.resize(tab2);
        }
        s.kv[src] = rest;
    }
}

void save() {
    Store& s = store();
    std::error_code ec;
    fs::create_directories(fromUtf8(qwConfigDir()), ec);
    std::ofstream out(fromUtf8(filePath()), std::ios::binary | std::ios::trunc);
    if (!out) return;
    for (const auto& kv : s.kv) {
        out << kv.first << '\t' << kv.second;
        auto c = s.crop.find(kv.first);
        if (c != s.crop.end()) out << '\t' << c->second;
        out << '\n';
    }
}

bool exists(const std::string& p) {
    if (p.empty()) return false;
    std::error_code ec;
    return fs::is_regular_file(fromUtf8(p), ec);
}

// A file the exporter would have written next to the source: "<stem>_rectified.png",
// "<stem>_rectified2.jpg", or the Chinese suffix. Covers images that this build never
// recorded itself -- a folder done with an older version, or a machine that was reset.
std::string findOutputBeside(const std::string& srcPath) {
    const fs::path src = fromUtf8(srcPath);
    fs::path dir = src.parent_path();
    if (dir.empty()) return std::string();
    const std::string stem = toUtf8(src.stem());
    if (stem.empty()) return std::string();
    static const char* kSuffix[] = {"_rectified", "_校正"};
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (!it->is_regular_file(ec2)) continue;
        const std::string name = toUtf8(it->path().filename());
        if (name.compare(0, stem.size(), stem) != 0) continue;
        for (const char* suf : kSuffix) {
            const std::string head = stem + suf;
            if (name.size() <= head.size()) continue;
            if (name.compare(0, head.size(), head) != 0) continue;
            const std::string rest = name.substr(head.size());
            const size_t dot = rest.rfind('.');
            if (dot == std::string::npos) continue;
            const std::string digits = rest.substr(0, dot);
            if (!digits.empty() && digits.find_first_not_of("0123456789") != std::string::npos)
                continue;
            const int fmt = qwFormatFromPath(name.c_str());
            if (fmt == QW_FMT_UNKNOWN || !qwFormatCanRead(fmt)) continue;
            return toUtf8(it->path());
        }
    }
    return std::string();
}

}  // namespace

bool qwProgressDone(const std::string& srcPath, std::string* outPath) {
    if (outPath) outPath->clear();
    if (srcPath.empty()) return false;
    load();
    Store& s = store();
    auto it = s.kv.find(srcPath);
    if (it != s.kv.end() && it->second == kNotDone) return false;   // sent back to the queue
    if (it != s.kv.end()) {
        if (it->second.empty()) return true;          // result was only copied
        if (exists(it->second)) {
            if (outPath) *outPath = it->second;
            return true;
        }
        s.kv.erase(it);                               // the result is gone: do it again
        save();
    }
    const std::string found = findOutputBeside(srcPath);
    if (!found.empty()) {
        s.kv[srcPath] = found;
        save();
        if (outPath) *outPath = found;
        return true;
    }
    return false;
}

void qwProgressMark(const std::string& srcPath, const std::string& outPath) {
    if (srcPath.empty()) return;
    load();
    Store& s = store();
    auto it = s.kv.find(srcPath);
    if (it != s.kv.end() && it->second == outPath) return;
    s.kv[srcPath] = outPath;
    save();
}

std::string qwProgressFilePath() { return filePath(); }

long long qwFileStamp(const std::string& pathUtf8) {
    if (pathUtf8.empty()) return 0;
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(fromUtf8(pathUtf8), ec);
    if (ec) return 0;
    return (long long)std::chrono::duration_cast<std::chrono::seconds>(
               t.time_since_epoch())
        .count();
}

namespace {

// "crop\t<w>x<h>@<mtime>\t<x0,y0,...>\t<mx0,my0,...>"
std::string cropToField(const QwCropRecord& rec) {
    char head[64];
    snprintf(head, sizeof head, "crop\t%dx%d@%lld", rec.imgW, rec.imgH, rec.mtime);
    std::string out = head;
    out += '\t';
    for (int i = 0; i < 8; i++) {
        char n[32];
        snprintf(n, sizeof n, i ? ",%.3f" : "%.3f", rec.pts[i]);
        out += n;
    }
    out += '\t';
    for (int i = 0; i < 8; i++) {
        char n[32];
        snprintf(n, sizeof n, i ? ",%.3f" : "%.3f", rec.mids[i]);
        out += n;
    }
    return out;
}

bool parseFloats(const std::string& s, float* out, int n) {
    const char* p = s.c_str();
    for (int i = 0; i < n; i++) {
        char* end = nullptr;
        const float v = std::strtof(p, &end);
        if (end == p) return false;
        out[i] = v;
        p = end;
        if (i + 1 < n) {
            if (*p != ',') return false;
            p++;
        }
    }
    return true;
}

bool fieldToCrop(const std::string& field, QwCropRecord* rec) {
    // crop 	 WxH@mtime 	 pts 	 mids
    const size_t t1 = field.find('\t');
    if (t1 == std::string::npos || field.compare(0, t1, "crop") != 0) return false;
    const size_t t2 = field.find('\t', t1 + 1);
    if (t2 == std::string::npos) return false;
    const size_t t3 = field.find('\t', t2 + 1);
    if (t3 == std::string::npos) return false;
    const std::string size = field.substr(t1 + 1, t2 - t1 - 1);
    const size_t x = size.find('x');
    const size_t at = size.find('@');
    if (x == std::string::npos || at == std::string::npos) return false;
    rec->imgW = std::atoi(size.substr(0, x).c_str());
    rec->imgH = std::atoi(size.substr(x + 1, at - x - 1).c_str());
    rec->mtime = std::atoll(size.substr(at + 1).c_str());
    if (!parseFloats(field.substr(t2 + 1, t3 - t2 - 1), rec->pts, 8)) return false;
    if (!parseFloats(field.substr(t3 + 1), rec->mids, 8)) return false;
    return rec->imgW > 0 && rec->imgH > 0;
}

}  // namespace

void qwProgressForget(const std::string& srcPath) {
    if (srcPath.empty()) return;
    load();
    Store& s = store();
    // A tombstone rather than a deletion: erasing the line would let "a result file sits next to
    // the source" mark the row done again on the next open, which is exactly what a redo asks not
    // to happen. The crop record is a separate field, and it is left alone.
    if (s.kv.find(srcPath) != s.kv.end() && s.kv[srcPath] == kNotDone) return;
    s.kv[srcPath] = kNotDone;
    save();
}

bool qwProgressCrop(const std::string& srcPath, QwCropRecord* out) {
    if (!out || srcPath.empty()) return false;
    load();
    Store& s = store();
    auto it = s.crop.find(srcPath);
    if (it == s.crop.end()) return false;
    QwCropRecord rec;
    if (!fieldToCrop(it->second, &rec)) return false;
    *out = rec;
    return true;
}

void qwProgressCropSave(const std::string& srcPath, const QwCropRecord& rec) {
    if (srcPath.empty()) return;
    load();
    Store& s = store();
    s.crop[srcPath] = cropToField(rec);
    save();
}
