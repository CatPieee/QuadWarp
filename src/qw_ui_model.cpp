// QuadWarp -- platform-independent UI model, implementation.
#include "qw_ui_model.h"
#include "qw_io.h"
#include "qw_prefs.h"
#include "qw_job.h"
#include "qw_progress.h"
#include "qw_i18n.h"
#include "qw_theme.h"
#include "qw_enhance.h"
#include "qw_pdf.h"
#include "qw_tiff.h"
#include "qw_refine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

namespace {

// Paths are UTF-8 strings everywhere inside the program. On Windows std::filesystem
// reads narrow strings in the local code page, which corrupts non-ASCII names, so
// every conversion goes through u8path / u8string.
fs::path pathFromUtf8(const std::string& s) { return fs::u8path(s); }
std::string pathToUtf8(const fs::path& p) { return p.u8string(); }

// Palette of the active theme (light/dark, following the system by default).
const QwColors& C() { return qwColors(); }

const float kToolbarH = 46.f;
const float kStatusH  = 28.f;
const double kToastSeconds = 1.6;   // how long a confirmation stays on screen
const double kSnapMarkSeconds = 1.0;  // how long the "snapped here" brackets stay up

double nowSec() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

// "1.9 MB" for the status line: the question after every save is whether it fits in an email.
std::string humanBytes(long long n) {
    char buf[64];
    if (n < 1024) snprintf(buf, sizeof buf, "%lld B", n);
    else if (n < 1024 * 1024) snprintf(buf, sizeof buf, "%.0f KB", n / 1024.0);
    else snprintf(buf, sizeof buf, "%.1f MB", n / (1024.0 * 1024.0));
    return buf;
}

// 0 auto / 1 1:1 / 2 4:3 / 3 3:4 / 4 16:9 / 5 A4 portrait / 6 A4 landscape
const float kRatios[] = {-1.f, 1.f, 4.f / 3.f, 3.f / 4.f, 16.f / 9.f, 210.f / 297.f, 297.f / 210.f};
const char* const kRatioNames[] = {"Auto", "1:1", "4:3", "3:4", "16:9", "A4 portrait", "A4 landscape"};
const int kRatioCount = 7;

}  // namespace

QwUi::QwUi() {
    _ratioIdx = std::min(std::max(qwPrefGetInt("ratio", 0), 0), kRatioCount - 1);
    _snapOn = qwPrefGetInt("snap", 1) != 0;   // the magnet is on until it gets in the way
    _enh = std::min(std::max(qwPrefGetInt("enh", 0), 0), QW_ENH_COUNT - 1);
    _refine = std::min(std::max(qwPrefGetInt("refine", 0), 0), QW_REFINE_COUNT - 1);
    _pdfSize = std::min(std::max(qwPrefGetInt("pdfsize", QW_PDF_A4), 0), QW_PDF_SIZE_COUNT - 1);
    _quality = std::min(std::max(qwPrefGetInt("quality", QW_QUAL_HIGH), 0), QW_QUAL_COUNT - 1);
    const int dpi = qwPrefGetInt("dpi", 300);
    _dpi = (dpi == 150 || dpi == 200 || dpi == 300 || dpi == 400 || dpi == 600) ? dpi : 300;
}

// ---------------------------------------------------------------- basics

// Window title: the file being worked on, the position in a batch, and the app name.
std::string QwUi::title() const {
    std::string name = _outBase;
    if (name.empty()) return std::string("QuadWarp");
    if (_list.size() > 1) {
        char n[64];
        snprintf(n, sizeof n, " (%d/%d)", _listSel + 1, (int)_list.size());
        name += n;
    }
    return name + " — QuadWarp";
}

// What Save would call the file, for a dialog to open with.
std::string QwUi::suggestedName(const char* ext) const {
    const std::string base = _outBase.empty() ? T("Result") : _outBase;
    return base + T("_rectified") + (ext ? ext : ".png");
}

void QwUi::setStatus(std::string s) {
    _status = std::move(s);
    _dirty = true;
}

float QwUi::textW(const char* s, float size) const {
    if (_measure) return _measure(_mctx, s, size);
    // Without a measuring callback, guess: ASCII is half width, everything else full width
    float w = 0;
    for (const unsigned char* p = (const unsigned char*)s; *p; ) {
        if (*p < 0x80) { w += size * 0.56f; p++; }
        else { w += size * 1.0f; p += (*p >= 0xF0) ? 4 : (*p >= 0xE0) ? 3 : 2; }
    }
    return w;
}

void QwUi::resize(int w, int h) {
    _w = std::max(720, w);
    _h = std::max(480, h);
    layout();
    _dirty = true;
}

void QwUi::layout() {
    float panelW = clampf(_w * 0.30f, 260.f, 380.f);
    const float listW = sidebarWidth();
    _rList   = {0, kToolbarH, listW, _h - kToolbarH - kStatusH};
    _rPanel  = {_w - panelW, kToolbarH, panelW, _h - kToolbarH - kStatusH};
    _rCanvas = {listW, kToolbarH, _w - panelW - listW, _h - kToolbarH - kStatusH};

    struct { QwRect* r; const char* label; } btns[] = {
        {&_rOpen, T("Open")}, {&_rPaste, T("Paste")}, {&_rNew, T("New")}, {&_rDetect, T("Detect")},
        {&_rSnap, snapLabel()}, {&_rRefine, refineLabel()}, {&_rEnh, enhanceLabel()},
        {&_rWarp, T("Warp")}, {&_rPdf, T("PDF")},
        {&_rClear, T("Clear")}, {&_rFit, T("Fit")},
    };
    float x = 12, y = 9, hgt = 28;
    for (auto& b : btns) {
        float bw = std::max(46.f, textW(b.label, 12) + 26.f);
        *b.r = {x, y, bw, hgt};
        x += bw + 8;
        // one rule between the file buttons and the tools, so the bar reads in groups
        if (b.r == &_rNew) { _sepX[0] = x + 2; x += 13; }
    }
    // The rules run the full height of the bar: at button height and button-border grey they
    // just read as extra button edges, which is worse than no rule at all.
    _sepY = 0;
    _sepH = kToolbarH;
    char ratioLabel[64];
    snprintf(ratioLabel, sizeof ratioLabel, T("Ratio: %s"), T(kRatioNames[_ratioIdx]));
    float rw = textW(ratioLabel, 12) + 26.f;
    _rRatio = {_w - 12 - rw, y, rw, hgt};

    // Language toggle: shows the language you switch to.
    const char* langLabel = qwOtherLanguageLabel();
    float lw = textW(langLabel, 12) + 22.f;
    _rLang = {_rRatio.x - 8 - lw, y, lw, hgt};

    // Theme toggle: shows the current mode (Auto / Light / Dark).
    const char* themeLabel = T(qwThemeModeName());
    float tw = std::max(46.f, textW(themeLabel, 12) + 22.f);
    _rTheme = {_rLang.x - 8 - tw, y, tw, hgt};
    _sepX[1] = _rTheme.x - 9;      // separates the look-and-feel controls from the tools
}

void QwUi::fitParams(float& scale, float& ox, float& oy) const {
    if (!_src.ok()) { scale = 1; ox = 0; oy = 0; return; }
    float s = std::min(_rCanvas.w / (float)_src.w, _rCanvas.h / (float)_src.h) * 0.96f;
    s *= _zoom;
    scale = s;
    ox = _rCanvas.x + (_rCanvas.w - _src.w * s) * 0.5f + _panX;
    oy = _rCanvas.y + (_rCanvas.h - _src.h * s) * 0.5f + _panY;
}

void QwUi::imgToScreen(float ix, float iy, float& sx, float& sy) const {
    float s, ox, oy;
    fitParams(s, ox, oy);
    sx = ox + ix * s;
    sy = oy + iy * s;
}

void QwUi::screenToImg(float sx, float sy, float& ix, float& iy) const {
    float s, ox, oy;
    fitParams(s, ox, oy);
    if (s <= 0) { ix = iy = 0; return; }
    ix = (sx - ox) / s;
    iy = (sy - oy) / s;
}

int QwUi::hitPoint(float sx, float sy) const {
    float s, ox, oy;
    fitParams(s, ox, oy);
    for (int i = 0; i < (int)_pts.size(); ++i) {
        float px = ox + _pts[i].x * s, py = oy + _pts[i].y * s;
        if (std::hypot(px - sx, py - sy) <= 11.f) return i;
    }
    // Bend points have a smaller grip and are checked second, so a corner sitting on top of
    // one of them still wins the click.
    if (_pts.size() == 4) {
        for (int e = 0; e < 4; ++e) {
            QwPt m;
            midPoint(e, m);
            float px = ox + m.x * s, py = oy + m.y * s;
            if (std::hypot(px - sx, py - sy) <= 8.f) return 4 + e;
        }
    }
    return -1;
}

// ---------------------------------------------------------------- eight handles

void QwUi::midPoint(int edge, QwPt& out) const {
    out = QwPt();
    if (_pts.size() != 4 || edge < 0 || edge > 3) return;
    const QwPt& a = _pts[(size_t)edge];
    const QwPt& b = _pts[(size_t)((edge + 1) % 4)];
    out.x = 0.5f * (a.x + b.x) + _midOff[edge].x;
    out.y = 0.5f * (a.y + b.y) + _midOff[edge].y;
}

QwPt QwUi::handleAt(int i) const {
    if (i < 0 || i >= 8 || _pts.size() != 4) return QwPt();
    if (i < 4) return _pts[(size_t)i];
    QwPt p;
    midPoint(i - 4, p);
    return p;
}

bool QwUi::midMoved(int edge) const {
    return edge >= 0 && edge < 4 && (_midOff[edge].x != 0.f || _midOff[edge].y != 0.f);
}

bool QwUi::anyMidMoved() const {
    for (int e = 0; e < 4; ++e)
        if (midMoved(e)) return true;
    return false;
}

void QwUi::resetMids() {
    for (int e = 0; e < 4; ++e) _midOff[e] = QwPt();
    _dirty = true;
    schedulePreview();
}

bool QwUi::mesh(float q[8], float m[8]) const {
    if (!quad(q)) return false;
    for (int e = 0; e < 4; ++e) {
        QwPt p;
        midPoint(e, p);
        m[e * 2] = p.x;
        m[e * 2 + 1] = p.y;
    }
    return true;
}

void QwUi::setHandle(int i, float ix, float iy) {
    if (_pts.size() != 4 || i < 0 || i >= 8) return;
    QwPt p{ix, iy};
    clampPoint(p);
    if (i < 4) {
        _pts[(size_t)i] = p;
    } else {
        const int edge = i - 4;
        const QwPt& a = _pts[(size_t)edge];
        const QwPt& b = _pts[(size_t)((edge + 1) % 4)];
        const float mx = 0.5f * (a.x + b.x), my = 0.5f * (a.y + b.y);
        _midOff[edge].x = p.x - mx;
        _midOff[edge].y = p.y - my;
    }
    _dirty = true;
    if (_pts.size() == 4) {
        int ow, oh;
        outSize(ow, oh);
        char msg[256];
        snprintf(msg, sizeof msg, T("Four corners ready, output %d × %d. Press Enter or click Warp."),
                 ow, oh);
        setStatus(msg);
    }
    schedulePreview();
}

void QwUi::clampPoint(QwPt& p) const {
    p.x = clampf(p.x, 0.f, (float)std::max(0, _src.w - 1));
    p.y = clampf(p.y, 0.f, (float)std::max(0, _src.h - 1));
}

// ---------------------------------------------------------------- state

bool QwUi::loadFile(const char* pathUtf8, std::string& err) {
    Img img = loadImageFile(pathUtf8);
    if (!img.ok()) { err = T("Cannot read this image (unsupported format or damaged file)"); return false; }
    fs::path p = pathFromUtf8(pathUtf8);
    std::string base = pathToUtf8(p.stem());
    setImage(std::move(img), base.empty() ? T("image") : base, pathUtf8);
    applyHabitFor(pathToUtf8(p.parent_path()));   // a lone file belongs to its folder too
    return true;
}

bool isImageName(const std::string& n) {
    const int fmt = qwFormatFromPath(n.c_str());
    return fmt != QW_FMT_UNKNOWN && qwFormatCanRead(fmt);
}


// ---------------------------------------------------------------- batch list

std::string QwUi::listName(int i) const {
    if (i < 0 || i >= (int)_list.size()) return std::string();
    return pathToUtf8(pathFromUtf8(_list[i]).filename());
}

bool QwUi::listDone(int i) const {
    return i >= 0 && i < (int)_listDone.size() && _listDone[i] != 0;
}

bool QwUi::listThumbReady(int i) const {
    return i >= 0 && i < (int)_thumbs.size() && _thumbs[i].state == 1;
}

void QwUi::clearThumbs() {
    _thumbs.assign(_list.size(), Thumb());
}

// Decode a few missing thumbnails per call, only for rows that are actually on screen.
// The budget is by count rather than by time so a frame never stalls on a big JPEG.
void QwUi::ensureThumbs() {
    if (_thumbs.size() != _list.size()) _thumbs.assign(_list.size(), Thumb());
    const float rowH = listRowH();
    const float top = _rList.y + listHeadH();
    const float viewH = std::max(rowH, _rList.h - listHeadH());
    int made = 0;
    for (int i = 0; i < (int)_list.size() && made < 2; i++) {
        const float y = i * rowH - _listScroll;
        if (y + rowH < 0 || y > viewH) continue;          // off screen
        Thumb& t = _thumbs[i];
        if (t.state != 0) continue;
        Img small = loadImageThumb(_list[i].c_str(), 96);
        if (small.ok()) {
            // square, centre-cropped, so the list can draw it without thinking about
            // aspect ratios; 88 px stands up on a retina screen
            const int side = std::min(small.w, small.h);
            const int ox = (small.w - side) / 2, oy = (small.h - side) / 2;
            Img sq(side, side, small.c);
            for (int y = 0; y < side; y++)
                memcpy(sq.row(y), small.row(y + oy) + (size_t)ox * small.c,
                       (size_t)side * small.c);
            t.img = resizeArea(sq, 88, 88);
            t.state = 1;
        } else t.state = 2;
        made++;
    }
    if (made) _dirty = true;
}

