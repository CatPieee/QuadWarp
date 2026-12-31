// QuadWarp -- UI model regression test (no window opened).
//
// Covers the layer all three front ends share: detect on load, four clicks, no point on
// the activating click, Return warps, exported file name carries the suffix. Runs on any
// CI platform, no display needed.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "qw_core.h"
#include "qw_io.h"
#include "qw_job.h"
#include "qw_tiff.h"
#include "qw_i18n.h"
#include "qw_prefs.h"
#include "qw_snap.h"
#include "qw_ui_model.h"
#include "qw_enhance.h"
#include "qw_refine.h"
#include "qw_pdf.h"
#include "qw_progress.h"

namespace fs = std::filesystem;

static int gFails = 0;

static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++gFails;
}

// Scratch files and reading them back, in a way that is the same on every platform.
//
// Two Windows-only traps live here, both of them in the test, not in the app:
//   * "C:\\tmp" does not exist on a CI runner, so a hard-coded "/tmp" silently fails to write.
//     fs::temp_directory_path() is /tmp on POSIX and %TEMP% on Windows.
//   * the name of a result carries a suffix in the language the app is set to ("_校正"), which is
//     UTF-8. A narrow fopen goes through the ANSI code page on Windows and misses the file, so
//     everything is read through fs::u8path instead.
static std::string scratchPath(const char* name) {
    std::error_code ec;
    fs::path dir = fs::temp_directory_path(ec);
    if (ec || dir.empty()) dir = fs::current_path();
    fs::create_directories(dir, ec);
    return (dir / name).u8string();
}

static std::string readAllBytes(const std::string& utf8Path) {
    std::string all;
    std::ifstream in(fs::u8path(utf8Path), std::ios::binary);
    if (!in) return all;
    char buf[4096];
    while (in.read(buf, sizeof buf) || in.gcount() > 0)
        all.append(buf, (size_t)in.gcount());
    return all;
}


// Every pass starts from an empty ledger: remembering corners means one pass would otherwise
// see the corners a previous pass left on the same sample file.
static void freshLedger() {
    std::error_code ec;
    fs::remove(fs::u8path(qwProgressFilePath()), ec);
}

// Folder habits are deliberately sticky, so a pass that asserts the app's defaults has to start
// from a config dir where no folder has been taught anything yet.
static void freshHabits() {
    std::error_code ec;
    fs::remove(fs::u8path(qwHabitPath()), ec);
}

// One full pass: load, four clicks, warp, check the exported name. `suffix` is the
// expected export suffix in the active language.
static void runPass(const char* sample, const char* label, const char* suffix) {
    freshLedger();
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
    // clear of the batch list on the left (236 px wide) and of the toolbar on top
    const float pts[4][2] = {{300, 240}, {700, 200}, {740, 700}, {280, 720}};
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

// Batch: a whole folder becomes a list, saving one auto-advances to the next.
static void batchPass(const char* sample) {
    freshLedger();
    printf("\n-- batch --\n");
    fs::path dir = fs::temp_directory_path() / "qw_batch_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    for (int i = 1; i <= 3; i++) {
        fs::path dst = dir / ("page" + std::to_string(i) + ".png");
        fs::copy_file(fs::u8path(sample), dst, fs::copy_options::overwrite_existing, ec);
    }
    // results living in the same folder must not come back as work to do
    // u8path everywhere: a narrow literal would go through the local code page on Windows
    const fs::path outEn = dir / fs::u8path("page1_rectified.png");
    const fs::path outZh = dir / fs::u8path("page2_\u6821\u6b63.png");
    fs::copy_file(dir / "page1.png", outEn, fs::copy_options::overwrite_existing, ec);
    fs::copy_file(dir / "page2.png", outZh, fs::copy_options::overwrite_existing, ec);

    // a folder drop plus one of its files must not duplicate
    std::vector<std::string> in{dir.u8string(), (dir / "page2.png").u8string()};
    std::vector<std::string> out;
    check(qwCollectImages(in, out) && out.size() == 3,
          "folder expands to three images: no duplicates, no results of our own");
    const std::string zhNum = std::string("page_\u6821\u6b632.jpg");
    const std::string zhOdd = std::string("photo_\u6821\u6b63\u7684.png");
    check(qwLooksLikeOutput("a/page_rectified.png") && qwLooksLikeOutput(zhNum.c_str()) &&
              !qwLooksLikeOutput("page.jpg") && !qwLooksLikeOutput(zhOdd.c_str()),
          "output names are recognised, look-alike names are not");
    // ...and they are results, so the queue below must start clean
    fs::remove(outEn, ec);
    fs::remove(outZh, ec);

    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.openFolder(dir.u8string().c_str(), err), "folder opens");
    check(ui.listCount() == 3, "list holds three images");
    check(ui.listSel() == 0, "starts on the first image");
    check(ui.hasImage(), "first image is loaded");
    check(ui.sidebarVisible(), "sidebar shows for a batch");
    for (int i = 0; i < 6; i++) ui.tick();       // rows come in a couple per tick
    check(ui.listThumbReady(0), "the first row has a thumbnail");

    // clear of the batch list on the left (236 px wide) and of the toolbar on top
    const float pts[4][2] = {{300, 240}, {700, 200}, {740, 700}, {280, 720}};
    for (auto& p : pts) {
        ui.mouseDown(p[0], p[1], false, false);
        ui.mouseUp(p[0], p[1]);
    }
    std::string saved;
    check(ui.applyWarp(saved, err), "first image warps");
    check(ui.listDone(0), "first image is ticked off");
    check(ui.listSel() == 1, "saving moves on to the next image");
    check(!ui.listDone(1), "the second image is still to do");

    // stepping back and forth stays inside the list
    check(ui.selectPrev(err) && ui.listSel() == 0, "previous image steps back");
    check(ui.selectPrev(err) || ui.listSel() == 0, "previous stops at the first image");

    // the tick survives a restart: a new window on the same folder starts out one ahead
    {
        QwUi again;
        again.resize(1240, 840);
        std::string e2;
        check(again.openFolder(dir.u8string().c_str(), e2), "the folder opens again");
        check(again.listDone(0), "the finished image is still ticked");
        check(again.listSel() == 1, "and the list resumes on the first unfinished one");

        // a deleted result means the page is due again
        std::error_code dec;
        fs::remove(fs::u8path(saved), dec);
        QwUi third;
        third.resize(1240, 840);
        std::string e3;
        check(third.openFolder(dir.u8string().c_str(), e3), "folder opens a third time");
        check(!third.listDone(0), "a missing result puts the image back in the queue");
        check(third.listSel() == 0, "so the list starts at the top again");
    }

    fs::remove_all(dir, ec);

}


// Ctrl+Z walks back through corner edits.
static void undoPass(const char* sample) {
    freshLedger();
    std::string err;
    QwUi ui;
    ui.resize(1240, 840);
    check(ui.loadFile(sample, err), "undo: sample loads");
    check(ui.pointCount() == 4, "undo: detection gave four points");
    check(ui.title().find("before") != std::string::npos, "the window title names the file");
    ui.key(QW_KEY_R, false);
    check(ui.pointCount() == 0, "undo: R cleared them");
    check(ui.undo() && ui.pointCount() == 4, "undo brings the four points back");
    while (ui.undo()) {}                       // run dry: must not crash
    check(true, "undo can run dry without crashing");
}

