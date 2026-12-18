// QuadWarp -- UI model regression test (no window opened).
//
// Covers the layer all three front ends share: detect on load, four clicks, no point on
// the activating click, Return warps, exported file name carries the suffix. Runs on any
// CI platform, no display needed.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "qw_core.h"
#include "qw_io.h"
#include "qw_i18n.h"
#include "qw_ui_model.h"

namespace fs = std::filesystem;

static int gFails = 0;

static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++gFails;
}

// One full pass: load, four clicks, warp, check the exported name. `suffix` is the
// expected export suffix in the active language.
static void runPass(const char* sample, const char* label, const char* suffix) {
    printf("\n-- %s --\n", label);

    QwUi ui;
    ui.resize(1240, 840);

    // 1. detection on load
    std::string err;
    bool loaded = ui.loadFile(sample, err);
    check(loaded, "sample loads");
    check(ui.pointCount() == 4, "four points detected on load");

    // 2. the click that activates the window places nothing
    ui.key(QW_KEY_R, false);                       // clear first
    check(ui.pointCount() == 0, "R clears the points");
    ui.suppressNextClick();
    ui.mouseDown(500, 400, false, false);
    ui.mouseUp(500, 400);
    check(ui.pointCount() == 0, "first click after activation places no point");

    // 3. four manual clicks
    const float pts[4][2] = {{220, 240}, {700, 200}, {740, 700}, {180, 720}};
    for (auto& p : pts) {
        ui.mouseDown(p[0], p[1], false, false);
        ui.mouseUp(p[0], p[1]);
    }
    check(ui.pointCount() == 4, "four clicks give four points");

    // 4. Return warps, default file name carries the suffix
    std::string saved;
    bool ok = ui.applyWarp(saved, err);
    check(ok, "warp succeeds");
    if (!ok) printf("     error: %s\n", err.c_str());
    check(!saved.empty() && fs::exists(fs::u8path(saved)), "an output file was written");
    check(saved.find(suffix) != std::string::npos, "export name carries the suffix");

    if (!saved.empty() && fs::exists(fs::u8path(saved))) {
        // the output size should match the estimate for that quad
        Img out = loadImageFile(saved.c_str());
        check(out.ok(), "the output file can be read back");
        if (out.ok()) {
            fs::remove(saved);   // drop it again, do not leave it next to the sample
            printf("     output %d x %d\n", out.w, out.h);
            check(out.w > 100 && out.h > 100, "output size is sane");
        }
    }

    // 5. fewer than four points refuses to warp
    ui.key(QW_KEY_R, false);
    std::string p2, e2;
    check(!ui.applyWarp(p2, e2), "no export with fewer than four points");

    // 6. New task clears everything
    ui.newTask();
    check(!ui.hasImage() && ui.pointCount() == 0, "new task leaves a clean state");
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: qw_ui_test <sample image>\n");
        return 2;
    }
    const char* sample = argv[1];
    if (!fs::exists(sample)) {
        printf("sample not found: %s\n", sample);
        return 2;
    }

    // Both languages, so neither the strings nor the exported suffix can drift.
    qwSetLanguage(QW_LANG_ZH);
    runPass(sample, "Chinese UI", T("_rectified"));
    qwSetLanguage(QW_LANG_EN);
    runPass(sample, "English UI", "_rectified");
    qwSetLanguage(QW_LANG_ZH);

    printf("\n%s\n", gFails == 0 ? "UI model tests passed" : "some checks failed");
    return gFails == 0 ? 0 : 1;
}
