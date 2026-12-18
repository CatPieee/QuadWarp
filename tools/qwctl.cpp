// qwctl -- cross-platform command line front end (Windows / Linux / macOS).
// The GUI needs a desktop, this tool exposes the same algorithm for scripting and
// batch processing.
#include "qw_core.h"
#include "qw_io.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <filesystem>

#ifdef _WIN32
#  include <windows.h>
#endif

namespace fs = std::filesystem;

static void usage() {
    printf(
        "qwctl -- QuadWarp command line tool\n"
        "\n"
        "Usage:\n"
        "  qwctl detect <image>                          print the four corners and the confidence\n"
        "  qwctl warp   <image> --corners x1,y1,...      rectify using the given corners\n"
        "  qwctl auto   <image> [--min-score 0.4]        detect the corners, then rectify\n"
        "\n"
        "Options:\n"
        "  --out <file>        output path; the extension picks the format, default\n"
        "                      <name>_rectified.<source format> next to the source\n"
        "  --suffix <text>     default \"_rectified\"\n"
        "  --ratio <ratio>     a4p a4l a5p 1:1 16:9 4:3 3:2 card\n"
        "  --width <px>        output width (with --ratio the height follows the ratio)\n"
        "  --height <px>       output height (only without --ratio)\n"
        "  --jpeg              write JPEG instead of the source format\n"
        "  --quality <1-100>   quality for lossy formats, default 95\n"
        "\n"
        "Examples:\n"
        "  qwctl auto scan.jpg --ratio a4p\n"
        "  qwctl warp page.png --corners 120,80,980,60,1000,720,110,700 --out out.png\n");
}

// On Windows fs::path reads narrow strings in the local code page, so non-ASCII paths
// have to go through u8path; reading a path back needs the UTF-8 flavour for the same
// reason.
static fs::path toPath(const std::string& s) {
#ifdef _WIN32
    return fs::u8path(s);
#else
    return fs::path(s);
#endif
}

static std::string fromPath(const fs::path& p) {
#ifdef _WIN32
    return p.u8string();
#else
    return p.string();
#endif
}

static bool parseCorners(const char* s, float q[8]) {
    std::vector<float> v;
    const char* p = s;
    while (*p) {
        char* end = nullptr;
        float f = strtof(p, &end);
        if (end == p) { p++; continue; }
        v.push_back(f);
        p = end;
        while (*p == ',' || *p == ' ' || *p == ';') p++;
    }
    if (v.size() != 8) return false;
    for (int i = 0; i < 8; i++) q[i] = v[i];
    return true;
}

struct Ratio { const char* name; double w, h; };
static const Ratio kRatios[] = {
    {"a4p", 210, 297}, {"a4l", 297, 210}, {"a5p", 148, 210},
    {"1:1", 1, 1}, {"16:9", 16, 9}, {"4:3", 4, 3}, {"3:2", 3, 2},
    {"card", 85.6, 54.0},
};