// The magnifier sits in the corner, its grip drags it, and the spot is remembered.
static void loupePass(const char* sample) {
    freshLedger();
    std::string err;
    QwUi m;
    m.resize(1240, 840);
    {
        check(m.loadFile(sample, err), "magnifier: image opens");
        const QwRect r0 = m.loupeRect();
        check(r0.w > 0, "magnifier has a box");
        m.mouseDrag(r0.x + 10, r0.y + 10);      // a drag without a press does nothing
        check(std::fabs(m.loupeRect().x - r0.x) < 0.5f, "no move without a press");
        m.mouseDown(r0.x + 10, r0.y + 10, false, false);   // grab the grip corner
        m.mouseDrag(r0.x - 200, r0.y - 150);
        m.mouseUp(r0.x - 200, r0.y - 150);
        const QwRect r1 = m.loupeRect();
        check(r1.x < r0.x - 150, "the grip moves the magnifier");
        QwUi again;                              // a fresh window reads the saved spot back
        again.resize(1240, 840);
        check(std::fabs(again.loupeRect().x - r1.x) < 2.f &&
              std::fabs(again.loupeRect().y - r1.y) < 2.f, "the spot comes back next launch");
        qwPrefRemove("loupe.dx");
        qwPrefRemove("loupe.dy");
        qwPrefFlush();
    }
}

// Magnetic corners through the model: the same call a dragged point makes.
static void snapPass() {
    freshLedger();
    printf("\n-- magnetic corners --\n");
    Img page(320, 240, 1);
    for (int y = 0; y < page.h; y++)
        for (int x = 0; x < page.w; x++)
            page.at(x, y)[0] = (x >= 60 && x < 260 && y >= 50 && y < 190) ? 245 : 40;

    QwUi ui;
    ui.resize(1240, 840);
    ui.setImage(std::move(page), "snap", "");
    ui.setSnap(true);
    check(ui.snapOn(), "snap is on");

    float x = 67.f, y = 56.f;
    const bool moved = ui.snapPointToCorner(x, y);
    check(moved, "the model snaps a nearby point");
    check(std::fabs(x - 60.f) <= 2.5f && std::fabs(y - 50.f) <= 2.5f, "and it lands on the corner");

    ui.setSnap(false);
    float x2 = 67.f, y2 = 56.f;
    check(!ui.snapPointToCorner(x2, y2) && x2 == 67.f && y2 == 56.f, "switching the magnet off leaves it alone");
    ui.setSnap(true);

    // Cmd/Ctrl flips the toggle for one point only, and never touches the saved preference
    float x3 = 67.f, y3 = 56.f;
    check(!ui.snapPointToCorner(x3, y3, true) && x3 == 67.f && y3 == 56.f,
          "the override places a point freely while the magnet is on");
    check(ui.snapOn(), "and the toggle stays where it was");
    ui.setSnap(false);
    float x4 = 67.f, y4 = 56.f;
    check(ui.snapPointToCorner(x4, y4, true) && std::fabs(x4 - 60.f) <= 2.5f,
          "with the magnet off the override snaps for one point");

    // the toggle says which way it is, so "is the magnet on?" never has to be guessed
    auto hasText = [&](const char* want) {
        std::vector<QwCmd> cmds;
        ui.build(cmds);
        for (auto& c : cmds)
            if (c.kind == QW_TEXT && c.text == want) return true;
        return false;
    };
    check(hasText(T("Snap: Off")), "the toolbar says the magnet is off");
    ui.setSnap(true);
    check(hasText(T("Snap: On")), "and says it is on again");
}

// The "fighting" timer in isolation: it must need both a pointer that stayed away and a
// pointer that kept moving, and it must let go exactly once.
static void fightPass() {
    freshLedger();
    printf("\n-- the magnet gives up when the pointer fights it --\n");
    QwSnapFight f;
    check(!f.update(false, 0.f, 10, 10, 0.0), "a point following the pointer is no fight");
    f.reset();
    f.update(true, 2.f, 10, 10, 0.0);
    check(!f.released, "a pointer aimed at the corner is no fight");
    f.reset();
    f.update(true, 8.f, 10, 10, 0.0);
    check(!f.update(true, 8.f, 10, 10, 2.0), "holding still is no fight");
    check(!f.released, "so the magnet stays armed");
    f.reset();
    f.update(true, 8.f, 10, 10, 0.0);
    check(!f.update(true, 8.f, 14, 10, 0.2), "not before the delay is up");
    check(f.update(true, 8.f, 16, 10, 1.2), "lets go once the delay is up and the pointer moved");
    check(f.released, "and it stays let go");
    check(!f.update(true, 8.f, 30, 10, 5.0), "it lets go only once");
    f.reset();
    check(!f.released, "a new drag arms it again");
}

// End to end through the model: Cmd/Ctrl places a point freely, and a pointer that keeps
// pushing away from the corner takes the magnet away for the rest of that drag.
static void magnetPass() {
    freshLedger();
    printf("\n-- the magnet, through the model --\n");
    Img page(320, 240, 1);
    for (int y = 0; y < page.h; y++)
        for (int x = 0; x < page.w; x++)
            page.at(x, y)[0] = (x >= 60 && x < 260 && y >= 50 && y < 190) ? 245 : 40;

    QwUi ui;
    ui.resize(1240, 840);
    ui.setImage(std::move(page), "magnet", "");
    ui.key(QW_KEY_R, false);          // drop whatever the detector put there

    // Learn the screen <-> image mapping from two clicks, so the test does not need to
    // know how the window lays itself out.
    ui.setSnap(false);
    ui.mouseDown(300, 240, false, false);
    ui.mouseUp(300, 240);
    ui.mouseDown(500, 300, false, false);
    ui.mouseUp(500, 300);
    check(ui.pointCount() == 2, "two clicks give the mapping");
    const QwPt a = ui.pointAt(0), b = ui.pointAt(1);
    const float kx = (b.x - a.x) / 200.f, ky = (b.y - a.y) / 60.f;
    check(kx > 0.01f && ky > 0.01f, "the image maps onto the canvas");
    // screen position of image (60, 50), the top-left corner of the page
    const float cx = 300.f + (60.f - a.x) / kx;
    const float cy = 240.f + (50.f - a.y) / ky;

    // 1. the magnet is on: a click five pixels off the corner lands on it
    ui.key(QW_KEY_R, false);
    ui.setSnap(true);
    ui.mouseDown(cx + 5, cy + 5, false, false);
    ui.mouseUp(cx + 5, cy + 5);
    const QwPt on = ui.pointAt(0);
    check(std::fabs(on.x - 60.f) < 2.f && std::fabs(on.y - 50.f) < 2.f,
          "a click near the corner is pulled onto it");
    check(ui.snapMark() == 0, "and that corner is bracketed, so the snap is visible");

    // 2. Cmd/Ctrl held: the same click stays where the pointer is
    ui.key(QW_KEY_R, false);
    ui.mouseDown(cx + 5, cy + 5, false, true);
    ui.mouseUp(cx + 5, cy + 5);
    const QwPt free = ui.pointAt(0);
    check(free.x > 61.f && free.y > 51.f, "Cmd/Ctrl keeps that one point off the corner");
    check(ui.snapMark() == -1, "a point placed by hand gets no brackets");

    // 3. the pointer keeps pushing away: after the delay the magnet lets go, mid-drag
    ui.key(QW_KEY_R, false);
    ui.setSnapFightDelay(0.0);        // no sleeping in tests
    ui.mouseDown(cx + 5, cy + 5, false, false);
    for (int i = 1; i <= 6; i++) ui.mouseDrag(cx + 5 + i * 0.8f, cy + 5 + i * 0.5f);
    check(ui.snapLetGo(), "the magnet lets go while the drag is still going on");
    const QwPt went = ui.pointAt(0);
    check(went.x > 61.f, "and the point follows the pointer again");
    check(ui.snapMark() == -1, "the brackets go with the magnet");
    ui.mouseUp(cx + 9.8f, cy + 8.f);
    check(!ui.snapLetGo(), "releasing the mouse arms the magnet for the next drag");

    // 4. one event is never enough: the first drag event only starts the clock
    ui.key(QW_KEY_R, false);
    ui.setSnapFightDelay(0.0);
    ui.mouseDown(cx + 5, cy + 5, false, false);
    ui.mouseDrag(cx + 9, cy + 8);
    check(!ui.snapLetGo(), "the first drag event starts the clock but never lets go");
    ui.mouseUp(cx + 9, cy + 8);
    ui.setSnapFightDelay(0.45);
}