void QwUi::revealRow(int i) {
    const float rowH = listRowH();
    const float head = listHeadH();
    const float top = _rList.y + head;
    const float viewH = std::max(rowH, _rList.h - head - 8.f);
    float y = i * rowH;
    if (y < _listScroll) _listScroll = y;
    if (y + rowH > _listScroll + viewH) _listScroll = y + rowH - viewH;
    const float maxScroll = std::max(0.f, (float)_list.size() * rowH - viewH);
    _listScroll = clampf(_listScroll, 0.f, maxScroll);
}

bool QwUi::openList(const std::vector<std::string>& paths, std::string& err) {
    if (paths.empty()) { err = T("No images in that selection"); return false; }
    _list = paths;
    // A batch reopens the job it left: same pages, same order, and the ones that are still on
    // disk. A single image, or a folder with no job, starts from nothing as before.
    _results.clear();
    _removed.clear();
    const std::string dir = pathToUtf8(pathFromUtf8(paths[0]).parent_path());
    if (paths.size() > 1) {
        std::string jobErr;
        continueJob(dir, jobErr);   // nothing to continue is not an error here
        // the folder's own paper/quality/dpi, written after the job because it is the fresher of
        // the two: it is rewritten on every change, the job only when the page list moves
        applyHabitFor(dir);
    } else {
        applyHabitFor(dir);
    }
    // Whatever was finished earlier comes back ticked: the record outlives the session.
    _listDone.assign(paths.size(), 0);
    _rowPage.assign(paths.size(), -1);   // a new batch starts with no pages
    int firstOpen = 0;
    for (size_t i = 0; i < paths.size(); i++) {
        if (!qwProgressDone(paths[i])) continue;
        _listDone[i] = 1;
        if (firstOpen == (int)i) firstOpen = (int)i + 1;
    }
    if (firstOpen >= (int)paths.size()) firstOpen = 0;   // everything done: show the first
    clearThumbs();
    _listSel = -1;
    _listScroll = 0;
    layout();
    const bool ok = selectIndex(firstOpen, err);
    if (ok && !_jobNote.empty()) setStatus(_jobNote.c_str());
    else if (ok && !_habitNote.empty()) setStatus(_habitNote.c_str());
    _jobNote.clear();
    _habitNote.clear();
    return ok;
}

bool QwUi::openFolder(const std::string& dirUtf8, std::string& err) {
    namespace fs = std::filesystem;
    std::error_code ec;
    applyHabitFor(dirUtf8);
    fs::path dir = pathFromUtf8(dirUtf8);
    std::vector<std::string> found;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (it->is_directory(ec2)) continue;
        const std::string name = pathToUtf8(it->path());
        if (!isImageName(name)) continue;
        if (qwLooksLikeOutput(name.c_str())) continue;   // our own results are not work to do
        found.push_back(name);
    }
    if (found.empty()) { err = T("That folder has no images"); return false; }
    std::sort(found.begin(), found.end(), qwNaturalLess);
    return openList(found, err);
}

bool QwUi::selectIndex(int i, std::string& err) {
    if (i < 0 || i >= (int)_list.size()) { err = T("No such image in the list"); return false; }
    if (i == _listSel && _src.ok()) return true;
    if (!loadFile(_list[i].c_str(), err)) return false;
    _listSel = i;
    revealRow(i);
    char msg[512];
    snprintf(msg, sizeof msg, T("Image %d of %d: %s"), i + 1, (int)_list.size(),
             listName(i).c_str());
    setStatus(msg);
    _dirty = true;
    return true;
}

bool QwUi::selectNext(std::string& err) {
    const int n = (int)_list.size();
    if (n == 0) { err = T("No images loaded"); return false; }
    for (int i = _listSel + 1; i < n; i++)
        if (!listDone(i)) return selectIndex(i, err);
    for (int i = 0; i < n; i++)            // nothing left: wrap to the first unprocessed one
        if (!listDone(i)) return selectIndex(i, err);
    if (_listSel + 1 < n) return selectIndex(_listSel + 1, err);
    err = T("This is the last image");
    return false;
}

bool QwUi::selectPrev(std::string& err) {
    const int n = (int)_list.size();
    if (n == 0) { err = T("No images loaded"); return false; }
    if (_listSel <= 0) { err = T("This is the first image"); return false; }
    return selectIndex(_listSel - 1, err);
}

// Step past what is already done without saving anything: the row under the cursor stops being
// where you look. Forward only, and it says how many rows it went over, because a silent jump is
// how people lose where they were.
bool QwUi::skipDone(std::string& err) {
    const int n = (int)_list.size();
    if (n == 0) { err = T("No images loaded"); return false; }
    int over = 0;
    for (int i = _listSel + 1; i < n; i++) {
        if (listDone(i)) { over++; continue; }
        if (!selectIndex(i, err)) return false;
        if (over > 0) {
            char msg[192];
            snprintf(msg, sizeof msg, T("Skipped %d finished ones"), over);
            setStatus(msg);
        } else {
            setStatus(T("Nothing to skip"));
        }
        return true;
    }
    setStatus(T("No finished rows left below this one"));
    return false;
}

// The other direction: everything goes back in the queue. The result files stay on disk — a redo
// overwrites them on the way past — but their ticks, their pages and the saved job all go.
bool QwUi::redoAllBatch(std::string& err) {
    if (_list.empty()) { err = T("No images loaded"); return false; }
    for (const auto& p : _list) qwProgressForget(p);
    _listDone.assign(_list.size(), 0);
    _rowPage.assign(_list.size(), -1);
    _results.clear();
    _removed.clear();
    qwJobClear();
    _lastSaved.clear();
    _lastSavedSrc.clear();
    _lastSavedRow = _lastSavedPage = -1;
    _dirty = true;
    if (!selectIndex(0, err)) return false;
    char msg[192];
    snprintf(msg, sizeof msg, T("Every image is to do again (%d)"), (int)_list.size());
    setStatus(msg);
    toast(msg, false);
    return true;
}

void QwUi::advanceAfterSave() {
    if (_list.empty()) return;
    if (_listSel >= 0 && _listSel < (int)_listDone.size()) _listDone[_listSel] = 1;
    std::string err;
    for (int i = _listSel + 1; i < (int)_list.size(); i++) {
        if (listDone(i)) continue;
        if (selectIndex(i, err)) return;
    }
    // Last one: stay put and say so
    char msg[256];
    snprintf(msg, sizeof msg, T("Done with the last image (%d of %d)"), _listSel + 1,
             (int)_list.size());
    setStatus(msg);
    _dirty = true;
}

void QwUi::setImage(Img&& img, const std::string& outBase, const std::string& fromPath) {
    _src = std::move(img);
    _path = fromPath;
    _outBase = outBase.empty() ? "Result" : outBase;
    _pts.clear();
    _sel = _drag = -1;
    _zoom = 1.f;
    _panX = _panY = 0;
    _hasPrev = false;
    _prev = Img();

    if (_src.w > 1000) {
        int nh = std::max(2, (int)std::lround(_src.h * (1000.0 / _src.w)));
        _prevSrc = resizeArea(_src, 1000, nh);
    } else {
        _prevSrc = _src;
    }

    rebuildCorners();
    char msg[256];
    snprintf(msg, sizeof msg, T("Loaded %d×%d, detecting the four corners…"), _src.w, _src.h);
    setStatus(msg);
    detect();
    // A file that has been worked on before comes back with the corners it was left with. The
    // size and the modification time have to match: otherwise those corners belong to a
    // different picture that happens to share the name.
    if (!_path.empty()) {
        QwCropRecord rec;
        if (qwProgressCrop(_path, &rec) && rec.imgW == _src.w && rec.imgH == _src.h &&
            rec.mtime != 0 && rec.mtime == qwFileStamp(_path)) {
            _pts.clear();
            for (int i = 0; i < 4; i++) {
                QwPt p;
                p.x = rec.pts[i * 2];
                p.y = rec.pts[i * 2 + 1];
                _pts.push_back(p);
            }
            for (int e = 0; e < 4; e++) {
                _midOff[e].x = rec.mids[e * 2];
                _midOff[e].y = rec.mids[e * 2 + 1];
            }
            _sel = -1;
            setStatus(T("Corners from last time (I detects again)"));
        }
    }
    _dirty = true;
}

void QwUi::newTask() {
    _src = Img();
    _prevSrc = Img();
    _prev = Img();
    _pts.clear();
    for (int e = 0; e < 4; ++e) _midOff[e] = QwPt();
    _path.clear();
    _outBase.clear();
    _sel = _drag = -1;
    _zoom = 1.f;
    _panX = _panY = 0;
    _hasPrev = false;
    _results.clear();
    _rowPage.assign(_list.size(), -1);
    _lastSaved.clear();
    _lastSavedSrc.clear();
    _lastSavedRow = -1;
    _lastSavedPage = -1;
    _removed.clear();
    qwJobClear();               // a new task is a new job, not a continuation of this one
    setStatus(T("New task: Ctrl+O opens an image, Ctrl+V pastes from the clipboard"));
}

void QwUi::pushUndo() {
    std::array<QwPt, 4> m;
    for (int e = 0; e < 4; ++e) m[(size_t)e] = _midOff[e];
    _undo.push_back(_pts);
    _undoMid.push_back(m);
    if (_undo.size() > 64) {
        _undo.erase(_undo.begin());
        _undoMid.erase(_undoMid.begin());
    }
}

bool QwUi::undo() {
    if (_undo.empty()) { setStatus(T("Nothing to undo")); return false; }
    _pts = _undo.back();
    _undo.pop_back();
    if (!_undoMid.empty()) {
        const std::array<QwPt, 4> m = _undoMid.back();
        _undoMid.pop_back();
        for (int e = 0; e < 4; ++e) _midOff[e] = m[(size_t)e];
    }
    _sel = -1;
    pointsChanged();
    setStatus(T("Undone"));
    _dirty = true;
    return true;
}

// ---- magnetic corners ----
// The response map costs a few milliseconds on a normal photo and is rebuilt only when
// the image changes, so dragging stays smooth.
void QwUi::rebuildCorners() {
    _corners = QwCorners();
    if (!_src.ok()) return;
    buildCorners(_src, _corners, 1400);
}

void QwUi::setRefine(int mode) {
    _refine = std::min(std::max(mode, 0), QW_REFINE_COUNT - 1);
    qwPrefSetInt("refine", _refine);
    qwPrefFlush();
    layout();
    if (_pts.size() == 4) pointsChanged();
    _dirty = true;
}

void QwUi::cycleRefine() { setRefine((_refine + 1) % QW_REFINE_COUNT); }

const char* QwUi::refineLabel() const {
    static char buf[96];
    snprintf(buf, sizeof buf, T("Refine: %s"), T(qwRefineLabel(_refine)));
    return buf;
}

void QwUi::setPdfSize(int size) {
    _pdfSize = std::min(std::max(size, 0), QW_PDF_SIZE_COUNT - 1);
    qwPrefSetInt("pdfsize", _pdfSize);
    qwPrefFlush();
    writeJob();
    saveHabit();
    setStatus(_pdfSize == QW_PDF_FIT ? T("PDF page: the size of the scan")
                                     : std::string(T("PDF page: ")) + T(qwPdfSizeLabel(_pdfSize)));
}

void QwUi::setEnhance(int mode) {
    _enh = std::min(std::max(mode, 0), QW_ENH_COUNT - 1);
    qwPrefSetInt("enh", _enh);
    qwPrefFlush();
    layout();                  // the button carries the mode, so it may change width
    if (_pts.size() == 4) pointsChanged();   // preview goes through the same cleanup
    _dirty = true;
}

void QwUi::cycleEnhance() { setEnhance((_enh + 1) % QW_ENH_COUNT); }

const char* QwUi::enhanceLabel() const {
    static char buf[96];
    snprintf(buf, sizeof buf, T("Cleanup: %s"), T(qwEnhanceLabel(_enh)));
    return buf;
}

void QwUi::setQuality(int quality) {
    _quality = std::min(std::max(quality, 0), QW_QUAL_COUNT - 1);
    qwPrefSetInt("quality", _quality);
    qwPrefFlush();
    writeJob();
    saveHabit();
    setStatus(std::string(T("Quality: ")) + T(qwQualityLabel(_quality)));
}

void QwUi::cycleQuality() { setQuality((_quality + 1) % QW_QUAL_COUNT); }

const char* QwUi::qualityLabel() const {
    static char buf[96];
    snprintf(buf, sizeof buf, T("Quality: %s"), T(qwQualityLabel(_quality)));
    return buf;
}

void QwUi::setDpi(int dpi) {
    if (dpi != 150 && dpi != 200 && dpi != 300 && dpi != 400 && dpi != 600) dpi = 300;
    _dpi = dpi;
    qwPrefSetInt("dpi", _dpi);
    qwPrefFlush();
    saveHabit();
    setStatus(_dpi == 300 ? T("Scan resolution: 300 dpi") : T("Scan resolution changed"));
}

void QwUi::setSnap(bool on) {
    if (_snapOn == on) return;
    _snapOn = on;
    qwPrefSetInt("snap", on ? 1 : 0);
    qwPrefFlush();
    _dirty = true;
}

// The toggle's own state is in its label: a border alone was too easy to miss in the
// light theme, and "is it on or off?" was the question that kept coming up.
const char* QwUi::snapLabel() const { return _snapOn ? T("Snap: On") : T("Snap: Off"); }