static int run(const std::vector<std::string>& args) {
    if (args.size() < 3) { usage(); return 1; }

    std::string cmd = args[1];
    std::string inPath = args[2];
    if (cmd == "-h" || cmd == "--help" || cmd == "help") { usage(); return 0; }
    if (cmd != "detect" && cmd != "warp" && cmd != "auto") {
        fprintf(stderr, "unknown command: %s\n", cmd.c_str());
        usage();
        return 1;
    }

    float corners[8];
    bool haveCorners = false;
    std::string outPath, suffix = "_rectified", ratio;
    int width = 0, height = 0, quality = 95;
    bool jpeg = false;
    double minScore = 0.4;

    for (size_t i = 3; i < args.size(); i++) {
        const std::string& a = args[i];
        auto next = [&](const char* def) -> std::string {
            return (i + 1 < args.size()) ? args[++i] : std::string(def);
        };
        if (a == "--corners") {
            if (!parseCorners(next("").c_str(), corners)) { fprintf(stderr, "--corners needs eight numbers\n"); return 1; }
            haveCorners = true;
        }
        else if (a == "--out") outPath = next("");
        else if (a == "--suffix") suffix = next("_rectified");
        else if (a == "--ratio") ratio = next("");
        else if (a == "--width") width = atoi(next("0").c_str());
        else if (a == "--height") height = atoi(next("0").c_str());
        else if (a == "--quality") quality = atoi(next("95").c_str());
        else if (a == "--min-score") minScore = atof(next("0.4").c_str());
        else if (a == "--jpeg") jpeg = true;
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else { fprintf(stderr, "unknown option: %s\n", a.c_str()); return 1; }
    }

    Img src = loadImageFile(inPath.c_str());
    if (!src.ok()) { fprintf(stderr, "cannot read image: %s\n", inPath.c_str()); return 1; }

    if (!haveCorners) {
        float q[8], score = 0;
        bool ok = detectQuad(src, q, score);
        printf("detect %dx%d: %s, confidence %.2f\n", src.w, src.h, ok ? "quad found" : "not found", score);
        if (!ok || score < minScore) {
            fprintf(stderr, "confidence too low (< %.2f), pass --corners explicitly\n", minScore);
            return 2;
        }
        memcpy(corners, q, sizeof(q));
        haveCorners = true;
    }

    float ordered[8];
    orderPoints(corners, ordered);

    if (cmd == "detect") {
        printf("corners (TL/TR/BR/BL): (%.1f,%.1f) (%.1f,%.1f) (%.1f,%.1f) (%.1f,%.1f)\n",
               ordered[0], ordered[1], ordered[2], ordered[3],
               ordered[4], ordered[5], ordered[6], ordered[7]);
        return 0;
    }

    int outW = width, outH = height;
    if (!ratio.empty()) {
        const Ratio* r = nullptr;
        for (const auto& it : kRatios) if (ratio == it.name) r = &it;
        if (!r) { fprintf(stderr, "unknown --ratio: %s\n", ratio.c_str()); return 1; }
        if (outW <= 0) outW = 1785;                       // default width matches A4 portrait
        outH = (int)lround(outW * r->h / r->w);
    } else if (outW <= 0) {
        autoSize(ordered, outW, outH);
        if (outH <= 0) outH = outW;
    } else if (outH <= 0) {
        int w0 = 0, h0 = 0;
        autoSize(ordered, w0, h0);
        outH = (int)lround((double)outW * h0 / (w0 ? w0 : 1));
    }
    if (outW <= 0 || outH <= 0) { fprintf(stderr, "cannot work out the output size\n"); return 1; }

    Img out = warpByQuad(src, ordered, outW, outH);
    if (!out.ok()) { fprintf(stderr, "warp failed\n"); return 1; }

    if (outPath.empty()) {
        // Same format as the source; --jpeg overrides that.
        int fmt = jpeg ? QW_FMT_JPEG : qwSaveFormatFor(inPath.c_str());
        fs::path p = toPath(inPath);
        std::string stem = fromPath(p.stem());
        fs::path dir = p.parent_path();
        outPath = fromPath(dir / toPath(stem + suffix + "." + qwFormatExt(fmt)));
    }
    if (!saveImageFile(out, outPath.c_str(), quality)) {
        fprintf(stderr, "cannot write file: %s\n", outPath.c_str());
        return 1;
    }
    printf("wrote %dx%d -> %s\n", outW, outH, outPath.c_str());
    return 0;
}

#ifdef _WIN32
static std::string wideToUtf8(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s((size_t)n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    return s;
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    int argc = 0;
    wchar_t** wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    for (int i = 0; i < argc; i++) args.push_back(wideToUtf8(wargv[i]));
    if (wargv) LocalFree(wargv);
    return run(args);
}
#else
int main(int argc, char** argv) {
    return run(std::vector<std::string>(argv, argv + argc));
}
#endif