// The chrome around the canvas: a toolbar that reads in groups, one standing readout at the
// end of the status bar, and a selected handle you can actually see.
static void chromePass(const char* sample) {
    freshLedger();
    printf("\n-- the chrome --\n");
    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.loadFile(sample, err), "sample loads");

    std::vector<QwCmd> cmds;
    ui.build(cmds);

    // exactly one right-aligned readout, and it reports the zoom
    // "Zoom" on its own is not a key in the string table; the format string is
    std::string zoomKey = T("Zoom %.0f%%");
    zoomKey = zoomKey.substr(0, zoomKey.find(' '));
    std::string chip;
    int chips = 0;
    for (auto& c : cmds)
        if (c.kind == QW_TEXT && c.align == 2 &&
            c.text.find(zoomKey) != std::string::npos) {
            chip = c.text;
            ++chips;
        }
    check(chips == 1, "the status bar carries a standing zoom readout");
    check(chip.find("×") != std::string::npos,
          "and it states the output size once the four corners are set");

    // ... and nowhere else: the preview panel used to say it a second time
    int dupes = 0;
    for (auto& c : cmds)
        if (c.kind == QW_TEXT && c.align != 2 && c.text.rfind(T("Output"), 0) == 0) ++dupes;
    check(dupes == 0, "the output size is stated in one place only");

    // full-height rules split the bar into groups instead of one undivided ribbon
    int rules = 0;
    for (auto& c : cmds)
        if (c.kind == QW_RECT && c.w <= 1.5f && c.h > 30.f && c.y < 0.5f) ++rules;
    check(rules >= 2, "the toolbar is grouped by full-height rules");

    // the selected handle wears an extra halo ring, so a drag has one obvious target
    auto ringCount = [&](void) {
        std::vector<QwCmd> v;
        ui.build(v);
        int n = 0;
        for (auto& c : v)
            if (c.kind == QW_RING) ++n;
        return n;
    };
    const int plain = ringCount();
    QwPt p0 = ui.pointAt(0);
    float sx = 0, sy = 0;
    ui.imgToScreen(p0.x, p0.y, sx, sy);
    ui.mouseDown(sx, sy, false, false);
    ui.mouseUp(sx, sy);
    check(ringCount() == plain + 1, "the selected handle gets its own halo");
}


// Cleanup and PDF, through the shared model: the button cycles, the label follows, the file
// that gets written is the cleaned one, and one PDF comes out with a page per result.
static void exportPass(const char* sample) {
    freshLedger();
    freshHabits();
    printf("\n-- cleanup and PDF --\n");
    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.loadFile(sample, err), "sample loads");

    check(ui.enhance() == QW_ENH_OFF, "cleanup starts off");
    check(std::string(ui.enhanceLabel()).find(T(qwEnhanceLabel(QW_ENH_OFF))) != std::string::npos,
          "the button names the mode it is in");
    ui.cycleEnhance();
    check(ui.enhance() == QW_ENH_GRAY, "the button cycles to grayscale");
    check(std::string(ui.enhanceLabel()).find(T(qwEnhanceLabel(QW_ENH_GRAY))) != std::string::npos,
          "and the label follows");
    ui.cycleEnhance();
    ui.cycleEnhance();
    check(ui.enhance() == QW_ENH_SHADOW, "three presses reach shadow off");
    ui.cycleEnhance();
    check(ui.enhance() == QW_ENH_OFF, "the fourth comes back around to Original");

    // the exported file is a one-channel grayscale when the mode says so
    ui.setEnhance(QW_ENH_GRAY);
    // the four corners come from detection on load, so there is nothing to click here
    std::string path, e2;
    const bool warped = ui.applyWarp(path, e2);
    check(warped, "the warp still runs with cleanup on");
    if (warped) {
        Img out = loadImageFile(path.c_str());
        // stb's JPEG writer has no one-component path (it always emits YCbCr with three), so a
        // gray page comes back as 3 channels holding the same value everywhere; ImageIO writes a
        // real 1-channel JPEG. Both are "the page is gray", which is what the mode promises.
        bool gray = out.ok() && out.c == 1;
        if (out.ok() && out.c >= 3) {
            int worst = 0;
            for (int y = 0; y < out.h && worst <= 3; ++y) {
                const unsigned char* r = out.row(y);
                for (int x = 0; x < out.w; ++x) {
                    const int p0 = r[x * out.c], p1 = r[x * out.c + 1], p2 = r[x * out.c + 2];
                    worst = std::max(worst, std::max(std::abs(p0 - p1), std::abs(p0 - p2)));
                    if (worst > 3) break;
                }
            }
            gray = worst <= 3;   // JPEG is lossy: the channels differ by a hair, not by colour
        }
        check(gray, "grayscale cleanup writes a gray page");
        std::error_code ec;
        fs::remove(fs::u8path(path), ec);
    }

    // Saving presets: the button cycles, the label follows, and a smaller preset is a smaller file.
    check(ui.quality() == QW_QUAL_HIGH, "the saving preset starts at High");
    check(std::string(ui.qualityLabel()).find(T(qwQualityLabel(QW_QUAL_HIGH))) != std::string::npos,
          "and its label names the preset");
    ui.cycleQuality();
    check(ui.quality() == QW_QUAL_SMALL, "one press wraps round to Small");
    ui.setQuality(QW_QUAL_HIGH);

    std::string bigPath, tinyPath, eq;
    const bool okBig = ui.applyWarp(bigPath, eq);
    ui.setQuality(QW_QUAL_SMALL);
    const bool okTiny = ui.applyWarp(tinyPath, eq);
    if (okBig && okTiny) {
        std::error_code ec1, ec2;
        const auto big = fs::file_size(fs::u8path(bigPath), ec1);
        const auto tiny = fs::file_size(fs::u8path(tinyPath), ec2);
        check(!ec1 && !ec2 && tiny < big, "Small writes a smaller file than High");
        check(std::string(ui.status()).find(T(qwQualityLabel(QW_QUAL_SMALL))) != std::string::npos,
              "and the status line says which preset wrote it");
        fs::remove(fs::u8path(bigPath), ec1);
        fs::remove(fs::u8path(tinyPath), ec2);
    }
    ui.setQuality(QW_QUAL_HIGH);

    // Refine: the button cycles, the label follows, and the file it writes is the trimmed page.
    check(ui.refine() == QW_REFINE_OFF, "refine starts off");
    ui.cycleRefine();
    check(ui.refine() == QW_REFINE_STRAIGHTEN, "one press is straighten");
    check(std::string(ui.refineLabel()).find(T(qwRefineLabel(QW_REFINE_STRAIGHTEN))) != std::string::npos,
          "and the label says so");
    ui.cycleRefine();
    check(ui.refine() == QW_REFINE_STRAIGHTEN_TRIM, "two presses add the trim");
    ui.cycleRefine();
    check(ui.refine() == QW_REFINE_OFF, "three come back around to off");
    check(ui.pdfSize() == QW_PDF_A4, "the PDF sheet defaults to A4");

    std::string pdf, e3;
    const bool wrotePdf = ui.savePdf(pdf, e3);
    check(wrotePdf, "a PDF is written");
    if (wrotePdf) {
        check(fs::exists(fs::u8path(pdf)), "the PDF file is there");
        check(pdf.size() > 4 && pdf.substr(pdf.size() - 4) == ".pdf", "and it is named as a PDF");
        const std::string head = readAllBytes(pdf);
        check(head.rfind("%PDF", 0) == 0, "and it starts with a PDF header");
        std::error_code ec;
        fs::remove(fs::u8path(pdf), ec);
    }
    ui.setEnhance(QW_ENH_OFF);
}