// Pulls a point in image pixels onto the nearest strong corner. The search radius is
// fixed on screen (14 px) and converted, so the magnet feels the same at any zoom.
// `invert` is the Cmd/Ctrl override: it flips the toggle for this one call and never
// touches the saved preference.
bool QwUi::snapPointToCorner(float& ix, float& iy, bool invert) const {
    if (_snapOn == invert || !_corners.ok()) return false;
    float s, ox, oy;
    fitParams(s, ox, oy);
    if (s <= 0.f) return false;
    float sx, sy;
    if (!snapToCorner(_corners, ix, iy, 14.f / s, sx, sy)) return false;
    if (std::fabs(sx - ix) > 24.f / s || std::fabs(sy - iy) > 24.f / s) return false;
    ix = sx;
    iy = sy;
    return true;
}

void QwUi::setSnapFightDelay(double sec) {
    _snapFight.need = sec < 0.0 ? 0.0 : sec;
}

int QwUi::snapMark() const {
    return (_snapMark >= 0 && _snapMark < (int)_pts.size()) ? _snapMark : -1;
}

void QwUi::markSnap(int idx) {
    _snapMark = idx;
    _snapMarkAt = nowSec();
    _dirty = true;
}

QwPt QwUi::pointAt(int i) const {
    if (i < 0 || i >= (int)_pts.size()) return QwPt();
    return _pts[i];
}

void QwUi::detect() {
    if (!_src.ok()) { setStatus(T("Load an image first, then detect")); return; }
    pushUndo();
    float q[8], score = 0;
    if (!detectQuad(_src, q, score, 1000)) {
        _pts.clear();
        setStatus(T("No confident quadrilateral found (the image may be a jumble of objects). Click the four corners manually."));
        _dirty = true;
        return;
    }
    _pts.clear();
    for (int e = 0; e < 4; ++e) _midOff[e] = QwPt();   // detection gives straight edges
    for (int i = 0; i < 4; ++i) {
        QwPt p{q[i * 2], q[i * 2 + 1]};
        clampPoint(p);
        _pts.push_back(p);
    }
    _sel = -1;
    char msg[256];
    if (score >= 0.70f)
        snprintf(msg, sizeof msg, T("Detected automatically (%.0f%% confidence). Drag a corner if something is off."), score * 100);
    else
        snprintf(msg, sizeof msg, T("Auto-detect is unsure (%.0f%%). Please check and nudge these four points."), score * 100);
    setStatus(msg);
    pointsChanged();
}

bool QwUi::quad(float q[8]) const {
    if (_pts.size() != 4) return false;
    for (int i = 0; i < 4; ++i) { q[i * 2] = _pts[i].x; q[i * 2 + 1] = _pts[i].y; }
    return true;
}

void QwUi::outSize(int& ow, int& oh) const {
    float q[8], o[8];
    if (!quad(q)) { ow = oh = 0; return; }
    orderPoints(q, o);
    int w = 1000, h = 1000;
    autoSize(o, w, h);
    if (_ratioIdx > 0) {
        float r = kRatios[_ratioIdx];
        h = std::max(2, (int)std::lround(w / r));
    }
    ow = std::max(2, w);
    oh = std::max(2, h);
}

void QwUi::pointsChanged() {
    _sel = -1;
    if (_pts.size() == 4) {
        int ow, oh;
        outSize(ow, oh);
        char msg[256];
        snprintf(msg, sizeof msg, T("Four corners ready, output %d × %d. Press Enter or click Warp."), ow, oh);
        setStatus(msg);
    } else {
        char msg[128];
        snprintf(msg, sizeof msg, T("%d/4 corners set, any order"), (int)_pts.size());
        setStatus(msg);
    }
    schedulePreview();
}

// ---------------------------------------------------------------- preview

void QwUi::schedulePreview() {
    _previewDirty = true;
    _previewAt = nowSec() + 0.08;
    _dirty = true;
}

void QwUi::refreshPreview() {
    _previewDirty = false;
    if (!_previewOn || _pts.size() != 4 || !_prevSrc.ok()) {
        _hasPrev = false;
        _dirty = true;
        return;
    }
    int ow, oh;
    outSize(ow, oh);
    if (ow <= 0 || oh <= 0) { _hasPrev = false; return; }

    float availW = _rPanel.w - 28.f;
    float availH = _rPanel.h - 90.f;
    float s = std::min(1.f, std::min(availW / ow, availH / oh));

    float q[8], o[8];
    quad(q);
    orderPoints(q, o);
    float k = _prevSrc.w / (float)_src.w;   // thumbnail coords = source coords * k
    float qs[8];
    for (int i = 0; i < 8; ++i) qs[i] = o[i] * k;

    Img out;
    if (anyMidMoved()) {
        float m[8];
        mesh(q, m);
        float ms[8];
        for (int i = 0; i < 8; ++i) ms[i] = m[i] * k;
        out = warpByMesh(_prevSrc, q, ms, std::max(2, (int)std::lround(ow * s)),
                         std::max(2, (int)std::lround(oh * s)));
    } else {
        out = warpByQuad(_prevSrc, qs, std::max(2, (int)std::lround(ow * s)),
                         std::max(2, (int)std::lround(oh * s)));
    }
    qwRefine(out, _refine);   // straighten and trim first: the filters see the final page
    qwEnhance(out, _enh);     // what the panel shows is what gets written
    if (!out.ok()) { _hasPrev = false; return; }
    _prev = std::move(out);
    _hasPrev = true;
    _dirty = true;
}

void QwUi::tick() {
    if (!_toastMsg.empty()) {
        if (nowSec() - _toastAt > kToastSeconds) _toastMsg.clear();
        _dirty = true;   // the fade needs a few frames even when nothing else moves
    }
    if (_snapMark >= 0 && nowSec() - _snapMarkAt > kSnapMarkSeconds) {
        _snapMark = -1;
        _dirty = true;
    }
    if (_previewDirty && nowSec() >= _previewAt) refreshPreview();
    if (sidebarVisible()) ensureThumbs();
}

// ---------------------------------------------------------------- export

// The pixels behind both Save and Save As: warp (quad or mesh), then Refine, then the cleanup.
bool QwUi::renderOut(Img& out, QwRefineResult& refined, std::string& err) {
    if (!_src.ok()) { err = T("No image yet"); return false; }
    if (_pts.size() != 4) { err = T("Click the four corners first"); return false; }
    int ow, oh;
    outSize(ow, oh);
    float q[8], o[8];
    quad(q);
    orderPoints(q, o);

    if (anyMidMoved()) {
        float m[8];
        mesh(q, m);
        out = warpByMesh(_src, q, m, ow, oh);
    } else {
        out = warpByQuad(_src, o, ow, oh);
    }
    if (!out.ok()) { err = T("Warp failed"); return false; }
    refined = qwRefine(out, _refine);
    qwEnhance(out, _enh);
    return true;
}

// The corners a file was left with, so coming back to it does not mean placing them again.
void QwUi::rememberCrop() {
    if (_path.empty() || _pts.size() != 4 || !_src.ok()) return;   // pasted images have no key
    QwCropRecord rec;
    rec.imgW = _src.w;
    rec.imgH = _src.h;
    rec.mtime = qwFileStamp(_path);
    for (int i = 0; i < 4; i++) {
        rec.pts[i * 2] = _pts[(size_t)i].x;
        rec.pts[i * 2 + 1] = _pts[(size_t)i].y;
    }
    for (int e = 0; e < 4; e++) {
        rec.mids[e * 2] = _midOff[e].x;
        rec.mids[e * 2 + 1] = _midOff[e].y;
    }
    qwProgressCropSave(_path, rec);
}

bool QwUi::saveAs(const std::string& targetUtf8, std::string& err) {
    if (targetUtf8.empty()) { err = T("Give the file a name"); return false; }
    namespace fs = std::filesystem;
    std::string lower = targetUtf8;
    for (char& c : lower) c = (char)std::tolower((unsigned char)c);
    const bool wantsPdf = lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".pdf") == 0;
    const int fmt = qwFormatFromPath(targetUtf8.c_str());
    if (!wantsPdf && (fmt == QW_FMT_UNKNOWN || !qwFormatCanWrite(fmt))) {
        err = T("That extension is not one I can write (.png .jpg .tif .bmp .pdf)");
        return false;
    }

    Img out;
    QwRefineResult refined;
    if (!renderOut(out, refined, err)) return false;
    _lastOut = out;

    const fs::path target = pathFromUtf8(targetUtf8);
    std::error_code ec;
    if (!target.parent_path().empty()) fs::create_directories(target.parent_path(), ec);
    if (wantsPdf) {
        QwPdfPage page;
        page.w = out.w;
        page.h = out.h;
        page.c = out.c;
        page.dpi = _dpi;
        if (!encodeImageToMemory(out, "jpg", 92, page.jpeg)) {
            err = T("PDF export failed");
            return false;
        }
        QwPdfLayout layout;
        layout.size = _pdfSize;
        layout.marginPt = 18.0;
        const std::string base = pathToUtf8(target.stem());
        std::string perr;
        if (!qwWritePdfWith(targetUtf8.c_str(), {page}, layout, base.c_str(), perr)) {
            err = std::string(T("Cannot write file: ")) + targetUtf8;
            return false;
        }
    } else if (fmt == QW_FMT_TIFF) {
        // our own writer, not the platform's: a .tif from Save As is then byte-for-byte the same
        // shape as a page of the multi-page TIFF, with no thumbnail IFD for a reader to trip over
        std::string terr;
        if (!qwWriteTiffMulti(targetUtf8.c_str(), {out}, _dpi, terr)) {
            err = std::string(T("Cannot write file: ")) + targetUtf8;
            return false;
        }
    } else if (!saveImageFile(out, targetUtf8.c_str(), qwQualityJpeg(_quality), _dpi)) {
        err = std::string(T("Cannot write file: ")) + targetUtf8;
        return false;
    }

    qwPrefSet("lastdir", pathToUtf8(target.parent_path()));
    qwPrefFlush();
    rememberCrop();

    char msg[1024];
    snprintf(msg, sizeof msg, T("Saved %s (%d × %d)"), targetUtf8.c_str(), out.w, out.h);
    const long long bytes = (long long)fs::file_size(target, ec);
    if (!ec && bytes > 0) {
        char withSize[1200];
        snprintf(withSize, sizeof withSize, "%s · %s", msg, humanBytes(bytes).c_str());
        snprintf(msg, sizeof msg, "%s", withSize);
    }
    setStatus(msg);
    toast(msg, true);
    _dirty = true;
    return true;
}

// The job file: the page list and what was taken out of it, so a job can be resumed tomorrow.
void QwUi::writeJob() {
    QwJob job;
    job.sheet = _pdfSize;
    job.quality = _quality;
    job.dpi = _dpi;
    const std::string src = !_list.empty() && _listSel >= 0 && _listSel < (int)_list.size()
                                ? _list[(size_t)_listSel]
                                : (_list.empty() ? _path : _list[0]);
    if (!src.empty()) job.dir = pathToUtf8(pathFromUtf8(src).parent_path());
    job.pages = _results;
    job.removed = _removed;
    // One page is a session, not a job; and a job with no pages is the same as none.
    if (_list.size() > 1 && !job.pages.empty()) qwJobSave(job);
    else qwJobClear();
}

// Paper, quality and resolution belong to the folder: somebody who scanned A4 minutes in a
// folder last week wants A4 again this week, not the app's default. Applying twice to the same
// folder does nothing, so opening row after row never undoes a change made in between.
void QwUi::applyHabitFor(const std::string& dirUtf8) {
    if (dirUtf8.empty() || dirUtf8 == _habitDir) return;
    _habitDir = dirUtf8;
    QwHabit h;
    if (!qwHabitLoad(dirUtf8, &h)) return;
    bool changed = false;
    if (h.sheet >= 0 && h.sheet < QW_PDF_SIZE_COUNT && h.sheet != _pdfSize) {
        _pdfSize = h.sheet;
        changed = true;
    }
    if (h.quality >= 0 && h.quality < QW_QUAL_COUNT && h.quality != _quality) {
        _quality = h.quality;
        changed = true;
    }
    if ((h.dpi == 150 || h.dpi == 200 || h.dpi == 300 || h.dpi == 400 || h.dpi == 600) &&
        h.dpi != _dpi) {
        _dpi = h.dpi;
        changed = true;
    }
    layout();                       // the buttons carry the mode, so they may change width
    if (_pts.size() == 4) pointsChanged();   // a new quality goes through the same cleanup
    _dirty = true;
    if (!changed) return;
    char msg[256];
    snprintf(msg, sizeof msg, T("This folder keeps %s · %s · %d dpi"),
             T(qwPdfSizeLabel(_pdfSize)), T(qwQualityLabel(_quality)), _dpi);
    _habitNote = msg;
    setStatus(msg);          // said as it happens too, not only when a list opens
}

void QwUi::saveHabit() {
    if (_habitDir.empty()) return;
    qwHabitSave(_habitDir, _pdfSize, _quality, _dpi);
}

bool QwUi::hasJobFor(const std::string& dirUtf8) const {
    QwJob job;
    if (!qwJobLoad(&job)) return false;
    return dirUtf8.empty() || job.dir == dirUtf8;
}

bool QwUi::continueJob(const std::string& dirUtf8, std::string& err) {
    QwJob job;
    if (!qwJobLoad(&job)) { err = T("There is no job to continue"); return false; }
    if (!dirUtf8.empty() && job.dir != dirUtf8) {
        err = T("The job belongs to another folder");
        return false;
    }
    namespace fs = std::filesystem;
    std::vector<std::string> pages;
    int dropped = 0;
    for (const auto& p : job.pages) {
        std::error_code ec;
        if (fs::exists(pathFromUtf8(p), ec)) pages.push_back(p);
        else dropped++;
    }
    if (pages.empty()) {
        qwJobClear();
        err = T("Nothing is left of the job you started");
        return false;
    }
    _results = pages;
    _removed.clear();
    for (const auto& r : job.removed) {
        std::error_code ec;
        if (!fs::exists(pathFromUtf8(r.second), ec)) continue;   // dropped pages stay dropped
        _removed.emplace_back(std::min(std::max(r.first, 0), (int)pages.size()), r.second);
    }
    if (job.sheet >= 0 && job.sheet < QW_PDF_SIZE_COUNT) _pdfSize = job.sheet;
    if (job.quality >= 0 && job.quality < QW_QUAL_COUNT) _quality = job.quality;
    if (job.dpi == 150 || job.dpi == 200 || job.dpi == 300 || job.dpi == 400 || job.dpi == 600)
        _dpi = job.dpi;
    recomputeRowPages();
    _dirty = true;
    char msg[256];
    if (dropped > 0)
        snprintf(msg, sizeof msg, T("Continued the job you left (%d pages, %d gone)"),
                 (int)_results.size(), dropped);
    else
        snprintf(msg, sizeof msg, T("Continued the job you left (%d pages)"), (int)_results.size());
    _jobNote = msg;          // openList says it again, after selecting a row has had its say
    setStatus(msg);
    return true;
}

