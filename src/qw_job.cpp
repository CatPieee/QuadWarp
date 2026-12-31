// QuadWarp -- the job file: `page<TAB>path` lines, order preserved, plus where a removed page was.
#include "qw_job.h"
#include "qw_prefs.h"
#include "qw_progress.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

fs::path pathFromUtf8(const std::string& s) {
#if defined(_WIN32)
    if (s.empty()) return fs::path();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return fs::path(w);
#else
    return fs::u8path(s);
#endif
}

std::string pathToUtf8(const fs::path& p) { return p.u8string(); }

}  // namespace

std::string qwJobPath() {
    // next to progress.txt, so a folder of settings is all a job needs
    const fs::path ledger = pathFromUtf8(qwProgressFilePath());
    if (ledger.empty()) return "job.txt";
    return pathToUtf8(ledger.parent_path() / "job.txt");
}

bool qwJobSave(const QwJob& job) {
    if (job.pages.empty() && job.removed.empty()) { qwJobClear(); return true; }
    std::error_code ec;
    const fs::path target = pathFromUtf8(qwJobPath());
    if (!target.parent_path().empty()) fs::create_directories(target.parent_path(), ec);
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "qwjob\t1\n";
    out << "dir\t" << job.dir << '\n';
    out << "sheet\t" << job.sheet << '\n';
    out << "quality\t" << job.quality << '\n';
    out << "dpi\t" << job.dpi << '\n';
    for (const auto& p : job.pages) out << "page\t" << p << '\n';
    for (const auto& r : job.removed) out << "gone\t" << r.first << '\t' << r.second << '\n';
    return (bool)out;
}

void qwJobClear() {
    std::error_code ec;
    fs::remove(pathFromUtf8(qwJobPath()), ec);
}

bool qwJobLoad(QwJob* out) {
    if (!out) return false;
    QwJob job;
    std::ifstream in(pathFromUtf8(qwJobPath()), std::ios::binary);
    if (!in) return false;
    std::string line;
    bool versionSeen = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::string key = line.substr(0, tab);
        const std::string rest = line.substr(tab + 1);
        if (key == "qwjob") {
            versionSeen = rest == "1";
        } else if (key == "dir") {
            job.dir = rest;
        } else if (key == "sheet") {
            job.sheet = std::atoi(rest.c_str());
        } else if (key == "quality") {
            job.quality = std::atoi(rest.c_str());
        } else if (key == "dpi") {
            const int d = std::atoi(rest.c_str());
            if (d == 150 || d == 200 || d == 300 || d == 400 || d == 600) job.dpi = d;
        } else if (key == "page") {
            if (!rest.empty()) job.pages.push_back(rest);
        } else if (key == "gone") {
            const size_t t2 = rest.find('\t');
            if (t2 == std::string::npos) continue;
            const std::string pos = rest.substr(0, t2);
            const std::string path = rest.substr(t2 + 1);
            if (!path.empty()) job.removed.emplace_back(std::atoi(pos.c_str()), path);
        }
    }
    if (!versionSeen) return false;
    job.valid = !job.pages.empty();
    *out = job;
    return job.valid;
}

// ---- the folder's habits: `dir<TAB>sheet<TAB>quality<TAB>dpi`, one line per folder ----
//
// Kept apart from job.txt on purpose. A job is a pile of pages with an order; a habit is a folder
// saying what it always wants. The job file is one file for one folder at a time, the habits file
// is one line each for as many folders as have ever been opened.

std::string qwHabitPath() { return qwConfigDir() + "/habits.txt"; }

namespace {

const size_t kHabitMax = 240;   // a folder that has not been opened in years falls off the front

struct HabitRow {
    std::string dir;
    int sheet = -1;
    int quality = -1;
    int dpi = 0;
};

std::vector<HabitRow> loadHabits() {
    std::vector<HabitRow> rows;
    std::ifstream in(pathFromUtf8(qwHabitPath()), std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f;
        size_t at = 0;
        for (;;) {
            const size_t tab = line.find('\t', at);
            f.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
            if (tab == std::string::npos) break;
            at = tab + 1;
        }
        if (f.size() < 4 || f[0].empty()) continue;
        HabitRow r;
        r.dir = f[0];
        r.sheet = std::atoi(f[1].c_str());
        r.quality = std::atoi(f[2].c_str());
        r.dpi = std::atoi(f[3].c_str());
        rows.push_back(r);
    }
    return rows;
}

bool saveHabits(const std::vector<HabitRow>& rows) {
    std::error_code ec;
    const fs::path target = pathFromUtf8(qwHabitPath());
    if (!target.parent_path().empty()) fs::create_directories(target.parent_path(), ec);
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    for (const auto& r : rows)
        out << r.dir << '\t' << r.sheet << '\t' << r.quality << '\t' << r.dpi << '\n';
    return (bool)out;
}

}  // namespace

bool qwHabitLoad(const std::string& dirUtf8, QwHabit* out) {
    if (!out) return false;
    *out = QwHabit();
    if (dirUtf8.empty()) return false;
    for (const auto& r : loadHabits()) {
        if (r.dir != dirUtf8) continue;
        out->sheet = r.sheet;
        out->quality = r.quality;
        out->dpi = r.dpi;
        out->valid = true;
        return true;
    }
    return false;
}

bool qwHabitSave(const std::string& dirUtf8, int sheet, int quality, int dpi) {
    if (dirUtf8.empty()) return false;
    std::vector<HabitRow> rows = loadHabits();
    bool seen = false;
    for (auto& r : rows) {
        if (r.dir != dirUtf8) continue;
        r.sheet = sheet;
        r.quality = quality;
        r.dpi = dpi;
        seen = true;
    }
    if (!seen) {
        HabitRow r;
        r.dir = dirUtf8;
        r.sheet = sheet;
        r.quality = quality;
        r.dpi = dpi;
        rows.push_back(r);
    }
    if (rows.size() > kHabitMax) rows.erase(rows.begin(), rows.begin() + (long)(rows.size() - kHabitMax));
    return saveHabits(rows);
}