// The pages of the PDF are a list the user can edit: drop the page that went wrong, move one
// where it belongs, put back what was dropped. The files on disk are never touched.
// Eight handles in the model: a bend point sits on its edge's midpoint, a drag on it moves
// that edge only, arrow keys nudge it, and undo takes the bend back.
static void meshPass(const char* sample) {
    freshLedger();
    printf("\n-- eight handles --\n");
    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.loadFile(sample, err), "sample loads with the mesh available");
    check(ui.pointCount() == 4, "four corners after detection");
    check(!ui.anyMidMoved(), "detection leaves the four edges straight");
    check(QwUi::handleCountTotal() == 8, "eight handles in total");

    // each bend point starts exactly on the midpoint of its own edge
    bool onMid = true;
    for (int e = 0; e < 4; ++e) {
        const QwPt a = ui.pointAt(e), b = ui.pointAt((e + 1) % 4);
        const QwPt m = ui.handleAt(4 + e);
        onMid = onMid && std::fabs(m.x - 0.5f * (a.x + b.x)) < 0.01f &&
                std::fabs(m.y - 0.5f * (a.y + b.y)) < 0.01f;
    }
    check(onMid, "every bend point starts on the middle of its edge");

    // a press on the bend point selects it, and that is where a drag would start
    const QwPt topMid = ui.handleAt(4);
    float sx = 0, sy = 0;
    ui.imgToScreen(topMid.x, topMid.y, sx, sy);
    ui.mouseDown(sx, sy, false, false);
    check(ui.selection() == 4, "a press on the top bend point selects it");

    // drag it up by 40 screen points: the model follows the pointer, in image pixels
    float zeroX = 0, zeroY = 0, oneY = 0;
    ui.imgToScreen(0.f, 0.f, zeroX, zeroY);
    ui.imgToScreen(0.f, 100.f, zeroX, oneY);
    const float scale = (oneY - zeroY) / 100.f;
    ui.mouseDrag(sx, sy - 40.f, false);
    ui.mouseUp(sx, sy - 40.f);
    check(ui.midMoved(0), "the top edge is bent");
    check(!ui.midMoved(1) && !ui.midMoved(2) && !ui.midMoved(3), "the other edges stay straight");
    check(std::fabs(ui.handleAt(4).y - (topMid.y - 40.f / scale)) < 1.0f,
          "it landed where the pointer went");

    // the corners keep their own alignment: moving one drags its two bend points along
    const QwPt before = ui.handleAt(4);
    ui.setHandle(0, ui.pointAt(0).x + 10.f, ui.pointAt(0).y);
    check(std::fabs(ui.handleAt(4).y - before.y) < 0.6f, "a corner move keeps the bend on its edge");

    // arrow keys nudge the selected handle by a pixel
    const float y0 = ui.handleAt(4).y;
    ui.key(QW_KEY_UP, false);
    check(std::fabs(ui.handleAt(4).y - (y0 - 1.f)) < 0.01f, "an arrow key nudges the bend point");

    // the export still runs with bent edges, and it is a real file
    std::string out, e2;
    const bool warped = ui.applyWarp(out, e2);
    check(warped, "a bent edge still exports");
    if (warped) {
        std::error_code ec;
        check(fs::exists(fs::u8path(out)), "and the file is on disk");
        fs::remove(fs::u8path(out), ec);
    }

    // M straightens every edge, and undo brings the bend back
    ui.key(QW_KEY_M, false);
    check(!ui.anyMidMoved(), "M puts all four edges back");
    check(ui.undo(), "undo still has the bent set");
    check(ui.midMoved(0), "and the bend is back");

    // every bend point is somewhere in the image, not stuck at the origin
    bool placed = true;
    for (int e = 0; e < 4; ++e)
        placed = placed && (ui.handleAt(4 + e).x != 0.f || ui.handleAt(4 + e).y != 0.f);
    check(placed, "all four bend points sit somewhere in the image");
}

static void pagePass(const char* sample) {
    freshLedger();
    printf("\n-- pages before the PDF --\n");
    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.loadFile(sample, err), "sample loads");
    ui.setEnhance(QW_ENH_OFF);
    ui.setRefine(QW_REFINE_OFF);

    std::string path, e;
    for (int i = 0; i < 3; ++i) check(ui.applyWarp(path, e), "a page is written");
    check(ui.pageCount() == 3, "three pages are in the list");
    check(ui.removedPageCount() == 0, "and nothing has been taken out");

    // what the list says is what the PDF gets
    auto pdfPages = [](const std::string& file) {
        const std::string all = readAllBytes(file);
        const size_t at = all.find("/Count ");
        if (at == std::string::npos) return -1;
        return atoi(all.c_str() + at + 7);
    };

    std::string pdf, e2;
    check(ui.savePdf(pdf, e2), "a three-page PDF is written");
    check(pdfPages(pdf) == 3, "and it really holds three pages");
    { std::error_code ec; fs::remove(fs::u8path(pdf), ec); }

    const std::string first = *ui.pageAt(0);
    const std::string second = *ui.pageAt(1);
    const std::string third = *ui.pageAt(2);

    check(ui.removePage(1), "the second page is dropped from the PDF");
    check(ui.pageCount() == 2 && *ui.pageAt(1) == third, "the third page moves up into its place");
    check(ui.removedPageCount() == 1, "and it is remembered as removed");
    check(fs::exists(fs::u8path(second)), "the file it came from is still on disk");
    check(ui.savePdf(pdf, e2) && pdfPages(pdf) == 2, "the next PDF has two pages");
    { std::error_code ec; fs::remove(fs::u8path(pdf), ec); }

    ui.restorePages();
    check(ui.pageCount() == 3, "putting them back restores the count");
    check(*ui.pageAt(0) == first && *ui.pageAt(1) == second && *ui.pageAt(2) == third,
          "and the order it was taken from");

    check(ui.movePage(2, 0), "the last page is moved to the front");
    check(*ui.pageAt(0) == third && *ui.pageAt(1) == first && *ui.pageAt(2) == second,
          "everything else shifts down");
    check(ui.savePdf(pdf, e2) && pdfPages(pdf) == 3, "three pages again, in the new order");
    { std::error_code ec; fs::remove(fs::u8path(pdf), ec); }

    check(!ui.movePage(0, 0), "moving a page onto itself is not a change");
    check(!ui.removePage(9), "and removing a page that is not there fails quietly");
    check(!ui.removePage(-1), "on either side of the list");

    for (const auto& p : {first, second, third}) {
        std::error_code ec;
        fs::remove(fs::u8path(p), ec);
    }
}