// Taking a save back moves the result aside instead of deleting it: the file is still there, under
// a name nothing else reads, so a wrong page costs one key and not a re-scan.
bool QwUi::canUndoSave() const {
    if (_lastSaved.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(pathFromUtf8(_lastSaved), ec);
}

bool QwUi::canRedoSave() const {
    if (_lastSaved.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(pathFromUtf8(_lastSaved + ".undone"), ec);
}

bool QwUi::undoSave(std::string& err) {
    if (!canUndoSave()) { err = T("There is no save to take back"); return false; }
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::rename(pathFromUtf8(_lastSaved), pathFromUtf8(_lastSaved + ".undone"), ec);
    if (ec) { err = std::string(T("Cannot write file: ")) + _lastSaved; return false; }

    // the page leaves this PDF and the row stops being ticked
    if (_lastSavedPage >= 0 && _lastSavedPage < (int)_results.size() &&
        _results[(size_t)_lastSavedPage] == _lastSaved) {
        _results.erase(_results.begin() + _lastSavedPage);
        for (int& rp : _rowPage)
            if (rp > _lastSavedPage) rp--;
        for (auto& rm : _removed)
            if (rm.first > _lastSavedPage) rm.first--;
    }
    if (_lastSavedRow >= 0 && _lastSavedRow < (int)_rowPage.size()) _rowPage[(size_t)_lastSavedRow] = -1;
    if (!_lastSavedSrc.empty()) qwProgressForget(_lastSavedSrc);
    writeJob();

    setStatus(T("Took the last save back (same key puts it back)"));
    toast(T("Took the last save back"), false);
    _dirty = true;
    return true;
}

bool QwUi::redoSave(std::string& err) {
    if (!canRedoSave()) { err = T("There is no save to take back"); return false; }
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::rename(pathFromUtf8(_lastSaved + ".undone"), pathFromUtf8(_lastSaved), ec);
    if (ec) { err = std::string(T("Cannot write file: ")) + _lastSaved; return false; }

    const int at = (_lastSavedPage >= 0 && _lastSavedPage <= (int)_results.size())
                       ? _lastSavedPage
                       : (int)_results.size();
    if (_results.size() < 400 && std::find(_results.begin(), _results.end(), _lastSaved) == _results.end()) {
        _results.insert(_results.begin() + at, _lastSaved);
        for (int& rp : _rowPage)
            if (rp >= at) rp++;
        for (auto& rm : _removed)
            if (rm.first >= at) rm.first++;
        if (_lastSavedRow >= 0 && _lastSavedRow < (int)_rowPage.size())
            _rowPage[(size_t)_lastSavedRow] = at;
        _lastSavedPage = at;
    }
    if (!_lastSavedSrc.empty()) qwProgressMark(_lastSavedSrc, _lastSaved);
    writeJob();

    setStatus(T("The last save is back"));
    toast(T("The last save is back"), true);
    _dirty = true;
    return true;
}

bool QwUi::applyWarp(std::string& savedPath, std::string& err) {
    Img out;
    QwRefineResult refined;
    if (!renderOut(out, refined, err)) return false;
    _lastOut = out;

    namespace fs = std::filesystem;
    fs::path dir;
    if (!_path.empty()) {
        dir = fs::path(_path).parent_path();
    } else {
        // a pasted image has no folder: use the one last written to
        const std::string last = qwPrefGet("lastdir", "");
        std::error_code ec;
        if (!last.empty() && fs::is_directory(pathFromUtf8(last), ec))
            dir = pathFromUtf8(last);
        else
            dir = fs::current_path();
    }
    if (dir.empty()) dir = fs::current_path();
    std::string base = _outBase.empty() ? T("Result") : _outBase;

    // Same format as the file that came in (PNG when that one cannot be written), and the
    // pixel buffer kept its channel count, so nothing is converted behind the user's back.
    const std::string ext = std::string(".") + qwFormatExt(qwSaveFormatFor(_path.c_str()));
    fs::path target;
    for (int i = 1; i < 1000; ++i) {
        std::string name = base + T("_rectified") + (i == 1 ? "" : std::to_string(i)) + ext;
        target = dir / pathFromUtf8(name);
        if (!fs::exists(target)) break;
    }

    std::string p = pathToUtf8(target);
    // One generation of history: whatever the earlier save of this source moved aside is replaced
    // by this save, so the folder never collects `*.undone` files.
    if (!_lastSaved.empty()) {
        std::error_code old_ec;
        fs::remove(pathFromUtf8(_lastSaved + ".undone"), old_ec);
    }
    if (!saveImageFile(out, p.c_str(), qwQualityJpeg(_quality), _dpi)) {
        err = std::string(T("Cannot write file: ")) + p;
        return false;
    }
    savedPath = p;
    rememberCrop();
    _lastSaved = p;
    _lastSavedSrc = _path;
    _lastSavedRow = -1;
    _lastSavedPage = -1;
    if (_results.size() < 400) {
        _results.push_back(p);
        if (_rowPage.size() != _list.size()) _rowPage.assign(_list.size(), -1);
        if (_listSel >= 0 && _listSel < (int)_rowPage.size()) {
            _rowPage[(size_t)_listSel] = (int)_results.size() - 1;
            _lastSavedRow = _listSel;
        }
        _lastSavedPage = (int)_results.size() - 1;
    }
    if (!_path.empty()) qwProgressMark(_path, p);   // survives a restart
    qwPrefSet("lastdir", pathToUtf8(target.parent_path()));
    qwPrefFlush();
    writeJob();

    char msg[1024];
    if (refined.skewDeg != 0.0 || refined.cutL + refined.cutT + refined.cutR + refined.cutB > 0) {
        char how[192];
        if (refined.skewDeg != 0.0 && refined.cutL + refined.cutR + refined.cutT + refined.cutB > 0)
            snprintf(how, sizeof how, T(", straightened %.1f°, %s"), refined.skewDeg, T("trimmed"));
        else if (refined.skewDeg != 0.0)
            snprintf(how, sizeof how, T(", straightened %.1f°"), refined.skewDeg);
        else
            snprintf(how, sizeof how, ", %s", T("trimmed"));
        snprintf(msg, sizeof msg, T("Saved %s (%d × %d%s)"), p.c_str(), out.w, out.h, how);
    } else {
        snprintf(msg, sizeof msg, T("Saved %s (%d × %d)"), p.c_str(), out.w, out.h);
    }
    // Only JPEG has a quality to be honest about; a PNG tells you it does not care.
    if (qwFormatFromPath(p.c_str()) == QW_FMT_JPEG) {
        char withQ[1200];
        snprintf(withQ, sizeof withQ, "%s · %s", msg, T(qwQualityLabel(_quality)));
        snprintf(msg, sizeof msg, "%s", withQ);
    }
    std::error_code sz;
    const long long bytes = (long long)fs::file_size(pathFromUtf8(p), sz);
    if (!sz && bytes > 0) {
        char withSize[1200];
        snprintf(withSize, sizeof withSize, "%s · %s", msg, humanBytes(bytes).c_str());
        snprintf(msg, sizeof msg, "%s", withSize);
    }
    setStatus(msg);
    _dirty = true;
    if (_list.size() > 1) advanceAfterSave();   // batch: straight on to the next image
    return true;
}

// ---------------------------------------------------------------- PDF

bool QwUi::removePage(int i) {
    if (i < 0 || i >= (int)_results.size()) return false;
    _removed.push_back({i, _results[(size_t)i]});
    _results.erase(_results.begin() + i);
    // The places of the pages still waiting to come back have shifted by one.
    for (auto& r : _removed)
        if (r.first > i) r.first -= 1;
    for (auto& page : _rowPage) {
        if (page == i) page = -1;             // that row is out of the PDF now
        else if (page > i) page -= 1;         // and everything after it moved up
    }
    _dirty = true;
    writeJob();
    char msg[256];
    snprintf(msg, sizeof msg, T("Removed from the PDF (%d pages left)"), (int)_results.size());
    setStatus(msg);
    return true;
}

bool QwUi::movePage(int from, int to) {
    const int n = (int)_results.size();
    if (from < 0 || from >= n) return false;
    to = std::min(std::max(to, 0), n - 1);
    if (to == from) return false;
    const std::string path = _results[(size_t)from];
    _results.erase(_results.begin() + from);
    _results.insert(_results.begin() + to, path);
    for (auto& page : _rowPage) {              // the rows follow the page they made
        if (page == from) page = to;
        else if (from < to && page > from && page <= to) page -= 1;
        else if (to < from && page >= to && page < from) page += 1;
    }
    _dirty = true;
    writeJob();
    char msg[256];
    snprintf(msg, sizeof msg, T("Moved to page %d of %d"), to + 1, n);
    setStatus(msg);
    return true;
}

int QwUi::pageOfRow(int row) const {
    if (row < 0 || row >= (int)_list.size()) return -1;
    if ((int)_rowPage.size() != (int)_list.size()) return -1;   // not built yet: no page
    const int page = _rowPage[(size_t)row];
    return (page >= 0 && page < (int)_results.size()) ? page : -1;
}

// The page a row stands for is the result recorded for it in the progress ledger, found in
// _results. It is computed on the events that can change the answer (a save, a removal, a move,
// a restore) and cached, because the batch list draws every row on every frame and the ledger
// falls back to scanning the folder when it has no entry.
void QwUi::recomputeRowPages() {
    _rowPage.assign(_list.size(), -1);
    for (int i = 0; i < (int)_list.size(); i++) {
        if (!listDone(i)) continue;     // never saved: no page, and no reason to look
        std::string out;
        if (!qwProgressDone(_list[(size_t)i], &out) || out.empty()) continue;
        for (size_t k = 0; k < _results.size(); k++)
            if (_results[k] == out) { _rowPage[(size_t)i] = (int)k; break; }
    }
}

void QwUi::restorePages() {
    if (_removed.empty()) return;
    // Ascending by place, so each insert lands where it was taken from.
    std::sort(_removed.begin(), _removed.end(),
              [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) {
                  return a.first < b.first;
              });
    for (const auto& r : _removed) {
        const int at = std::min(std::max(r.first, 0), (int)_results.size());
        _results.insert(_results.begin() + at, r.second);
    }
    const int back = (int)_removed.size();
    _removed.clear();
    recomputeRowPages();      // the rows that were out of the PDF are back in it
    _dirty = true;
    writeJob();
    char msg[256];
    snprintf(msg, sizeof msg, T("All %d pages are back"), back);
    setStatus(msg);
}

// What an export is built from: the page list, in order, as pixels. With nothing written yet for
// this session, the warp in hand is the one page.
bool QwUi::collectOutputPages(std::vector<Img>& out) {
    namespace fs = std::filesystem;
    std::error_code ec;
    out.clear();
    for (const auto& path : _results) {
        if (!fs::is_regular_file(pathFromUtf8(path), ec)) continue;
        Img img = loadImageFile(path.c_str());
        if (img.ok()) out.push_back(std::move(img));
    }
    if (out.empty() && _lastOut.ok()) out.push_back(_lastOut);
    return !out.empty();
}

// <base>_scanned.<ext> beside the source, numbered until the name is free.
std::string QwUi::outputPathFor(const char* ext) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dir;
    if (!_path.empty()) dir = pathFromUtf8(_path).parent_path();
    if (dir.empty()) {
        const std::string last = qwPrefGet("lastdir", "");
        if (!last.empty() && fs::is_directory(pathFromUtf8(last), ec)) dir = pathFromUtf8(last);
    }
    if (dir.empty()) dir = fs::current_path();
    const std::string base = _outBase.empty() ? T("Result") : _outBase;
    for (int i = 1; i < 1000; ++i) {
        const std::string name = base + T("_scanned") + (i == 1 ? "" : std::to_string(i)) + ext;
        const fs::path target = dir / pathFromUtf8(name);
        if (!fs::exists(target)) return pathToUtf8(target);
    }
    return pathToUtf8(dir / (base + T("_scanned") + ext));
}

bool QwUi::savePdf(std::string& savedPath, std::string& err) {
    std::vector<Img> images;
    if (!collectOutputPages(images)) { err = T("Nothing to put in a PDF yet"); return false; }

    std::vector<QwPdfPage> pages;
    // Every page is re-encoded from pixels at 92, even when the file on disk is already a
    // JPEG: a CMYK or progressive JPEG embedded as-is would be a page some readers refuse,
    // and the second generation is invisible at 92.
    for (const Img& img : images) {
        QwPdfPage page;
        page.w = img.w;
        page.h = img.h;
        page.c = img.c;
        page.dpi = _dpi;
        if (!encodeImageToMemory(img, "jpg", 92, page.jpeg)) {
            err = T("PDF export failed");
            return false;
        }
        pages.push_back(std::move(page));
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string p = outputPathFor(".pdf");
    const std::string base = _outBase.empty() ? T("Result") : _outBase;
    QwPdfLayout layout;
    layout.size = _pdfSize;
    layout.marginPt = 18.0;
    if (!qwWritePdfWith(p.c_str(), pages, layout, base.c_str(), err)) {
        err = std::string(T("Cannot write file: ")) + p;
        return false;
    }
    savedPath = p;
    qwPrefSet("lastdir", pathToUtf8(pathFromUtf8(p).parent_path()));
    qwPrefFlush();

    char msg[1024];
    snprintf(msg, sizeof msg, T("Saved %s (%d pages, %d dpi, %s)"), p.c_str(), (int)pages.size(),
             _dpi, T(qwPdfSizeLabel(_pdfSize)));
    const long long bytes = (long long)fs::file_size(pathFromUtf8(p), ec);
    if (bytes > 0) {
        char withSize[1200];
        snprintf(withSize, sizeof withSize, "%s · %s", msg, humanBytes(bytes).c_str());
        snprintf(msg, sizeof msg, "%s", withSize);
    }
    setStatus(msg);
    toast(msg, true);
    _dirty = true;
    return true;
}

// The same pages, as one TIFF. No re-encoding: a TIFF holds the pixels as they are, which is why
// it is the format to hand to someone who will run OCR or retouch the page later.
bool QwUi::saveTiff(std::string& savedPath, std::string& err) {
    std::vector<Img> images;
    if (!collectOutputPages(images)) { err = T("Nothing to put in a TIFF yet"); return false; }

    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string p = outputPathFor(".tif");
    if (!qwWriteTiffMulti(p.c_str(), images, _dpi, err)) {
        err = std::string(T("Cannot write file: ")) + p;
        return false;
    }
    savedPath = p;
    qwPrefSet("lastdir", pathToUtf8(pathFromUtf8(p).parent_path()));
    qwPrefFlush();

    char msg[1024];
    snprintf(msg, sizeof msg, T("Saved %s (%d pages, %d dpi, TIFF)"), p.c_str(),
             (int)images.size(), _dpi);
    const long long bytes = (long long)fs::file_size(pathFromUtf8(p), ec);
    if (bytes > 0) {
        char withSize[1200];
        snprintf(withSize, sizeof withSize, "%s · %s", msg, humanBytes(bytes).c_str());
        snprintf(msg, sizeof msg, "%s", withSize);
    }
    setStatus(msg);
    toast(msg, true);
    _dirty = true;
    return true;
}

// ---------------------------------------------------------------- events

int QwUi::takeRequest() {
    int r = _req;
    _req = QW_REQ_NONE;
    return r;
}

void QwUi::mouseMove(float x, float y) {
    int hb = -1;
    if (y < kToolbarH) {
        if (_rOpen.has(x, y)) hb = 0;
        else if (_rPaste.has(x, y)) hb = 1;
        else if (_rNew.has(x, y)) hb = 2;
        else if (_rDetect.has(x, y)) hb = 3;
        else if (_rSnap.has(x, y)) hb = 4;
        else if (_rWarp.has(x, y)) hb = 5;
        else if (_rClear.has(x, y)) hb = 6;
        else if (_rFit.has(x, y)) hb = 7;
        else if (_rRatio.has(x, y)) hb = 8;
        else if (_rLang.has(x, y)) hb = 9;
        else if (_rTheme.has(x, y)) hb = 10;
        else if (_rEnh.has(x, y)) hb = 11;
        else if (_rPdf.has(x, y)) hb = 12;
        else if (_rRefine.has(x, y)) hb = 13;
    }
    if (hb != _hoverBtn) { _hoverBtn = hb; _dirty = true; }
    {
        const int row = listRowAt(x, y);
        if (row != _hoverRow) { _hoverRow = row; _dirty = true; }
    }

    // pointer over the canvas: feed the magnifier
    if (_src.ok() && _rCanvas.has(x, y) && _drag != -3) {
        QwPt before = _hoverImg;
        float ix, iy;
        screenToImg(x, y, ix, iy);
        const bool inside = ix >= 0 && iy >= 0 && ix < _src.w && iy < _src.h;
        _hoverValid = inside;
        _hoverImg = QwPt{ix, iy};
        if (_hoverValid && (std::fabs(ix - before.x) > 0.4f || std::fabs(iy - before.y) > 0.4f))
            _dirty = true;
    } else if (!_rCanvas.has(x, y)) {
        if (_hoverValid) { _hoverValid = false; _dirty = true; }
    }
}

void QwUi::mouseDown(float x, float y, bool right, bool cmd) {
    _snapFight.reset();             // every press starts with the magnet armed
    if (_suppressClick) {           // The click that activates the window only activates it, no point is placed
        _suppressClick = false;
        _drag = -1;
        return;
    }
    if (_chOpen) {
        if (_chUp.has(x, y)) {
            namespace fs = std::filesystem;
            fs::path p = pathFromUtf8(_chDir);
            std::string up = pathToUtf8(p.parent_path());
            if (!up.empty()) { _chDir = up; _chSel = -1; chooserRefresh(); }
            return;
        }
        if (_chCancel.has(x, y)) { chooserClose(); return; }
        if (_chOpenBtn.has(x, y)) { chooserAccept(); return; }
        if (_chAll.has(x, y)) { chooserOpenFolder(); return; }
        if (_chList.has(x, y)) {
            int idx = (int)((y - _chList.y + _chScroll) / 26.f);
            if (idx >= 0 && idx < (int)_chName.size()) {
                std::string full = _chDir + "/" + _chName[idx];
                if (_chDirFlag[idx]) {
                    _chDir = full;
                    _chSel = -1;
                    _chScroll = 0;
                    chooserRefresh();
                } else {
                    _chSel = idx;
                }
                _dirty = true;
            }
        }
        return;
    }
    if (!right && y < kToolbarH) {
        _pressBtn = -1;
        if (_rOpen.has(x, y)) _pressBtn = 0;
        else if (_rPaste.has(x, y)) _pressBtn = 1;
        else if (_rNew.has(x, y)) _pressBtn = 2;
        else if (_rDetect.has(x, y)) _pressBtn = 3;
        else if (_rSnap.has(x, y)) _pressBtn = 4;
        else if (_rWarp.has(x, y)) _pressBtn = 5;
        else if (_rClear.has(x, y)) _pressBtn = 6;
        else if (_rFit.has(x, y)) _pressBtn = 7;
        else if (_rRatio.has(x, y)) _pressBtn = 8;
        else if (_rLang.has(x, y)) _pressBtn = 9;
        else if (_rTheme.has(x, y)) _pressBtn = 10;
        else if (_rEnh.has(x, y)) _pressBtn = 11;
        else if (_rPdf.has(x, y)) _pressBtn = 12;
        else if (_rRefine.has(x, y)) _pressBtn = 13;
        return;
    }
    if (sidebarVisible() && _rList.has(x, y)) {   // pick a row: that becomes the current image
        const int row = listRowAt(x, y);
        if (row >= 0) {
            std::string err;
            if (!selectIndex(row, err)) setStatus(err);
        }
        return;
    }
    if (!_src.ok()) return;

    if (right || (x >= 0 && y >= kToolbarH && !_rCanvas.has(x, y))) {
        if (!_rCanvas.has(x, y)) return;
        _drag = -2;
        _dragX = x;
        _dragY = y;
        return;
    }
    if (loupeVisible()) {   // its grip corner, checked after the corners so a point always wins
        const QwRect lb = loupeRect();
        if (x >= lb.x && y >= lb.y && x <= lb.x + 26 && y <= lb.y + 26 && hitPoint(x, y) < 0) {
            _drag = -3;
            _dragX = x - lb.x;
            _dragY = y - lb.y;
            return;
        }
    }
    int idx = hitPoint(x, y);
    if (idx >= 0) {
        pushUndo();                    // one snapshot per drag, not per move
        _sel = idx;
        _drag = idx;
        _dragX = x;
        _dragY = y;
        return;
    }
    if (_pts.size() < 4) {
        addPoint(x, y, cmd);
        _sel = (int)_pts.size() - 1;
        _drag = _sel;
        _dragX = x;
        _dragY = y;
    } else {
        setStatus(T("Four corners placed: drag to fine-tune, Delete removes the selected point, R starts over"));
    }
    _dirty = true;
}

void QwUi::addPoint(float sx, float sy, bool cmd) {
    pushUndo();
    QwPt p;
    screenToImg(sx, sy, p.x, p.y);
    const bool snapped = (_snapOn != cmd) && snapPointToCorner(p.x, p.y);   // Cmd/Ctrl places this one freely
    clampPoint(p);
    _pts.push_back(p);
    if (snapped) markSnap((int)_pts.size() - 1);
    else _snapMark = -1;                 // this one was placed by hand: no brackets to show
    pointsChanged();
}

void QwUi::mouseDrag(float x, float y, bool cmd) {
    if (_drag == -3) {          // moving the magnifier
        const float size = 150.f, margin = 14.f;
        float defX = _rCanvas.x + _rCanvas.w - size - margin;
        float defY = _rCanvas.y + _rCanvas.h - size - margin;
        _loupeOffX = x - _dragX - defX;
        _loupeOffY = y - _dragY - defY;
        loupeRect();            // clamps and keeps the offsets inside the canvas
        _dirty = true;
        return;
    }
    if (_drag == -2) {
        _panX += x - _dragX;
        _panY += y - _dragY;
        _dragX = x;
        _dragY = y;
        _dirty = true;
        return;
    }
    if (_drag >= 4 && _drag < 8) {          // a bend point: it bends the edge, nothing else
        QwPt raw;
        screenToImg(x, y, raw.x, raw.y);
        setHandle(_drag, raw.x, raw.y);
        _dragX = x;
        _dragY = y;
        return;
    }
    if (_drag >= 0 && _drag < (int)_pts.size()) {
        QwPt raw, p;
        screenToImg(x, y, raw.x, raw.y);
        p = raw;
        // The magnet, unless Cmd/Ctrl flips it for this drag or it already gave up on it.
        bool held = false;
        float off = 0.f;
        if (_snapOn != cmd && !_snapFight.released && snapPointToCorner(p.x, p.y)) {
            held = true;
            float psx, psy;
            imgToScreen(p.x, p.y, psx, psy);
            off = std::hypot(psx - x, psy - y);   // how far the magnet pulled it, on screen
        }
        if (held) markSnap(_drag);
        else if (_snapMark == _drag) _snapMark = -1;
        if (_snapFight.update(held, off, x, y, nowSec())) {
            p = raw;                              // it let go: back under the pointer
            _snapMark = -1;
            toast(T("Magnet let go: this point follows the pointer"));
        }
        clampPoint(p);
        _pts[_drag] = p;
        _dragX = x;
        _dragY = y;
        if (_pts.size() == 4) {
            int ow, oh;
            outSize(ow, oh);
            char msg[256];
            snprintf(msg, sizeof msg, T("Four corners ready, output %d × %d. Press Enter or click Warp."), ow, oh);
            setStatus(msg);
            schedulePreview();
        }
        _dirty = true;
    }
}

void QwUi::mouseUp(float x, float y) {
    _snapFight.reset();        // the next drag starts with the magnet armed again
    if (_drag == -3) {
        const QwRect r = loupeRect();       // re-clamp, then remember the spot
        const float size = 150.f, margin = 14.f;
        _loupeOffX = r.x - (_rCanvas.x + _rCanvas.w - size - margin);
        _loupeOffY = r.y - (_rCanvas.y + _rCanvas.h - size - margin);
        saveLoupeSpot();
        _drag = -1;
        setStatus(T("Magnifier moved; it stays there"));
        return;
    }
    if (_pressBtn >= 0) {
        int b = -1;
        if (_rOpen.has(x, y)) b = 0;
        else if (_rPaste.has(x, y)) b = 1;
        else if (_rNew.has(x, y)) b = 2;
        else if (_rDetect.has(x, y)) b = 3;
        else if (_rSnap.has(x, y)) b = 4;
        else if (_rWarp.has(x, y)) b = 5;
        else if (_rClear.has(x, y)) b = 6;
        else if (_rFit.has(x, y)) b = 7;
        else if (_rRatio.has(x, y)) b = 8;
        else if (_rLang.has(x, y)) b = 9;
        else if (_rTheme.has(x, y)) b = 10;
        else if (_rEnh.has(x, y)) b = 11;
        else if (_rPdf.has(x, y)) b = 12;
        else if (_rRefine.has(x, y)) b = 13;
        if (b == _pressBtn) {
            switch (b) {
                case 0: _req = QW_REQ_OPEN; break;
                case 1: _req = QW_REQ_PASTE; break;
                case 2: newTask(); break;
                case 3: detect(); break;
                case 4:
                    setSnap(!_snapOn);
                    setStatus(_snapOn ? T("Snap on: corners grab the point (hold Cmd/Ctrl to place one freely)")
                                      : T("Snap off: points follow the pointer (hold Cmd/Ctrl to snap one)"));
                    break;
                case 5: {
                    std::string p, e;
                    if (!applyWarp(p, e)) setStatus(e);
                    break;
                }
                case 6: _pts.clear(); pointsChanged(); break;
                case 7:
                    _zoom = 1.f;
                    _panX = _panY = 0;
                    setStatus(T("Fitted to window"));
                    _dirty = true;
                    break;
                case 8:
                    _ratioIdx = (_ratioIdx + 1) % kRatioCount;
                    qwPrefSetInt("ratio", _ratioIdx);
                    qwPrefFlush();
                    layout();
                    if (_pts.size() == 4) pointsChanged();
                    _dirty = true;
                    break;
                case 9: {   // language toggle, the whole window follows
                    qwSetLanguage(qwLanguage() == QW_LANG_ZH ? QW_LANG_EN : QW_LANG_ZH);
                    layout();
                    setStatus(qwLanguage() == QW_LANG_ZH ? T("Interface language: Chinese")
                                                         : T("Interface language: English"));
                    if (_pts.size() == 4) pointsChanged();
                    _dirty = true;
                    break;
                }
                case 10: {   // theme: Auto -> Light -> Dark -> Auto
                    qwCycleTheme();
                    layout();
                    const int mode = qwTheme() == QW_THEME_DARK ? 2 : (qwTheme() == QW_THEME_LIGHT ? 1 : 0);
                    setStatus(mode == 2 ? T("Dark theme")
                                        : (mode == 1 ? T("Light theme") : T("Theme follows the system")));
                    _dirty = true;
                    break;
                }
                case 11: {   // enhance: Original -> Grayscale -> Black & white -> Shadow off
                    cycleEnhance();
                    setStatus(_enh == QW_ENH_OFF
                                  ? T("Cleanup off: the scan is left as it comes out of the warp")
                                  : std::string(T("Cleanup: ")) + T(qwEnhanceLabel(_enh)));
                    break;
                }
                case 13: {   // refine: Off -> Straighten -> Straighten + trim
                    cycleRefine();
                    setStatus(_refine == QW_REFINE_OFF
                                  ? T("Refine off: the page is left exactly where the four corners put it")
                                  : std::string(T("Refine: ")) + T(qwRefineLabel(_refine)));
                    break;
                }
                case 12: {   // one PDF of the whole run
                    std::string p, e;
                    if (!savePdf(p, e)) setStatus(e);
                    break;
                }
                default: break;
            }
        }
        _pressBtn = -1;
        return;
    }
    _drag = -1;
    _dirty = true;
}

int QwUi::listRowAt(float x, float y) const {
    if (!sidebarVisible() || !_rList.has(x, y)) return -1;
    const float top = _rList.y + listHeadH();
    if (y < top) return -1;
    const int row = (int)((y - top + _listScroll) / listRowH());
    return (row >= 0 && row < (int)_list.size()) ? row : -1;
}

// ---------------------------------------------------------------- magnifier

bool QwUi::loupeVisible() const { return _src.ok(); }   // same as the macOS front end

QwRect QwUi::loupeRect() {
    const float size = 150.f;
    if (!_loupePlaced) {          // first use in this session: read the remembered offset
        _loupeOffX = (float)qwPrefGetInt("loupe.dx", 0);
        _loupeOffY = (float)qwPrefGetInt("loupe.dy", 0);
        _loupePlaced = true;
    }
    float x = _rCanvas.x + _rCanvas.w - size - 14 + _loupeOffX;
    float y = _rCanvas.y + _rCanvas.h - size - 14 + _loupeOffY;
    x = clampf(x, _rCanvas.x + 2, _rCanvas.x + _rCanvas.w - size - 2);
    y = clampf(y, _rCanvas.y + 2, _rCanvas.y + _rCanvas.h - size - 2);
    return QwRect{x, y, size, size};
}

void QwUi::saveLoupeSpot() {
    qwPrefSetInt("loupe.dx", (int)std::lround(_loupeOffX));
    qwPrefSetInt("loupe.dy", (int)std::lround(_loupeOffY));
    qwPrefFlush();
}

// 18 x 18 image pixels blown up to 150 x 150, nearest neighbour: enough to put a corner
// exactly on a line, which is the whole point of the magnifier.
void QwUi::refreshLoupe(const QwPt& target) {
    if (_loupeBuilt && std::fabs(target.x - _loupeAt.x) < 0.5f &&
        std::fabs(target.y - _loupeAt.y) < 0.5f)
        return;
    _loupeAt = target;
    _loupeBuilt = true;
    const int span = 18, size = 150;
    _loupe = Img(size, size, 3);
    const int x0 = (int)std::lround(target.x) - span / 2;
    const int y0 = (int)std::lround(target.y) - span / 2;
    for (int y = 0; y < size; y++) {
        const int sy = std::min(std::max(y0 + y * span / size, 0), _src.h - 1);
        unsigned char* d = _loupe.row(y);
        for (int x = 0; x < size; x++) {
            const int sx = std::min(std::max(x0 + x * span / size, 0), _src.w - 1);
            const unsigned char* sp = _src.at(sx, sy);
            if (_src.c >= 3) {
                d[x * 3 + 0] = sp[0];
                d[x * 3 + 1] = sp[1];
                d[x * 3 + 2] = sp[2];
            } else {
                d[x * 3 + 0] = d[x * 3 + 1] = d[x * 3 + 2] = sp[0];
            }
        }
    }
}

void QwUi::drawLoupe(std::vector<QwCmd>& out) {
    if (!loupeVisible()) return;
    QwPt target = (_sel >= 0) ? _pts[_sel] : _hoverImg;
    if (_sel < 0 && !_hoverValid) target = QwPt{_src.w * 0.5f, _src.h * 0.5f};
    refreshLoupe(target);
    const QwRect r = loupeRect();

    QwCmd bg; bg.kind = QW_RECT; bg.x = r.x; bg.y = r.y; bg.w = r.w; bg.h = r.h;
    bg.color = C().loupeBg; out.push_back(bg);
    QwCmd img; img.kind = QW_IMAGE; img.img = &_loupe;
    img.x = r.x; img.y = r.y; img.w = r.w; img.h = r.h; out.push_back(img);

    QwCmd hx; hx.kind = QW_LINE; hx.x = r.x + r.w * 0.5f; hx.y = r.y;
    hx.x2 = hx.x; hx.y2 = r.y + r.h; hx.color = C().crosshair; hx.r = 1; out.push_back(hx);
    QwCmd hy; hy.kind = QW_LINE; hy.x = r.x; hy.y = r.y + r.h * 0.5f;
    hy.x2 = r.x + r.w; hy.y2 = hy.y; hy.color = C().crosshair; hy.r = 1; out.push_back(hy);

    QwCmd frame; frame.kind = QW_FRAME; frame.x = r.x + 0.5f; frame.y = r.y + 0.5f;
    frame.w = r.w - 1; frame.h = r.h - 1; frame.color = C().ring; out.push_back(frame);

    for (int i = 0; i < 3; i++) {      // grip dots: this box can be dragged
        QwCmd dot; dot.kind = QW_DISC; dot.x = r.x + 8 + i * 5; dot.y = r.y + 8;
        dot.r = 1.6f; dot.color = C().ring; out.push_back(dot);
    }
}

void QwUi::drawSidebar(std::vector<QwCmd>& out) {
    if (!sidebarVisible()) return;
    auto rect = [&](float x, float y, float w, float h, uint32_t c) {
        QwCmd q; q.kind = QW_RECT; q.x = x; q.y = y; q.w = w; q.h = h; q.color = c;
        out.push_back(q);
    };
    auto frame = [&](float x, float y, float w, float h, uint32_t c) {
        QwCmd q; q.kind = QW_FRAME; q.x = x; q.y = y; q.w = w; q.h = h; q.r = 1; q.color = c;
        out.push_back(q);
    };
    auto text = [&](float x, float y, const char* s, float size, uint32_t c, int align) {
        QwCmd q; q.kind = QW_TEXT; q.x = x; q.y = y; q.size = size; q.color = c;
        q.text = s; q.align = align; out.push_back(q);
    };

    rect(_rList.x, _rList.y, _rList.w, _rList.h, C().sideBg);
    QwCmd edge; edge.kind = QW_RECT;
    edge.x = _rList.x + _rList.w - 1; edge.y = _rList.y;
    edge.w = 1; edge.h = _rList.h; edge.color = C().hair;
    out.push_back(edge);

    const int total = (int)_list.size();
    int doneCount = 0;
    for (int i = 0; i < total; i++) doneCount += listDone(i) ? 1 : 0;

    // header: how far along the batch is, and a thin bar that shows the same thing
    char head[128];
    snprintf(head, sizeof head, T("%d of %d done"), doneCount, total);
    text(_rList.x + 14, _rList.y + 12, head, 12.f, C().sideText, 0);
    const float frac = total ? (float)doneCount / (float)total : 0.f;
    const float barX = _rList.x + 14, barY = _rList.y + 32;
    const float barW = std::max(10.f, _rList.w - 28);
    rect(barX, barY, barW, 3, C().sideRowHover);
    if (frac > 0) rect(barX, barY, std::max(3.f, barW * frac), 3, C().sideOk);

    const float rowH = listRowH();
    const float headH = listHeadH();
    const float top = _rList.y + headH;
    const float bottom = _rList.y + _rList.h - 6.f;
    const float thumb = 40.f;

    for (int i = 0; i < total; i++) {
        float y = top + i * rowH - _listScroll;
        if (y + rowH < top || y > bottom) continue;
        const bool cur = (i == _listSel);
        const bool hot = (i == _hoverRow) && !cur;
        const float rowX = _rList.x + 6;
        const float rowW = _rList.w - 12;
        if (cur || hot) rect(rowX, y + 2, rowW, rowH - 4, cur ? C().sideRowSel : C().sideRowHover);
        if (cur) rect(rowX, y + 2, 3, rowH - 4, C().accent);   // which one the canvas holds

        // thumbnail: the file itself, centre-cropped into a square
        const float tx = rowX + 10, ty = y + (rowH - thumb) * 0.5f;
        // Take a pointer, not a copy: the image command keeps pointing at this bitmap
        // until the frame is drawn, and a ternary with a temporary would dangle.
        const bool haveThumb = i < (int)_thumbs.size();
        const Thumb* th = haveThumb ? &_thumbs[i] : nullptr;
        rect(tx, ty, thumb, thumb, C().sideThumbBg);
        if (th && th->state == 1 && th->img.ok()) {
            QwCmd im; im.kind = QW_IMAGE; im.img = &th->img;
            im.x = tx + 1; im.y = ty + 1; im.w = thumb - 2; im.h = thumb - 2;
            out.push_back(im);
        } else if (th && th->state == 2) {
            text(tx + thumb * 0.5f, ty + 12, "?", 14.f, C().sideSub, 1);
        }
        frame(tx, ty, thumb, thumb, cur ? C().accent : C().hair);

        // name, and underneath it either "done" or its place in the queue
        std::string name = listName(i);
        const float textX = tx + thumb + 10;
        const float colW = _rList.x + _rList.w - 30 - textX;
        // Elide from the middle, keeping the extension: the old version swapped three
        // characters for three dots, so a long name never got shorter and this looped
        // forever on files such as "invoice-january_rectified.png".
        if (colW > 10 && textW(name.c_str(), 12.f) > colW) {
            const size_t dot = name.rfind('.');
            std::string base = name, ext;
            if (dot != std::string::npos && dot > 0 && name.size() - dot <= 6) {
                base = name.substr(0, dot);
                ext = name.substr(dot);
            }
            while (base.size() > 1 && textW((base + "..." + ext).c_str(), 12.f) > colW)
                base.pop_back();
            if (base.size() > 1) name = base + "..." + ext;
        }
        text(textX, y + 10, name.c_str(), 12.f, C().sideText, 0);
        char sub[96];
        if (listDone(i)) {
            const int page = pageOfRow(i);
            // The PDF can be in a different order than the list, so say where this row landed
            if (page >= 0) snprintf(sub, sizeof sub, T("done · p.%d"), page + 1);
            else snprintf(sub, sizeof sub, "%s", T("done"));
        } else {
            snprintf(sub, sizeof sub, "%d / %d", i + 1, total);
        }
        text(textX, y + 30, sub, 10.5f, listDone(i) ? C().sideOk : C().sideSub, 0);
        if (listDone(i)) {   // a tick at the right edge, in the same green
            const float cx = _rList.x + _rList.w - 20, cy = y + rowH * 0.5f;
            QwCmd d; d.kind = QW_DISC; d.x = cx; d.y = cy; d.r = 7; d.color = C().sideOk;
            out.push_back(d);
            text(cx, cy - 7, "v", 10.f, 0xFF10220F, 1);
        }
    }
}

void QwUi::toast(const std::string& msg, bool ok) {
    _toastMsg = msg;
    _toastOk = ok;
    _toastAt = nowSec();
    _dirty = true;
}

// A confirmation in the middle of the canvas: dark rounded panel, a green tick when it
// is good news, and a soft fade at the end so it never just blinks out.
void QwUi::drawToast(std::vector<QwCmd>& out) {
    if (_toastMsg.empty()) return;
    const double age = nowSec() - _toastAt;
    if (age < 0) return;
    float a = 1.f;
    const double fade = 0.35;
    if (age > kToastSeconds - fade)
        a = clampf((float)((kToastSeconds - age) / fade), 0.f, 1.f);
    if (a <= 0.01f) return;

    const float size = 15.f;
    const float r = 14.f;
    const float padX = 24.f, padY = 16.f;
    const float tW = textW(_toastMsg.c_str(), size);
    const float icon = _toastOk ? 22.f : 0.f;
    const float gap = _toastOk ? 10.f : 0.f;
    float w = tW + icon + gap + padX * 2;
    w = std::min(w, (float)_w - 80.f);
    const float h = size + padY * 2;

    // Sits a little above the middle: the photo usually fills the centre.
    const float x = ((float)_w - w) * 0.5f;
    const float y = (float)_h * 0.40f;
    const auto A = [&](uint32_t c, int alpha) {
        return (c & 0x00FFFFFFu) | ((uint32_t)(alpha * a) << 24);
    };

    QwCmd shadow; shadow.kind = QW_ROUND;
    shadow.x = x; shadow.y = y + 2; shadow.w = w; shadow.h = h; shadow.r = r;
    shadow.color = 0x33000000;   // a soft drop, so it reads on a white photo too
    out.push_back(shadow);
    QwCmd bg; bg.kind = QW_ROUND;
    bg.x = x; bg.y = y; bg.w = w; bg.h = h; bg.r = r;
    bg.color = A(0x1C1C1E, 235);
    out.push_back(bg);

    float contentW = tW + icon + gap;
    float cx = x + (w - contentW) * 0.5f;
    if (_toastOk) {
        QwCmd disc; disc.kind = QW_DISC;
        disc.x = cx + icon * 0.5f; disc.y = y + h * 0.5f; disc.r = icon * 0.5f;
        disc.color = A(0x30D158, 255);
        out.push_back(disc);
        // The tick is two strokes rather than a glyph so it keeps its shape at any
        // size and does not depend on the font the platform picked.
        const auto tickSeg = [&](float ax, float ay, float bx, float by) {
            QwCmd seg; seg.kind = QW_LINE;
            seg.x = disc.x + ax; seg.y = disc.y + ay;
            seg.x2 = disc.x + bx; seg.y2 = disc.y + by;
            seg.r = 2.2f;
            seg.color = A(0x0A240F, 255);
            out.push_back(seg);
        };
        tickSeg(-4.6f, 0.4f, -1.2f, 3.8f);
        tickSeg(-1.2f, 3.8f, 5.0f, -3.6f);
        cx += icon + gap;
    }
    QwCmd t; t.kind = QW_TEXT;
    t.text = _toastMsg; t.size = size; t.align = 0;
    t.x = cx; t.y = y + (h - size) * 0.5f;
    t.color = A(0xF5F5F7, 255);
    out.push_back(t);
}

void QwUi::wheel(float dy, float x, float y) {
    if (sidebarVisible() && _rList.has(x, y)) {
        const float rowH = listRowH();
        const float viewH = std::max(rowH, _rList.h - listHeadH() - 8.f);
        const float maxScroll = std::max(0.f, (float)_list.size() * rowH - viewH);
        _listScroll = clampf(_listScroll - dy * 56.f, 0.f, maxScroll);
        _dirty = true;
        return;
    }
    if (_chOpen) {
        _chScroll = clampf(_chScroll - dy * 26.f, 0.f,
                           std::max(0.f, (float)_chName.size() * 26.f - _chList.h));
        _dirty = true;
        return;
    }
    if (!_src.ok() || !_rCanvas.has(x, y)) return;
    float s0, ox0, oy0;
    fitParams(s0, ox0, oy0);
    if (s0 <= 0) return;
    float ix = (x - ox0) / s0, iy = (y - oy0) / s0;
    float z = _zoom * std::pow(1.12f, dy);
    _zoom = clampf(z, 0.15f, 12.f);
    float s1, ox1, oy1;
    fitParams(s1, ox1, oy1);
    _panX += (x - ix * s1) - ox1;
    _panY += (y - iy * s1) - oy1;
    char msg[64];
    snprintf(msg, sizeof msg, T("Zoom %.0f%%"), s1 * 100.f);
    setStatus(msg);
    _dirty = true;
}

void QwUi::key(int code, bool shift) {
    if (_chOpen) {
        if (code == QW_KEY_ESC) chooserClose();
        else if (code == QW_KEY_ENTER) chooserAccept();
        return;
    }
    std::string p, e;
    switch (code) {
        case QW_KEY_ENTER:
            if (!applyWarp(p, e)) setStatus(e);
            break;
        case QW_KEY_BACKSPACE:
        case QW_KEY_DELETE:
            if (_sel >= 4 && _sel < 8 && _pts.size() == 4) {
                if (midMoved(_sel - 4)) {
                    pushUndo();
                    _midOff[_sel - 4] = QwPt();
                    setStatus(T("Edge straight again"));
                    _dirty = true;
                    schedulePreview();
                }
                break;
            }
            if (_sel >= 0 && _sel < (int)_pts.size()) {
                _pts.erase(_pts.begin() + _sel);
                _sel = -1;
                pointsChanged();
            }
            break;
        case QW_KEY_R: pushUndo(); _pts.clear(); pointsChanged(); break;
        case QW_KEY_F:
            _zoom = 1.f;
            _panX = _panY = 0;
            setStatus(T("Fitted to window"));
            _dirty = true;
            break;
        case QW_KEY_N: newTask(); break;
        case QW_KEY_O: _req = QW_REQ_OPEN; break;
        case QW_KEY_SAVE_AS: _req = QW_REQ_SAVE_AS; break;
        case QW_KEY_UNDO_SAVE: {
            // One key, both directions: the second press puts back what the first took away.
            std::string ue;
            if (canUndoSave()) { if (!undoSave(ue) && !ue.empty()) setStatus(ue); }
            else if (canRedoSave()) { if (!redoSave(ue) && !ue.empty()) setStatus(ue); }
            else setStatus(T("There is no save to take back"));
            break;
        }
        case QW_KEY_SAVE_TIFF: {
            // The same page list as the PDF button, in the format scanners speak.
            std::string p, e;
            if (!saveTiff(p, e) && !e.empty()) setStatus(e);
            break;
        }
        case QW_KEY_SKIP_DONE: {
            std::string e;
            if (!skipDone(e) && !e.empty()) setStatus(e);
            break;
        }
        case QW_KEY_REDO_ALL: {
            std::string e;
            if (!redoAllBatch(e) && !e.empty()) setStatus(e);
            break;
        }
        case QW_KEY_V: _req = QW_REQ_PASTE; break;
        case QW_KEY_I: detect(); break;
        case QW_KEY_Z: undo(); break;
        case QW_KEY_Q: cycleQuality(); break;
        case QW_KEY_M:
            if (_pts.size() == 4 && anyMidMoved()) {
                pushUndo();
                resetMids();
                setStatus(T("Edges straight again"));
            } else {
                setStatus(T("No bent edges to straighten"));
            }
            break;
        case QW_KEY_LEFT:  nudgePoint(-1, 0, shift ? 10 : 1); break;
        case QW_KEY_RIGHT: nudgePoint(+1, 0, shift ? 10 : 1); break;
        case QW_KEY_UP:    nudgePoint(0, -1, shift ? 10 : 1); break;
        case QW_KEY_DOWN:  nudgePoint(0, +1, shift ? 10 : 1); break;
        // Page operations on the row under the cursor. The same model calls the macOS menu
        // uses; the two windows send them as Alt + arrow / Delete / Z, because they have no
        // page list to click in.
        case QW_KEY_PAGE_UP:
        case QW_KEY_PAGE_DOWN: {
            const int page = selectedPage();
            if (page < 0) { setStatus(T("That row is not in this PDF")); break; }
            const int to = page + (code == QW_KEY_PAGE_UP ? -1 : +1);
            // movePage clamps and refuses a move that changes nothing, so an edge is silent
            // without this line.
            if (!movePage(page, to))
                setStatus(to < 0 ? T("That page is already first") : T("That page is already last"));
            break;
        }
        case QW_KEY_PAGE_OUT: {
            const int page = selectedPage();
            if (page < 0) setStatus(T("That row is not in this PDF"));
            else removePage(page);      // says how many pages are left
            break;
        }
        case QW_KEY_PAGES_BACK:
            if (removedPageCount() == 0) setStatus(T("No pages to bring back"));
            else restorePages();        // says how many came back
            break;
        default: break;
    }
}

// Arrow keys move the selected corner by single pixels, which is how the last
// half pixel before Enter gets set.
bool QwUi::nudgePoint(int dx, int dy, int step) {
    if (_src.ok() && _sel >= 0 && _sel < 8 && _pts.size() == 4) {
        pushUndo();
        const QwPt p = handleAt(_sel);
        setHandle(_sel, p.x + (float)dx * step, p.y + (float)dy * step);
        setStatus(_sel >= 4 ? T("Edge bent a pixel at a time") : T("Nudged a pixel at a time"));
        return true;
    }
    if (_sel < 0 || _sel >= (int)_pts.size() || !_src.ok()) return false;
    pushUndo();
    QwPt p = _pts[_sel];
    p.x += (float)dx * step;
    p.y += (float)dy * step;
    clampPoint(p);
    _pts[_sel] = p;
    pointsChanged();
    _dirty = true;
    return true;
}

// ---------------------------------------------------------------- drawing

void QwUi::build(std::vector<QwCmd>& out) {
    layout();
    out.clear();

    auto rect = [&](float x, float y, float w, float h, uint32_t c) {
        QwCmd c2; c2.kind = QW_RECT; c2.x = x; c2.y = y; c2.w = w; c2.h = h; c2.color = c;
        out.push_back(c2);
    };
    auto frame = [&](float x, float y, float w, float h, uint32_t c) {
        QwCmd c2; c2.kind = QW_FRAME; c2.x = x; c2.y = y; c2.w = w; c2.h = h; c2.color = c; c2.r = 1;
        out.push_back(c2);
    };
    auto text = [&](float x, float y, const char* s, float size, uint32_t c, int align) {
        QwCmd c2; c2.kind = QW_TEXT; c2.x = x; c2.y = y; c2.size = size; c2.color = c;
        c2.text = s; c2.align = align; out.push_back(c2);
    };

    rect(0, 0, (float)_w, (float)_h, C().appBg);
    rect(0, 0, _rCanvas.w, kToolbarH, C().appBg);
    rect(0, kToolbarH - 1, (float)_w, 1, C().hair);

    // canvas
    rect(_rCanvas.x, _rCanvas.y, _rCanvas.w, _rCanvas.h, C().panelBg);
    if (_src.ok()) {
        float s, ox, oy;
        fitParams(s, ox, oy);
        QwCmd c2;
        c2.kind = QW_IMAGE;
        c2.img = &_src;
        c2.x = ox;
        c2.y = oy;
        c2.w = _src.w * s;
        c2.h = _src.h * s;
        out.push_back(c2);

        // The outline follows the edges: two segments through the bend point when an edge is
        // bent, one straight segment when it is not.
        auto edgeLine = [&](float x1, float y1, float x2, float y2) {
            QwCmd ln; ln.kind = QW_LINE; ln.x = x1; ln.y = y1; ln.x2 = x2; ln.y2 = y2;
            ln.color = C().accent; ln.r = 1.6f; out.push_back(ln);
        };
        if (_pts.size() == 4) {
            for (int e = 0; e < 4; ++e) {
                const QwPt& a = _pts[(size_t)e];
                const QwPt& b = _pts[(size_t)((e + 1) % 4)];
                float ax, ay, bx, by;
                imgToScreen(a.x, a.y, ax, ay);
                imgToScreen(b.x, b.y, bx, by);
                if (midMoved(e)) {
                    QwPt m;
                    midPoint(e, m);
                    float mx, my;
                    imgToScreen(m.x, m.y, mx, my);
                    edgeLine(ax, ay, mx, my);
                    edgeLine(mx, my, bx, by);
                } else {
                    edgeLine(ax, ay, bx, by);
                }
            }
        } else {
            for (size_t i = 0; i + 1 < _pts.size(); ++i) {
                float x1, y1, x2, y2;
                imgToScreen(_pts[i].x, _pts[i].y, x1, y1);
                imgToScreen(_pts[i + 1].x, _pts[i + 1].y, x2, y2);
                edgeLine(x1, y1, x2, y2);
            }
        }

        // handles; the selected one wears an accent halo so a drag has an obvious target
        for (size_t i = 0; i < _pts.size(); ++i) {
            float sx, sy;
            imgToScreen(_pts[i].x, _pts[i].y, sx, sy);
            bool sel = ((int)i == _sel);
            if (sel) {
                QwCmd halo; halo.kind = QW_RING; halo.x = sx; halo.y = sy;
                halo.r = 11.f; halo.x2 = 1.4f; halo.color = C().accent;
                out.push_back(halo);
            }
            QwCmd ring; ring.kind = QW_RING; ring.x = sx; ring.y = sy;
            ring.r = sel ? 10.f : 9.f; ring.x2 = 2.5f; ring.color = C().ring;
            out.push_back(ring);
            QwCmd disc; disc.kind = QW_DISC; disc.x = sx; disc.y = sy;
            disc.r = sel ? 6.5f : 5.f; disc.color = C().accent;
            out.push_back(disc);
        }

        // Bend points: small hollow rings, drawn after the corners so they read as secondary,
        // and a filled one once that edge has been bent.
        if (_pts.size() == 4) {
            for (int e = 0; e < 4; ++e) {
                QwPt m;
                midPoint(e, m);
                float sx, sy;
                imgToScreen(m.x, m.y, sx, sy);
                const bool sel = (_sel == 4 + e);
                if (sel) {
                    QwCmd halo; halo.kind = QW_RING; halo.x = sx; halo.y = sy;
                    halo.r = 9.f; halo.x2 = 1.2f; halo.color = C().accent;
                    out.push_back(halo);
                }
                QwCmd ring; ring.kind = QW_RING; ring.x = sx; ring.y = sy;
                ring.r = sel ? 6.5f : 6.f; ring.x2 = 1.6f;
                ring.color = midMoved(e) ? C().accent : C().ring;
                out.push_back(ring);
                if (midMoved(e)) {
                    QwCmd dot; dot.kind = QW_DISC; dot.x = sx; dot.y = sy;
                    dot.r = 2.4f; dot.color = C().accent;
                    out.push_back(dot);
                }
            }
        }

        // Four corner brackets around the point the magnet just landed on. It answers
        // "did that snap?" at a glance -- no line of text, nothing to dismiss -- and
        // expires by itself a second later, so it never turns into clutter.
        if (_snapMark >= 0 && _snapMark < (int)_pts.size()) {
            float sx, sy;
            imgToScreen(_pts[_snapMark].x, _pts[_snapMark].y, sx, sy);
            const float R = 13.f, arm = 5.f;
            const float dir[4][2] = {{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}};
            for (int k = 0; k < 4; k++) {
                const float cx = sx + dir[k][0] * R, cy = sy + dir[k][1] * R;
                QwCmd h; h.kind = QW_LINE; h.color = C().accent; h.r = 2.f;
                h.x = cx; h.y = cy;
                h.x2 = cx - dir[k][0] * arm; h.y2 = cy;
                out.push_back(h);
                QwCmd v = h;
                v.x2 = cx; v.y2 = cy - dir[k][1] * arm;
                out.push_back(v);
            }
        }
    } else {
        float cx = _rCanvas.x + _rCanvas.w * 0.5f, cy = _rCanvas.y + _rCanvas.h * 0.5f;
        text(cx, cy - 30, T("Click Open (Ctrl+O) in the top-left corner to pick an image"), 15, C().panelSub, 1);
        text(cx, cy, T("You can also pass an image path as a launch argument"), 13, C().panelSub, 1);
    }

    // preview panel on the right
    float px = _rPanel.x, py = _rPanel.y;
    rect(px, py, _rPanel.w, _rPanel.h, C().panelBg);
    rect(px - 1, py, 1, _rPanel.h, C().panelEdge);
    text(px + 14, py + 10, T("Preview"), 12, C().panelText, 0);

    if (_hasPrev && _prev.ok()) {
        float availW = _rPanel.w - 28.f, availH = _rPanel.h - 90.f;
        float s = std::min(availW / _prev.w, availH / _prev.h);
        s = std::min(s, 3.f);
        QwCmd c2;
        c2.kind = QW_IMAGE;
        c2.img = &_prev;
        c2.w = _prev.w * s;
        c2.h = _prev.h * s;
        c2.x = px + (_rPanel.w - c2.w) * 0.5f;
        c2.y = py + 34 + (availH - c2.h) * 0.5f;
        out.push_back(c2);
    } else {
        float cx = px + _rPanel.w * 0.5f, cy = py + _rPanel.h * 0.5f;
        text(cx, cy - 8, _src.ok() ? T("Preview appears once four corners are set") : T("No image yet"), 12, C().panelSub, 1);
    }

    // toolbar buttons
    struct B { QwRect r; const char* label; int id; bool disabled; } bs[] = {
        {_rOpen, T("Open"), 0, false}, {_rPaste, T("Paste"), 1, false}, {_rNew, T("New"), 2, false},
        {_rDetect, T("Detect"), 3, false}, {_rSnap, snapLabel(), 4, !_src.ok()},
        {_rRefine, refineLabel(), 13, false},
        {_rEnh, enhanceLabel(), 11, false},
        {_rWarp, T("Warp"), 5, _pts.size() != 4},
        {_rPdf, T("PDF"), 12, _pts.size() != 4 && !_lastOut.ok()},
        {_rClear, T("Clear"), 6, _pts.empty()}, {_rFit, T("Fit"), 7, !_src.ok()},
    };
    char ratioLabel[64];
    snprintf(ratioLabel, sizeof ratioLabel, T("Ratio: %s"), T(kRatioNames[_ratioIdx]));

    for (auto& b : bs) {
        // Snap is a toggle: it stays lit while the magnet is on.
        const bool lit = (b.id == 4 && _snapOn && !b.disabled);
        uint32_t bg = lit ? C().accent : ((_hoverBtn == b.id && !b.disabled) ? C().btnHover : C().btnBg);
        rect(b.r.x, b.r.y, b.r.w, b.r.h, bg);
        frame(b.r.x, b.r.y, b.r.w, b.r.h, lit ? C().accent : C().btnBorder);
        text(b.r.x + b.r.w * 0.5f, b.r.y + (b.r.h - 12) * 0.5f, b.label, 12,
             b.disabled ? C().btnTextOff : (lit ? 0xFFFFFFFFu : C().btnText), 1);
    }
    rect(_rRatio.x, _rRatio.y, _rRatio.w, _rRatio.h,
         _hoverBtn == 8 ? C().btnHover : C().btnBg);
    frame(_rRatio.x, _rRatio.y, _rRatio.w, _rRatio.h, C().btnBorder);
    text(_rRatio.x + _rRatio.w * 0.5f, _rRatio.y + (_rRatio.h - 12) * 0.5f, ratioLabel, 12,
         C().btnText, 1);

    // language toggle
    rect(_rLang.x, _rLang.y, _rLang.w, _rLang.h, _hoverBtn == 9 ? C().btnHover : C().btnBg);
    frame(_rLang.x, _rLang.y, _rLang.w, _rLang.h, C().btnBorder);
    text(_rLang.x + _rLang.w * 0.5f, _rLang.y + (_rLang.h - 12) * 0.5f,
         qwOtherLanguageLabel(), 12, C().btnText, 1);

    // theme toggle
    rect(_rTheme.x, _rTheme.y, _rTheme.w, _rTheme.h, _hoverBtn == 10 ? C().btnHover : C().btnBg);
    frame(_rTheme.x, _rTheme.y, _rTheme.w, _rTheme.h, C().btnBorder);
    text(_rTheme.x + _rTheme.w * 0.5f, _rTheme.y + (_rTheme.h - 12) * 0.5f,
         T(qwThemeModeName()), 12, C().btnText, 1);

    // Hairline rules: the toolbar reads in groups instead of one long ribbon of buttons.
    for (int i = 0; i < 2; i++)
        if (_sepX[i] > 0) rect(_sepX[i], _sepY, 1, _sepH, C().btnBorder);

    // status bar
    rect(0, (float)_h - kStatusH, (float)_w, kStatusH, C().appBg);
    rect(0, (float)_h - kStatusH, (float)_w, 1, C().hair);

    // The right end of the status bar is a standing readout -- the output size and the zoom
    // -- so those two never depend on remembering a message that has already scrolled away.
    // The left end stays the transient message, and is clipped so it cannot run underneath.
    char chip[96] = {0};
    if (_src.ok()) {
        char zoom[32];
        // Report the real zoom -- one image pixel per screen pixel is 100% -- so this number
        // means the same thing on every front end.
        float zs = 1.f, zx, zy;
        fitParams(zs, zx, zy);
        snprintf(zoom, sizeof zoom, T("Zoom %.0f%%"), zs * 100.f);
        if (_pts.size() == 4) {
            int ow, oh;
            outSize(ow, oh);
            snprintf(chip, sizeof chip, T("Output %d × %d"), ow, oh);
            strncat(chip, "  ·  ", sizeof chip - strlen(chip) - 1);
        }
        strncat(chip, zoom, sizeof chip - strlen(chip) - 1);
    }
    const float chipW = textW(chip, 11.5f);
    text((float)_w - 12, (float)_h - kStatusH + 6, chip, 11.5f, C().muted, 2);

    const float room = (float)_w - 24 - chipW - 16;
    std::string left = _status;
    if (textW(left.c_str(), 11.5f) > room) {
        // Trim to the longest prefix that still fits, on a UTF-8 boundary. Binary search
        // because every measurement can be a device round trip on Windows.
        std::vector<size_t> bounds{0};
        for (size_t i = 0; i < left.size();) {
            const unsigned char b = (unsigned char)left[i];
            i += (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3
               : (b & 0xF8) == 0xF0 ? 4 : 1;
            bounds.push_back(std::min(i, left.size()));
        }
        size_t lo = 0, hi = bounds.size() - 1;
        while (lo < hi) {
            const size_t mid = (lo + hi + 1) / 2;
            const std::string probe = left.substr(0, bounds[mid]) + "…";
            if (textW(probe.c_str(), 11.5f) <= room) lo = mid;
            else hi = mid - 1;
        }
        left = left.substr(0, bounds[lo]) + "…";
    }
    text(12, (float)_h - kStatusH + 6, left.c_str(), 11.5f, C().muted, 0);

    drawLoupe(out);
    drawSidebar(out);
    if (_chOpen) chooserDraw(out);
    drawToast(out);   // last, so nothing paints over it
}

// ---------------------------------------------------------------- built-in file picker


void QwUi::chooserOpen() {
    namespace fs = std::filesystem;
    if (_chDir.empty()) {
        std::error_code ec;
        fs::path p = _path.empty() ? fs::current_path(ec) : pathFromUtf8(_path).parent_path();
        _chDir = p.empty() ? "." : pathToUtf8(p);
    }
    _chOpen = true;
    _chSel = -1;
    _chScroll = 0;
    chooserRefresh();
}

void QwUi::chooserClose() {
    _chOpen = false;
    _dirty = true;
}

void QwUi::chooserRefresh() {
    namespace fs = std::filesystem;
    _chName.clear();
    _chDirFlag.clear();
    std::error_code ec;
    if (!fs::is_directory(pathFromUtf8(_chDir), ec)) {
        // Folder is gone: fall back to the parent folder or the current one
        fs::path p = pathFromUtf8(_chDir);
        _chDir = p.parent_path().empty() ? "." : pathToUtf8(p.parent_path());
    }
    std::vector<std::pair<std::string, bool>> items;
    fs::directory_iterator it(pathFromUtf8(_chDir), fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::string name = pathToUtf8(it->path().filename());
        if (name.empty() || name[0] == '.') continue;
        bool isDir = it->is_directory(ec);
        if (!isDir && !isImageName(name)) continue;
        items.emplace_back(name, isDir);
        if (items.size() > 400) break;
    }
    std::sort(items.begin(), items.end(), [](const std::pair<std::string, bool>& a,
                                             const std::pair<std::string, bool>& b) {
        if (a.second != b.second) return a.second;
        return a.first < b.first;
    });
    for (auto& it2 : items) {
        _chName.push_back(it2.first);
        _chDirFlag.push_back(it2.second);
    }
    _chScroll = 0;
    _dirty = true;
}

void QwUi::chooserAccept() {
    if (_chSel < 0 || _chSel >= (int)_chName.size() || _chDirFlag[_chSel]) return;
    std::string full = _chDir + "/" + _chName[_chSel];
    std::error_code ec;
    if (!fs::exists(pathFromUtf8(full), ec)) {
        note(T("That file is gone; the list has been refreshed"));
        chooserRefresh();
        return;
    }
    std::string err;
    if (!loadFile(full.c_str(), err)) { note(err); return; }
    _chOpen = false;
}

void QwUi::chooserOpenFolder() {
    std::string err;
    if (!openFolder(_chDir, err)) { note(err); return; }
    _chOpen = false;
    _dirty = true;
}

void QwUi::chooserDraw(std::vector<QwCmd>& out) {
    auto rect = [&](float x, float y, float w, float h, uint32_t c) {
        QwCmd q; q.kind = QW_RECT; q.x = x; q.y = y; q.w = w; q.h = h; q.color = c;
        out.push_back(q);
    };
    auto frame = [&](float x, float y, float w, float h, uint32_t c) {
        QwCmd q; q.kind = QW_FRAME; q.x = x; q.y = y; q.w = w; q.h = h; q.color = c; q.r = 1;
        out.push_back(q);
    };
    auto text = [&](float x, float y, const char* s, float size, uint32_t c, int align) {
        QwCmd q; q.kind = QW_TEXT; q.x = x; q.y = y; q.size = size; q.color = c;
        q.text = s; q.align = align; out.push_back(q);
    };

    // Translucent scrim (back ends alpha-blend it)
    rect(0, 0, (float)_w, (float)_h, 0xB0000000);

    float pw = clampf(_w * 0.62f, 460.f, 780.f);
    float ph = clampf(_h * 0.66f, 320.f, 620.f);
    _chPanel = {(_w - pw) * 0.5f, (_h - ph) * 0.5f, pw, ph};
    rect(_chPanel.x, _chPanel.y, _chPanel.w, _chPanel.h, C().chooserBg);
    frame(_chPanel.x, _chPanel.y, _chPanel.w, _chPanel.h, C().panelEdge);

    text(_chPanel.x + 16, _chPanel.y + 12, T("Open image"), 13, C().chooserText, 0);
    text(_chPanel.x + 16, _chPanel.y + 32, _chDir.c_str(), 11, C().muted, 0);

    float btnH = 26, py = _chPanel.y + _chPanel.h - 12 - btnH;
    _chUp = {_chPanel.x + 16, py, 12 + textW(T("Up"), 12) + 14, btnH};
    _chAll = {_chUp.x + _chUp.w + 8, py, 12 + textW(T("All in folder"), 12) + 14, btnH};
    float openW = 12 + textW(T("Open"), 12) + 14;
    float cancelW = 12 + textW(T("Cancel"), 12) + 14;
    _chOpenBtn = {_chPanel.x + _chPanel.w - 16 - openW - 8 - cancelW, py, openW, btnH};
    _chCancel = {_chPanel.x + _chPanel.w - 16 - cancelW, py, cancelW, btnH};

    _chList = {_chPanel.x + 12, _chPanel.y + 54, _chPanel.w - 24, py - 10 - (_chPanel.y + 54)};
    rect(_chList.x, _chList.y, _chList.w, _chList.h, C().loupeBg);

    int rows = (int)(_chList.h / 26.f);
    int first = (int)(_chScroll / 26.f);
    for (int i = first; i < (int)_chName.size() && i < first + rows + 1; ++i) {
        float y = _chList.y + i * 26.f - _chScroll;
        if (y + 26 < _chList.y || y > _chList.y + _chList.h) continue;
        if (i == _chSel) rect(_chList.x, y, _chList.w, 26, C().chooserRow);
        std::string label = _chDirFlag[i] ? ("[ ] " + _chName[i]) : _chName[i];
        text(_chList.x + 10, y + 6, label.c_str(), 12,
             _chDirFlag[i] ? 0xFFB9D8FF : C().chooserText, 0);
    }
    if (_chName.empty())
        text(_chList.x + _chList.w * 0.5f, _chList.y + _chList.h * 0.5f - 8,
             T("No images in this folder"), 12, C().panelSub, 1);

    text(_chUp.x + _chUp.w * 0.5f, _chUp.y + 5, T("Up"), 12, C().chooserText, 1);
    frame(_chUp.x, _chUp.y, _chUp.w, _chUp.h, C().btnBorder);
    text(_chAll.x + _chAll.w * 0.5f, _chAll.y + 5, T("All in folder"), 12, C().chooserText, 1);
    frame(_chAll.x, _chAll.y, _chAll.w, _chAll.h, C().btnBorder);
    text(_chOpenBtn.x + _chOpenBtn.w * 0.5f, _chOpenBtn.y + 5, T("Open"), 12, 0xFFFFFFFF, 1);  // on the accent fill
    rect(_chOpenBtn.x, _chOpenBtn.y, _chOpenBtn.w, _chOpenBtn.h, C().accent);
    text(_chCancel.x + _chCancel.w * 0.5f, _chCancel.y + 5, T("Cancel"), 12, C().chooserText, 1);
    frame(_chCancel.x, _chCancel.y, _chCancel.w, _chCancel.h, C().btnBorder);
}
