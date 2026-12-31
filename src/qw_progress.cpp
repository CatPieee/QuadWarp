// QuadWarp -- batch progress: which source images are already done.
#include "qw_progress.h"

#include "qw_io.h"
#include "qw_prefs.h"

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
    std::map<std::string, std::string> kv;   // source path -> result path ("" = copied)
};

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
        s.kv[src] = line.substr(tab + 1);
    }
}

void save() {
    Store& s = store();
    std::error_code ec;
    fs::create_directories(fromUtf8(qwConfigDir()), ec);
    std::ofstream out(fromUtf8(filePath()), std::ios::binary | std::ios::trunc);
    if (!out) return;
    for (const auto& kv : s.kv) out << kv.first << '\t' << kv.second << '\n';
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