// The page keys: Windows and Linux have no page list to click in, so each row is asked for the
// page its own save produced, and Alt + arrow / Delete / Z are what moves, drops and restores it.
static void pageKeyPass(const char* sample) {
    freshLedger();
    printf("\n-- page keys --\n");
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) /
                         ("qw_page_keys_" + std::to_string((long long)std::time(nullptr)));
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    std::vector<std::string> inputs;
    for (int i = 0; i < 3; ++i) {
        const fs::path p = dir / ("src" + std::to_string(i) + ".png");
        fs::copy_file(fs::u8path(sample), p, fs::copy_options::overwrite_existing, ec);
        inputs.push_back(p.u8string());
    }

    QwUi ui;
    ui.resize(1240, 840);
    ui.setEnhance(QW_ENH_OFF);
    ui.setRefine(QW_REFINE_OFF);
    std::string err, path, e;
    check(ui.openList(inputs, err), "three images open as one batch");
    for (int i = 0; i < 3; ++i) {
        check(ui.selectIndex(i, err), "row by row");
        check(ui.applyWarp(path, e), "and each row writes its own page");
    }
    check(ui.pageCount() == 3, "three pages came out of it");
    check(ui.pageOfRow(0) == 0 && ui.pageOfRow(1) == 1 && ui.pageOfRow(2) == 2,
          "each row knows which page it made");
    check(ui.pageOfRow(-1) == -1 && ui.pageOfRow(9) == -1, "and a row that is not there knows none");

    // The batch list says which page a finished row took, so a moved page can be found again.
    auto rowSays = [&ui](int page) {
        std::vector<QwCmd> cmds;
        ui.build(cmds);
        char want[96];
        snprintf(want, sizeof want, T("done · p.%d"), page);
        for (const auto& c : cmds)
            if (c.kind == QW_TEXT && c.text.find(want) != std::string::npos) return true;
        return false;
    };
    check(rowSays(3), "a finished row says which page it takes in the PDF");

    // Alt+↑ on the last row: the page follows that row, the order changes
    ui.selectIndex(2, err);
    check(ui.selectedPage() == 2, "the selected row is page three");
    const std::string p0 = *ui.pageAt(0), p1 = *ui.pageAt(1), p2 = *ui.pageAt(2);
    ui.key(QW_KEY_PAGE_UP, false);
    check(*ui.pageAt(0) == p0 && *ui.pageAt(1) == p2 && *ui.pageAt(2) == p1,
          "Alt+Up moves that page one place up");
    check(ui.pageOfRow(2) == 1, "and the row still knows which page is its own");
    check(rowSays(2) && rowSays(3), "the list numbers follow the move");

    // Alt+↓ walks it back down, and stops at the end instead of wrapping
    ui.key(QW_KEY_PAGE_DOWN, false);
    check(*ui.pageAt(2) == p2 && ui.pageOfRow(2) == 2, "Alt+Down moves it back down");
    ui.key(QW_KEY_PAGE_DOWN, false);
    check(ui.pageOfRow(2) == 2, "at the last page a further Alt+Down changes nothing");
    check(std::string(ui.status()) == T("That page is already last"), "and says so");

    ui.selectIndex(0, err);
    ui.key(QW_KEY_PAGE_UP, false);
    check(ui.pageOfRow(0) == 0, "at the first page Alt+Up changes nothing either");
    check(std::string(ui.status()) == T("That page is already first"), "and says so");

    // Alt+Delete takes the row's page out of the PDF, Alt+Z puts it back where it was
    const std::string own = *ui.pageAt(0);
    ui.key(QW_KEY_PAGE_OUT, false);
    check(ui.pageCount() == 2 && ui.removedPageCount() == 1, "Alt+Delete drops it from the PDF");
    check(ui.pageOfRow(0) == -1, "and the row is no longer in it");
    check(fs::exists(fs::u8path(own)), "the file it came from is still on disk");
    ui.key(QW_KEY_PAGE_OUT, false);
    check(ui.pageCount() == 2 && std::string(ui.status()) == T("That row is not in this PDF"),
          "pressing it again on the same row says the row is not in the PDF");
    ui.key(QW_KEY_PAGES_BACK, false);
    check(ui.pageCount() == 3 && *ui.pageAt(0) == own, "Alt+Z puts it back in its old place");
    ui.key(QW_KEY_PAGES_BACK, false);
    check(std::string(ui.status()) == T("No pages to bring back"), "with nothing left to restore");

    for (const auto& p : {p0, p1, p2}) {
        std::error_code ec2;
        fs::remove(fs::u8path(p), ec2);
    }
    fs::remove_all(dir, ec);
}

// The corners a page was left with come back with it, and are dropped when the picture changed.
static void cropPass(const char* sample) {
    printf("\n-- remembering corners --\n");
    std::error_code ec;
    const std::string src = scratchPath("crop_remember.jpg");
    fs::copy_file(fs::u8path(sample), fs::u8path(src), fs::copy_options::overwrite_existing, ec);
    check(!ec, "sample copied into a scratch file");

    // a first visit: detection runs, nothing is remembered yet
    {
        QwUi ui;
        ui.resize(1240, 840);
        std::string err;
        check(ui.loadFile(src.c_str(), err), "first visit loads");
        const bool quiet =
            std::string(ui.status()).find(T("Corners from last time (I detects again)")) == std::string::npos;
        check(quiet, "no remembered corners on the first visit");

        // place a quad that detection would not have found
        ui.key(QW_KEY_R, false);
        const float pts[4][2] = {{320, 260}, {690, 230}, {720, 690}, {300, 700}};
        for (auto& p : pts) {
            ui.mouseDown(p[0], p[1], false, false);
            ui.mouseUp(p[0], p[1]);
        }
        check(ui.pointCount() == 4, "four clicks land");
        std::string saved;
        std::string e2;
        check(ui.applyWarp(saved, e2), "the first visit saves");
        std::error_code ec2;
        if (!saved.empty()) fs::remove(fs::u8path(saved), ec2);

        QwCropRecord rec;
        check(qwProgressCrop(src, &rec), "the corners went into the ledger");
        check(rec.imgW > 0 && rec.imgH > 0, "the record carries the image size");
        check(rec.mtime == qwFileStamp(src), "and the modification time");
    }

    // a second visit: the corners come back, and they are the ones just placed
    QwCropRecord rec;
    check(qwProgressCrop(src, &rec), "the record is still there");
    {
        QwUi ui;
        ui.resize(1240, 840);
        std::string err;
        check(ui.loadFile(src.c_str(), err), "second visit loads");
        const bool said =
            std::string(ui.status()).find(T("Corners from last time (I detects again)")) != std::string::npos;
        check(said, "the status line says where the corners came from");
        check(ui.pointCount() == 4, "four corners come back");
        bool same = true;
        for (size_t i = 0; i < ui.pointCount() && i < 4; i++) {
            const QwPt p = ui.pointAt((int)i);
            const float x = p.x, y = p.y;
            if (std::fabs(x - rec.pts[i * 2]) > 0.5f || std::fabs(y - rec.pts[i * 2 + 1]) > 0.5f)
                same = false;
        }
        check(same, "they are exactly the remembered ones");
    }

    // the file changed underneath: those corners belong to a different picture now
    {
        std::error_code te;
        const auto t = fs::last_write_time(fs::u8path(src), te) + std::chrono::seconds(5);
        if (!te) fs::last_write_time(fs::u8path(src), t, te);
        QwUi ui;
        ui.resize(1240, 840);
        std::string err;
        check(ui.loadFile(src.c_str(), err), "changed file loads");
        const bool quiet =
            std::string(ui.status()).find(T("Corners from last time (I detects again)")) == std::string::npos;
        check(quiet, "corners are dropped when the file changed");
        check(ui.pointCount() == 4, "so detection ran again");
    }
    fs::remove(fs::u8path(src), ec);
}

