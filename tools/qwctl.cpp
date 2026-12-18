// qwctl —— 跨平台命令行版本（Windows / Linux / macOS 通用）
// 图形界面是 macOS 专属（AppKit），这个工具提供同样的算法，方便脚本化与批量处理。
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
        "qwctl — QuadWarp 命令行工具\n"
        "\n"
        "用法:\n"
        "  qwctl detect <图片>                          只报识别到的四个角与把握\n"
        "  qwctl warp   <图片> --corners x1,y1,...      按给定四点做透视校正\n"
        "  qwctl auto   <图片> [--min-score 0.4]        自动识别四点后校正\n"
        "\n"
        "通用选项:\n"
        "  --out <文件>        输出路径，默认 <原名>_校正.png（同目录）\n"
        "  --suffix <后缀>     默认 \"_校正\"\n"
        "  --ratio <比例>      a4p a4l a5p 1:1 16:9 4:3 3:2 card\n"
        "  --width <像素>      输出宽（给比例时高度按比例算；不给则按四点估算）\n"
        "  --height <像素>     输出高（仅在未给比例时生效）\n"
        "  --jpeg             输出 JPEG（默认 PNG）\n"
        "  --quality <1-100>  JPEG 质量，默认 95\n"
        "\n"
        "示例:\n"
        "  qwctl auto scan.jpg --ratio a4p\n"
        "  qwctl warp page.png --corners 120,80,980,60,1000,720,110,700 --out out.png\n");
}

// Windows 上 fs::path 会把窄字符串按本地代码页解释，中文路径得走 u8path；
// 反向取字符串时同理，要用 UTF-8 版本，否则中文名会变成乱码。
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
        fprintf(stderr, "不认识的命令: %s\n", cmd.c_str());
        usage();
        return 1;
    }

    float corners[8];
    bool haveCorners = false;
    std::string outPath, suffix = "_校正", ratio;
    int width = 0, height = 0, quality = 95;
    bool jpeg = false;
    double minScore = 0.4;

    for (size_t i = 3; i < args.size(); i++) {
        const std::string& a = args[i];
        auto next = [&](const char* def) -> std::string {
            return (i + 1 < args.size()) ? args[++i] : std::string(def);
        };
        if (a == "--corners") {
            if (!parseCorners(next("").c_str(), corners)) { fprintf(stderr, "四个角格式不对，要 8 个数\n"); return 1; }
            haveCorners = true;
        }
        else if (a == "--out") outPath = next("");
        else if (a == "--suffix") suffix = next("_校正");
        else if (a == "--ratio") ratio = next("");
        else if (a == "--width") width = atoi(next("0").c_str());
        else if (a == "--height") height = atoi(next("0").c_str());
        else if (a == "--quality") quality = atoi(next("95").c_str());
        else if (a == "--min-score") minScore = atof(next("0.4").c_str());
        else if (a == "--jpeg") jpeg = true;
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else { fprintf(stderr, "不认识的参数: %s\n", a.c_str()); return 1; }
    }

    Img src = loadImageFile(inPath.c_str());
    if (!src.ok()) { fprintf(stderr, "读不了这张图: %s\n", inPath.c_str()); return 1; }

    if (!haveCorners) {
        float q[8], score = 0;
        bool ok = detectQuad(src, q, score);
        printf("识别 %dx%d: %s，把握 %.2f\n", src.w, src.h, ok ? "找到四边形" : "没找到", score);
        if (!ok || score < minScore) {
            fprintf(stderr, "把握不足（< %.2f），建议用 --corners 手工给四个角\n", minScore);
            return 2;
        }
        memcpy(corners, q, sizeof(q));
        haveCorners = true;
    }

    float ordered[8];
    orderPoints(corners, ordered);

    if (cmd == "detect") {
        printf("四角（左上/右上/右下/左下）: (%.1f,%.1f) (%.1f,%.1f) (%.1f,%.1f) (%.1f,%.1f)\n",
               ordered[0], ordered[1], ordered[2], ordered[3],
               ordered[4], ordered[5], ordered[6], ordered[7]);
        return 0;
    }

    int outW = width, outH = height;
    if (!ratio.empty()) {
        const Ratio* r = nullptr;
        for (const auto& it : kRatios) if (ratio == it.name) r = &it;
        if (!r) { fprintf(stderr, "不认识的 --ratio: %s\n", ratio.c_str()); return 1; }
        if (outW <= 0) outW = 1785;                       // 默认宽度跟 A4 竖向一致
        outH = (int)lround(outW * r->h / r->w);
    } else if (outW <= 0) {
        autoSize(ordered, outW, outH);
        if (outH <= 0) outH = outW;
    } else if (outH <= 0) {
        int w0 = 0, h0 = 0;
        autoSize(ordered, w0, h0);
        outH = (int)lround((double)outW * h0 / (w0 ? w0 : 1));
    }
    if (outW <= 0 || outH <= 0) { fprintf(stderr, "输出尺寸算不出来\n"); return 1; }

    Img out = warpByQuad(src, ordered, outW, outH);
    if (!out.ok()) { fprintf(stderr, "变换失败\n"); return 1; }

    if (outPath.empty()) {
        fs::path p = toPath(inPath);
        std::string stem = fromPath(p.stem());
        fs::path dir = p.parent_path();
        outPath = fromPath(dir / toPath(stem + suffix + (jpeg ? ".jpg" : ".png")));
    }
    if (!saveImageFile(out, outPath.c_str(), jpeg, quality)) {
        fprintf(stderr, "写不了文件: %s\n", outPath.c_str());
        return 1;
    }
    printf("输出 %dx%d -> %s\n", outW, outH, outPath.c_str());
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
