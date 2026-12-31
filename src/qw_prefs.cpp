// QuadWarp -- settings storage: one small text file, no dependencies.
#include "qw_prefs.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <system_error>

#ifdef _WIN32
#  include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;

struct Store {
    bool loaded = false;
    bool dirty = false;
    std::map<std::string, std::string> kv;
    std::string path;
};

Store& store() {
    static Store s;
    return s;
}

std::string envOr(const char* name, const char* fallback) {
    const char* v = std::getenv(name);
    return (v && *v) ? std::string(v) : std::string();
}

#ifdef _WIN32
// getenv hands back the environment block in the ANSI code page, so a user called "张伟" gets
// bytes that are not UTF-8 and the config folder ends up with a mojibake name. The wide
// environment is the only one that holds the real characters.
std::string utf8FromWide(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string a((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &a[0], n, nullptr, nullptr);
    return a;
}

std::string wideOr(const wchar_t* name) {
    const wchar_t* v = _wgetenv(name);
    return (v && *v) ? utf8FromWide(v) : std::string();
}
#endif

// Each platform has its own idea of where a small config file belongs.
}  // namespace

std::string qwConfigDir() {
    // Tests and portable runs point this at a scratch folder, so they never touch the
    // real settings of whoever runs them
    std::string override = envOr("QW_CONFIG_DIR", nullptr);
    if (!override.empty()) return override;
#if defined(_WIN32)
    std::string appdata = wideOr(L"APPDATA");
    if (appdata.empty()) appdata = wideOr(L"USERPROFILE");
    if (appdata.empty()) return ".";
    return appdata + "\\QuadWarp";
#elif defined(__APPLE__)
    std::string home = envOr("HOME", nullptr);
    if (home.empty()) return ".";
    return home + "/Library/Application Support/QuadWarp";
#else
    std::string xdg = envOr("XDG_CONFIG_HOME", nullptr);
    if (!xdg.empty()) return xdg + "/quadwarp";
    std::string home = envOr("HOME", nullptr);
    if (home.empty()) return ".";
    return home + "/.config/quadwarp";
#endif
}

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

void load() {
    Store& s = store();
    if (s.loaded) return;
    s.loaded = true;
    s.path = qwConfigDir() + "/settings.conf";
    std::ifstream in(fs::u8path(s.path));   // a narrow path would go through the ANSI code page
    if (!in) return;                      // first run
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq));
        if (key.empty()) continue;
        s.kv[key] = line.substr(eq + 1);
    }
}

}  // namespace

std::string qwPrefFilePath() {
    load();
    return store().path;
}

std::string qwPrefGet(const char* key, const char* fallback) {
    load();
    auto it = store().kv.find(key);
    if (it == store().kv.end()) return fallback ? std::string(fallback) : std::string();
    return it->second;
}

int qwPrefGetInt(const char* key, int fallback) {
    const std::string v = qwPrefGet(key, "");
    if (v.empty()) return fallback;
    char* end = nullptr;
    long n = std::strtol(v.c_str(), &end, 10);
    if (end == v.c_str()) return fallback;
    return (int)n;
}

void qwPrefSet(const char* key, const std::string& value) {
    load();
    Store& s = store();
    auto it = s.kv.find(key);
    if (it != s.kv.end() && it->second == value) return;
    s.kv[key] = value;
    s.dirty = true;
}

void qwPrefSetInt(const char* key, int value) {
    qwPrefSet(key, std::to_string(value));
}

void qwPrefRemove(const char* key) {
    load();
    Store& s = store();
    if (s.kv.erase(key)) s.dirty = true;
}

void qwPrefFlush() {
    Store& s = store();
    if (!s.dirty) return;
    std::error_code ec;
    fs::path p = fs::u8path(s.path);
    fs::create_directories(p.parent_path(), ec);
    // Write beside the real file and rename, so a crash never leaves half a settings file
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out << "# QuadWarp settings\n";
        for (const auto& it : s.kv) out << it.first << '=' << it.second << '\n';
    }
    fs::rename(tmp, p, ec);
    if (!ec) s.dirty = false;
}