// Save As: the path decides the name and the format, and says no to what cannot be written.
static void saveAsPass(const char* sample) {
    printf("\n-- save as --\n");
    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.loadFile(sample, err), "sample loads for save as");

    std::string e1;
    check(!ui.saveAs(scratchPath("qw_sa.xyz"), e1), "an unknown extension is refused");
    check(!e1.empty(), "and the refusal has a reason");

    const std::string png = scratchPath("qw_sa.png");
    std::string e2;
    check(ui.saveAs(png, e2), "a .png target is written");
    if (!e2.empty()) printf("     error: %s\n", e2.c_str());
    check(!readAllBytes(png).empty(), "the .png has bytes in it");
    Img back = loadImageFile(png.c_str());
    check(back.ok() && back.c == 3, "the .png reads back as colour");
    const bool named = std::string(ui.status()).find("qw_sa.png") != std::string::npos;
    check(named, "the status line names the file just written");

    const std::string jpg = scratchPath("qw_sa.jpg");
    std::string e3;
    check(ui.saveAs(jpg, e3), "a .jpg target is written");
    check(qwFormatFromPath(jpg.c_str()) == QW_FMT_JPEG, "the extension picks the format");

    const std::string pdf = scratchPath("qw_sa.pdf");
    std::string e4;
    check(ui.saveAs(pdf, e4), "a .pdf target is written as a one-page PDF");
    if (!e4.empty()) printf("     error: %s\n", e4.c_str());
    const std::string bytes = readAllBytes(pdf);
    check(bytes.rfind("%PDF-", 0) == 0 && bytes.size() > 2000, "it starts like a PDF and has pages");

    std::error_code ec;
    for (const auto& p : {png, jpg, pdf}) fs::remove(fs::u8path(p), ec);
}

// One TIFF for the whole page list, and the same list the PDF is built from.
static void tiffPass(const char* sample) {
    printf("\n-- pages as one TIFF --\n");
    freshLedger();
    std::error_code ec;
    const fs::path dir = fs::u8path(scratchPath("qw_tiff_dir"));
    fs::create_directories(dir, ec);
    const fs::path a = dir / "t1.jpg", b = dir / "t2.jpg";
    for (const auto& f : {a, b}) {
        fs::copy_file(fs::u8path(sample), f, fs::copy_options::overwrite_existing, ec);
        check(!ec, "sample copied for the TIFF pass");
    }

    // How many pages does a chain of IFDs hold? The only honest way to check a container. Both
    // byte orders, because our writer is little-endian and the platform's own TIFF is not
    // required to be -- and it may add a thumbnail IFD, which still counts as a page here.
    auto pageCount = [](const std::string& bytes) {
        if (bytes.size() < 8) return -1;
        const bool le = bytes[0] == 'I' && bytes[1] == 'I';
        const bool be = bytes[0] == 'M' && bytes[1] == 'M';
        if (!le && !be) return -1;
        if (le ? (bytes[2] | (bytes[3] << 8)) != 42 : (bytes[3] | (bytes[2] << 8)) != 42) return -1;
        auto u16 = [&](size_t at) {
            const int a = (unsigned char)bytes[at], b = (unsigned char)bytes[at + 1];
            return le ? (a | (b << 8)) : (b | (a << 8));
        };
        auto u32 = [&](size_t at) {
            const long long a = (unsigned char)bytes[at], b = (unsigned char)bytes[at + 1];
            const long long c = (unsigned char)bytes[at + 2], d = (unsigned char)bytes[at + 3];
            return le ? (a | (b << 8) | (c << 16) | (d << 24)) : (d | (c << 8) | (b << 16) | (a << 24));
        };
        long long ifd = u32(4);
        int n = 0;
        while (ifd > 0 && ifd + 2 < (long long)bytes.size() && n < 100) {
            const int entries = u16((size_t)ifd);
            if (entries <= 0 || entries > 1000) break;
            ifd = u32((size_t)ifd + 2 + (size_t)entries * 12);
            n++;
        }
        return n;
    };

    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.openList({a.u8string(), b.u8string()}, err), "two pages open for the TIFF pass");
    std::string r1, r2, e;
    check(ui.applyWarp(r1, e) && ui.applyWarp(r2, e), "both pages are saved");

    std::string tif, terr;
    check(ui.saveTiff(tif, terr), "the page list is written as one TIFF");
    if (!terr.empty()) printf("     error: %s\n", terr.c_str());
    check(tif.size() > 4 && tif.substr(tif.size() - 4) == ".tif", "the name ends in .tif");
    const std::string bytes = readAllBytes(tif);
    check(pageCount(bytes) == 2, "and it holds exactly the two pages");
    check(std::string(ui.status()).find("TIFF") != std::string::npos, "the status line says TIFF");

    // taking a page out of the list takes it out of the TIFF too: one list, one truth
    check(ui.removePage(0), "a page is dropped");
    std::string tif2, terr2;
    check(ui.saveTiff(tif2, terr2), "the shorter list is written again");
    check(tif2 != tif, "under its own name, not over the first one");
    check(pageCount(readAllBytes(tif2)) == 1, "and the new file holds one page");
    check(pageCount(readAllBytes(tif)) == 2, "the first file was left alone");

    // a single-page Save As to .tif is a TIFF, not a PNG wearing a .tif name
    ui.restorePages();
    const std::string one = scratchPath("qw_one.tif");
    std::string e2;
    check(ui.saveAs(one, e2), "Save As writes a .tif");
    // Save As goes through our own writer, so the layout is the one the tests above pinned down:
    // a header, one IFD, no thumbnail for a reader to mistake for the page.
    const std::string oneBytes = readAllBytes(one);
    check(pageCount(oneBytes) == 1, "one page, and it is really a TIFF");
    Img backOne = loadImageFile(one.c_str());
    // the width of the page, not of a thumbnail: compare against the page in the multi-page file
    // rather than a literal, because the warped width is allowed to round a pixel differently
    // between compilers (it did, on the macOS CI runner)
    Img pageOne;
    int pagesOne = 0;
    const bool pageOk = qwReadTiffPage(tif.c_str(), 0, pageOne, &pagesOne);
    check(backOne.ok() && pageOk && backOne.w == pageOne.w && pageOne.w > 200,
          "which reads back at the width of the page");

    for (const auto& p : {r1, r2, tif, tif2, one, a.u8string(), b.u8string()}) fs::remove(fs::u8path(p), ec);
    fs::remove(dir, ec);
}

// The job that survives closing the app: order, removals and the settings come back tomorrow.
// Paper, quality and resolution follow the folder: set them once there and the next open brings
// them back, while a different folder keeps its own.
// The two deliberate moves through a batch: step past the rows already done, and put every row
// back in the queue.
static void redoPass(const char* sample) {
    printf("\n-- redo all, skip the finished --\n");
    freshLedger();
    std::error_code ec;
    fs::remove(fs::u8path(qwJobPath()), ec);
    const fs::path dir = fs::u8path(scratchPath("qw_redo_dir"));
    // a clean slate: a result left over from an earlier run would be read as "already done", which
    // is the very behaviour this pass is about
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    const fs::path a = dir / "r1.jpg", b = dir / "r2.jpg", c = dir / "r3.jpg";
    for (const auto& f : {a, b, c})
        fs::copy_file(fs::u8path(sample), f, fs::copy_options::overwrite_existing, ec);
    const std::string sa = a.u8string(), sb = b.u8string(), sc = c.u8string();
    std::string ra, rb, e;

    QwUi ui;
    ui.resize(1240, 840);
    check(ui.openList({sa, sb, sc}, e), "three images open as a batch");
    check(ui.applyWarp(ra, e), "the first is saved");
    check(ui.applyWarp(rb, e), "the second is saved");
    check(ui.listDone(0) && ui.listDone(1) && !ui.listDone(2), "two rows are ticked, the third is not");
    check(ui.listSel() == 2, "and the cursor moved on to it");

    check(ui.selectIndex(0, e), "back to the first row");
    ui.key(QW_KEY_SKIP_DONE, false);
    check(ui.listSel() == 2, "skipping the finished lands on the first row still to do");
    check(std::string(ui.status()).find("Skipped") != std::string::npos ||
              std::string(ui.status()).find("跳过") != std::string::npos,
          "and says how many it went over");
    ui.key(QW_KEY_SKIP_DONE, false);
    check(ui.listSel() == 2, "with nothing left to skip it stays put");
    check(std::string(ui.status()).find("No finished") != std::string::npos ||
              std::string(ui.status()).find("没有已经") != std::string::npos,
          "and says so instead of jumping somewhere");

    // Redo all: ticks gone, pages gone, job gone, back to row one -- and the files stay put.
    check(ui.pageCount() == 2, "two pages are in the list before the redo");
    ui.key(QW_KEY_REDO_ALL, false);
    check(ui.pageCount() == 0, "the page list is empty again");
    check(!ui.listDone(0) && !ui.listDone(1) && !ui.listDone(2), "no row is ticked any more");
    check(ui.listSel() == 0, "and the cursor is back on the first one");
    check(!fs::exists(fs::u8path(qwJobPath()), ec), "the job file is gone with it");
    check(fs::exists(fs::u8path(ra), ec), "the result that was already written is still on disk");
    check(std::string(ui.status()).find("to do again") != std::string::npos ||
              std::string(ui.status()).find("重做") != std::string::npos,
          "the status line says every image is to do again");

    // Reopening the folder does not bring the ticks back: the ledger carries a tombstone, so the
    // result files sitting next to the sources are not mistaken for work already done.
    {
        QwUi again;
        again.resize(1240, 840);
        check(again.openList({sa, sb, sc}, e), "the folder opens again");
        check(!again.listDone(0) && !again.listDone(1) && !again.listDone(2),
              "and nothing comes back ticked");
        check(again.listSel() == 0, "so it starts at the first image, not the second");
        check(again.pageCount() == 0, "with no pages in the PDF either");
    }

    // Saving again ticks the row once more, so a redo is not a one-way door.
    ui.applyWarp(ra, e);
    check(ui.listDone(0), "a re-saved row is ticked again");

    // An empty list refuses both moves instead of doing something odd.
    QwUi fresh;
    fresh.resize(1240, 840);
    std::string ferr;
    check(!fresh.redoAllBatch(ferr) && !ferr.empty(), "redo all with no list says why");
    ferr.clear();
    check(!fresh.skipDone(ferr) && !ferr.empty(), "skip with no list says why");

    fs::remove_all(dir, ec);
    fs::remove(fs::u8path(qwJobPath()), ec);
    fs::remove(fs::u8path(qwProgressFilePath()), ec);
}

static void habitPass(const char* sample) {
    printf("\n-- a folder's habits --\n");
    freshLedger();
    std::error_code ec;
    fs::remove(fs::u8path(qwHabitPath()), ec);
    const fs::path one = fs::u8path(scratchPath("qw_habit_one"));
    const fs::path two = fs::u8path(scratchPath("qw_habit_two"));
    fs::create_directories(one, ec);
    fs::create_directories(two, ec);
    const fs::path a = one / "p1.jpg", b = two / "q1.jpg";
    fs::copy_file(fs::u8path(sample), a, fs::copy_options::overwrite_existing, ec);
    fs::copy_file(fs::u8path(sample), b, fs::copy_options::overwrite_existing, ec);
    const std::string sa = a.u8string(), sb = b.u8string();
    std::string e;

    {
        QwUi ui;
        ui.resize(1240, 840);
        check(ui.loadFile(sa.c_str(), e), "the first folder opens");
        check(ui.pdfSize() != QW_PDF_A4 || ui.quality() != QW_QUAL_SMALL || ui.dpi() != 200,
              "it starts from whatever the app had");
        ui.setPdfSize(QW_PDF_A4);
        ui.setQuality(QW_QUAL_SMALL);
        ui.setDpi(200);
        check(fs::exists(fs::u8path(qwHabitPath()), ec), "the three are written next to the ledger");
    }

    // Same folder, new session: the three come back without a trip to the menu.
    {
        QwUi ui;
        ui.resize(1240, 840);
        ui.setPdfSize(QW_PDF_FIT);
        ui.setQuality(QW_QUAL_HIGH);
        ui.setDpi(600);
        check(ui.loadFile(sa.c_str(), e), "the folder opens again");
        check(ui.pdfSize() == QW_PDF_A4, "the paper comes back as A4");
        check(ui.quality() == QW_QUAL_SMALL, "the quality comes back as it was left");
        check(ui.dpi() == 200, "and the resolution too");
        check(std::string(ui.status()).find("folder") != std::string::npos ||
                  std::string(ui.status()).find("文件夹") != std::string::npos,
              "the status line says where the three came from");

        // Another folder is unaffected: habits are per folder, not global.
        // A folder nobody has taught is left alone: no habit, no surprise change.
        check(ui.loadFile(sb.c_str(), e), "a second folder opens");
        check(ui.dpi() == 200 && ui.quality() == QW_QUAL_SMALL && ui.pdfSize() == QW_PDF_A4,
              "a folder nobody has taught leaves the three as they are");

        // Taught, it remembers its own, and the two do not leak into each other.
        ui.setPdfSize(QW_PDF_FIT);
        ui.setQuality(QW_QUAL_HIGH);
        ui.setDpi(600);
    }

    // Coming back to either folder brings back that folder's own three.
    {
        QwUi ui;
        ui.resize(1240, 840);
        check(ui.loadFile(sb.c_str(), e), "the second folder opens first");
        check(ui.dpi() == 600 && ui.quality() == QW_QUAL_HIGH && ui.pdfSize() == QW_PDF_FIT,
              "and now it comes back with its own three");
        check(ui.loadFile(sa.c_str(), e), "then the first one again");
        check(ui.pdfSize() == QW_PDF_A4 && ui.quality() == QW_QUAL_SMALL && ui.dpi() == 200,
              "the first folder still keeps its own three");
    }

    // A batch opened from the same folder arrives with the folder's three as well.
    {
        QwUi ui;
        ui.resize(1240, 840);
        ui.setDpi(600);
        ui.setQuality(QW_QUAL_HIGH);
        ui.setPdfSize(QW_PDF_FIT);
        const std::string s2 = (one / "p2.jpg").u8string();
        fs::copy_file(fs::u8path(sample), fs::u8path(s2), fs::copy_options::overwrite_existing, ec);
        check(ui.openList({sa, s2}, e), "the folder opens as a batch");
        check(ui.dpi() == 200 && ui.quality() == QW_QUAL_SMALL && ui.pdfSize() == QW_PDF_A4,
              "and the batch inherits the folder's three");
        fs::remove(fs::u8path(s2), ec);
    }

    fs::remove(fs::u8path(sa), ec);
    fs::remove(fs::u8path(sb), ec);
    fs::remove(one, ec);
    fs::remove(two, ec);
    fs::remove(fs::u8path(qwHabitPath()), ec);
    // the three are preferences as well as habits; the passes after this one want the defaults
    qwPrefRemove("pdfsize");
    qwPrefRemove("quality");
    qwPrefRemove("dpi");
    qwPrefFlush();
}

static void jobPass(const char* sample) {
    printf("\n-- continuing a job --\n");
    freshLedger();
    std::error_code ec;
    const fs::path dir = fs::u8path(scratchPath("qw_job_dir"));
    fs::create_directories(dir, ec);
    const fs::path a = dir / "a.jpg", b = dir / "b.jpg", c = dir / "c.jpg";
    for (const auto& f : {a, b, c}) {
        fs::copy_file(fs::u8path(sample), f, fs::copy_options::overwrite_existing, ec);
        check(!ec, "sample copied into the job folder");
    }
    const std::string sa = a.u8string(), sb = b.u8string(), sc = c.u8string();

    std::string ra, rb, rc, e;
    int pages = 0;
    {
        QwUi ui;
        ui.resize(1240, 840);
        check(ui.openList({sa, sb, sc}, e), "the job folder opens as a batch");
        pages = ui.pageCount();
        check(pages == 0, "a fresh folder starts with no pages");
        check(ui.applyWarp(ra, e), "first page saved");
        check(ui.applyWarp(rb, e), "second page saved");
        check(ui.applyWarp(rc, e), "third page saved");
        check(ui.pageCount() == 3, "three pages in the PDF");
        check(ui.movePage(0, 2), "the first page goes to the end");
        check(ui.removePage(0), "one page is taken out of the PDF");
        check(ui.pageCount() == 2 && ui.removedPageCount() == 1, "the list is two pages plus one out");
        std::error_code jec;
        check(fs::exists(fs::u8path(qwJobPath()), jec), "the job is written next to the ledger");
        check(ui.hasJobFor(dir.u8string()), "and it knows which folder it belongs to");
    }

    // Closing the app and opening the same folder again: same pages, same order, same removals.
    {
        QwUi ui;
        ui.resize(1240, 840);
        check(ui.openList({sa, sb, sc}, e), "the folder opens again");
        check(ui.pageCount() == 2, "the job came back with its two pages");
        check(ui.pageAt(0) && *ui.pageAt(0) == rc, "in the order it was left: the moved page first");
        check(ui.pageAt(1) && *ui.pageAt(1) == ra, "then the one that stayed behind it");
        check(ui.removedPageCount() == 1, "what was taken out is still on the bench");
        check(std::string(ui.status()).find("Continued") != std::string::npos ||
                  std::string(ui.status()).find("接着") != std::string::npos,
              "and the status line says it continued");
        ui.restorePages();
        check(ui.pageCount() == 3, "putting it back gives the whole job again");
        check(ui.pageAt(0) && *ui.pageAt(0) == rb, "the restored page lands where it came from");
    }

    // A result that is gone from disk drops out of the job; the rest of it stays.
    fs::remove(fs::u8path(rc), ec);
    {
        QwUi ui;
        ui.resize(1240, 840);
        check(ui.openList({sa, sb, sc}, e), "the folder opens with one result deleted");
        check(ui.pageCount() == 2, "only the page that vanished is gone");
        check(ui.pageAt(0) && *ui.pageAt(0) == rb, "and the order of the rest holds");
        check(ui.pageAt(1) && *ui.pageAt(1) == ra, "the last page is still last");
    }

    // A different folder has a different job.
    {
        const fs::path other = fs::u8path(scratchPath("qw_job_other"));
        fs::create_directories(other, ec);
        const fs::path d = other / "d.jpg", e2 = other / "e.jpg";
        for (const auto& f : {d, e2}) fs::copy_file(fs::u8path(sample), f, fs::copy_options::overwrite_existing, ec);
        QwUi ui;
        ui.resize(1240, 840);
        check(ui.openList({d.u8string(), e2.u8string()}, e), "another folder opens");
        check(ui.pageCount() == 0, "and does not inherit pages from the first one");
        check(!ui.hasJobFor(other.u8string()), "no job there yet");
        ui.newTask();
        std::error_code nec;
        check(!fs::exists(fs::u8path(qwJobPath()), nec), "a new task clears the job file");
        for (const auto& f : {d, e2}) fs::remove(f, ec);
        fs::remove(other, ec);
    }

    for (const auto& p : {ra, rb, rc, sa, sb, sc}) fs::remove(fs::u8path(p), ec);
    fs::remove(dir, ec);
}

// Taking a save back, and putting it back: one key both ways, and nothing is ever deleted.
static void undoSavePass(const char* sample) {
    printf("\n-- taking a save back --\n");
    freshLedger();
    std::error_code ec;
    const std::string src = scratchPath("undo_save.jpg");
    fs::copy_file(fs::u8path(sample), fs::u8path(src), fs::copy_options::overwrite_existing, ec);
    check(!ec, "sample copied for the undo pass");

    QwUi ui;
    ui.resize(1240, 840);
    std::string err;
    check(ui.loadFile(src.c_str(), err), "undo pass loads");
    std::string saved;
    std::string e2;
    check(ui.applyWarp(saved, e2), "a page is saved");
    check(fs::exists(fs::u8path(saved)), "the result is on disk");
    check(qwProgressDone(src), "and the ledger calls it done");
    const int pages = ui.pageCount();
    check(pages >= 1, "it joined this PDF");

    check(ui.canUndoSave(), "there is a save to take back");
    std::string e3;
    check(ui.undoSave(e3), "taking it back works");
    check(!fs::exists(fs::u8path(saved)), "the result name is free again");
    check(fs::exists(fs::u8path(saved + ".undone")), "the bytes were moved aside, not deleted");
    check(ui.pageCount() == pages - 1, "the page left this PDF");
    check(!qwProgressDone(src), "the row is not done any more");
    check(!ui.canUndoSave() && ui.canRedoSave(), "the same key now leads back");

    std::string e4;
    check(ui.redoSave(e4), "putting it back works");
    check(fs::exists(fs::u8path(saved)) && !fs::exists(fs::u8path(saved + ".undone")),
          "the file is where it was and the aside copy is gone");
    check(ui.pageCount() == pages, "the page is back in this PDF");
    check(qwProgressDone(src), "and the ledger says done again");

    // one generation only: saving again replaces what an earlier undo moved aside
    std::string e5;
    check(ui.undoSave(e5), "taken back a second time");
    check(fs::exists(fs::u8path(saved + ".undone")), "the aside copy is there again");
    std::string saved2;
    std::string e6;
    check(ui.applyWarp(saved2, e6), "saved again while an aside copy exists");
    check(!fs::exists(fs::u8path(saved + ".undone")),
          "the older aside copy is replaced, not piled up");
    check(fs::exists(fs::u8path(saved2)), "the new result is on disk");

    ui.newTask();
    check(!ui.canUndoSave() && !ui.canRedoSave(), "a new task forgets the history");
    for (const auto& p : {src, saved, saved2, saved + ".undone"}) fs::remove(fs::u8path(p), ec);
}

int main(int argc, char** argv) {
    // keep the test off the real settings file
    {
        std::error_code tec;
        fs::path base = fs::temp_directory_path(tec);
        if (tec || base.empty()) base = ".";
        const fs::path scratch = base / "qw_ui_test_settings";
        fs::create_directories(scratch, tec);
        const std::string cfg = scratch.string();
#ifdef _WIN32
        _putenv_s("QW_CONFIG_DIR", cfg.c_str());
#else
        setenv("QW_CONFIG_DIR", cfg.c_str(), 1);
#endif
    }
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
    batchPass(sample);

    snapPass();
    fightPass();
    magnetPass();
    chromePass(sample);
    exportPass(sample);
    pagePass(sample);
    pageKeyPass(sample);
    cropPass(sample);
    saveAsPass(sample);
    undoSavePass(sample);
    jobPass(sample);
    redoPass(sample);
    habitPass(sample);
    tiffPass(sample);
    meshPass(sample);

    printf("\n%s\n", gFails == 0 ? "UI model tests passed" : "some checks failed");
    undoPass(argv[1]);
    loupePass(argv[1]);
    return gFails == 0 ? 0 : 1;
}
