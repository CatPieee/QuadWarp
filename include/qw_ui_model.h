// QuadWarp -- platform-independent UI model.
//
// Everything about "what the window contains and what a click does" lives here, away
// from the system APIs, so each front end only has two jobs: feed events in, draw the
// commands that come out.
//
//   macOS   -> src/qw_ui.mm          (AppKit, native)
//   Windows -> src/ui_win32.cpp      (Win32 + GDI, no dependencies)
//   Linux   -> src/ui_linux.cpp      (X11 + FreeType, no dependencies)
//
// Coordinates: window client area, origin top-left, y pointing down, in pixels.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "qw_core.h"
#include "qw_snap.h"
#include "qw_io.h"   // QwQuality: the saving presets
#include "qw_refine.h"  // QwRefineResult: the pipeline both saves run

// ---- draw commands ----
enum QwDrawKind {
    QW_RECT = 0,    // filled rectangle
    QW_FRAME,       // rectangle outline, no fill
    QW_LINE,        // segment (x,y)->(x2,y2), r is the width
    QW_DISC,        // filled circle
    QW_RING,        // ring, r is the radius, x2 the width
    QW_IMAGE,       // bitmap scaled into (x,y,w,h)
    QW_ROUND,       // filled rectangle with rounded corners, r is the radius
    QW_TEXT         // text, align: 0 left 1 centre 2 right
};

struct QwCmd {
    int kind = QW_RECT;
    float x = 0, y = 0, w = 0, h = 0;
    float x2 = 0, y2 = 0;
    float r = 1;
    uint32_t color = 0xFF000000;   // 0xAARRGGBB
    const Img* img = nullptr;
    int align = 0;
    float size = 12;
    std::string text;
};

// ---- platform-neutral keys ----
enum QwKey {
    QW_KEY_NONE = 0,
    QW_KEY_ENTER, QW_KEY_ESC, QW_KEY_BACKSPACE, QW_KEY_DELETE,
    QW_KEY_R, QW_KEY_F, QW_KEY_N, QW_KEY_O, QW_KEY_V, QW_KEY_I,
    QW_KEY_LEFT, QW_KEY_RIGHT, QW_KEY_UP, QW_KEY_DOWN, QW_KEY_Z, QW_KEY_Q, QW_KEY_M,
    // Page operations on the row under the cursor. macOS drives these from Process ▸ Pages;
    // the two windows have no page list, so they send them as Alt + arrow / Delete / Z.
    QW_KEY_PAGE_UP, QW_KEY_PAGE_DOWN, QW_KEY_PAGE_OUT, QW_KEY_PAGES_BACK,
    QW_KEY_SAVE_AS, QW_KEY_UNDO_SAVE, QW_KEY_SAVE_TIFF,
    // The two deliberate batch moves: take the ticks off everything and start over, or step past
    // the rows already done without touching them.
    QW_KEY_REDO_ALL, QW_KEY_SKIP_DONE
};

// ---- requests the back end has to serve ----
enum QwRequest {
    QW_REQ_NONE = 0,
    QW_REQ_OPEN = 1,    // show an open-file dialog
    QW_REQ_PASTE = 2,   // take the image from the clipboard
    QW_REQ_SAVE_AS = 3  // show a save dialog, then call saveAs()
};

struct QwPt { float x = 0, y = 0; };
struct QwRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool has(float px, float py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

class QwUi {
public:
    QwUi();
    // Text width measurement supplied by the back end (UTF-8, font size)
    typedef float (*MeasureFn)(void* ctx, const char* utf8, float size);
    void setMeasure(MeasureFn fn, void* ctx) { _measure = fn; _mctx = ctx; }

    void resize(int w, int h);
    void tick();                              // call from a timer: runs the debounced preview
    void build(std::vector<QwCmd>& out);      // fill the draw commands for this frame
    bool redrawPending() { bool r = _dirty; _dirty = false; return r; }

    // -- state
    bool loadFile(const char* pathUtf8, std::string& err);
    void setImage(Img&& img, const std::string& outBase, const std::string& fromPath);
    void newTask();
    bool hasImage() const { return _src.ok(); }
    int pointCount() const { return (int)_pts.size(); }

    // -- a list of images to work through (multi-select, or a whole folder)
    bool openList(const std::vector<std::string>& paths, std::string& err);
    bool openFolder(const std::string& dirUtf8, std::string& err);
    int listCount() const { return (int)_list.size(); }
    std::string listName(int i) const;
    bool listDone(int i) const;
    bool listThumbReady(int i) const;    // thumbnail decoded, tests and front ends
    int listSel() const { return _listSel; }
    bool selectIndex(int i, std::string& err);
    bool selectNext(std::string& err);
    bool selectPrev(std::string& err);
    // Next row that is not done yet, forward only; says how many it stepped over.
    bool skipDone(std::string& err);
    // Every row back in the queue: ticks cleared, page list cleared, row one selected.
    bool redoAllBatch(std::string& err);
    bool sidebarVisible() const { return _list.size() > 1; }
    float sidebarWidth() const { return sidebarVisible() ? 236.f : 0.f; }
    float listRowH() const { return 56.f; }        // one row: thumbnail, name, state
    float listHeadH() const { return 52.f; }       // title + progress bar

    // -- events
    void mouseMove(float x, float y);
    // `cmd` is Cmd on macOS and Ctrl elsewhere: held down it inverts the magnet for that
    // one point, so a corner can be placed freely without switching the magnet off.
    void mouseDown(float x, float y, bool right, bool cmd);
    void mouseDrag(float x, float y, bool cmd = false);
    void mouseUp(float x, float y);
    void wheel(float dy, float x, float y);
    void key(int code, bool ctrl);
    void suppressNextClick() { _suppressClick = true; }

    // Magnetic corners: while a point is dragged it jumps to the nearest strong corner.
    void setSnap(bool on);
    bool snapOn() const { return _snapOn; }

    // Document cleanup, applied to the warped result: Original, Grayscale, Black & white,
    // Shadow off. Both the preview and the file that gets written go through it, so what
    // you see in the panel is what lands on disk.
    // Geometry after the warp: Off, Straighten (rotate out the residual skew), Straighten + trim
    // (then cut the uniform border). Runs before the cleanup, so the filters see the final page.
    void setRefine(int mode);
    int refine() const { return _refine; }
    void cycleRefine();
    const char* refineLabel() const;   // "Refine: Off" ... on the toolbar button
    // PDF sheet: QW_PDF_FIT / QW_PDF_A4 / QW_PDF_LETTER from qw_pdf.h.
    void setPdfSize(int size);
    int pdfSize() const { return _pdfSize; }

    void setEnhance(int mode);
    int enhance() const { return _enh; }
    void cycleEnhance();
    const char* enhanceLabel() const;   // "Enhance: Original" ... on the toolbar button
    // Saving preset: how hard JPEG is squeezed (92 / 82 / 70). Lossless formats ignore it.
    void setQuality(int quality);
    int quality() const { return _quality; }
    void cycleQuality();
    const char* qualityLabel() const;   // "Quality: Balanced"
    // Resolution written into files and used for PDF page size: 150 / 200 / 300 / 400 / 600.
    void setDpi(int dpi);
    int dpi() const { return _dpi; }
    // The pages the PDF is built from, in order: everything this run wrote, minus what the
    // user dropped, in whatever order they left it. Removing a page never touches the file.
    int pageCount() const { return (int)_results.size(); }
    const std::string* pageAt(int i) const {
        return (i >= 0 && i < (int)_results.size()) ? &_results[(size_t)i] : nullptr;
    }
    bool removePage(int i);            // out of the PDF, the file stays where it is
    bool movePage(int from, int to);   // to = where it should end up, not an offset
    int removedPageCount() const { return (int)_removed.size(); }
    void restorePages();               // put back everything removed, in its old places
    // Which page belongs to this list row: the result recorded for it, if it is still in the
    // PDF. -1 for a row that was never saved, or whose page has been taken out.
    int pageOfRow(int row) const;
    int selectedPage() const { return pageOfRow(_listSel); }
    // One PDF of everything this run produced, in list order: the finished pages of the
    // batch followed (or replaced) by the result of the current image.
    bool savePdf(std::string& savedPath, std::string& err);
    // The same page list as one TIFF: what a scanner hands over, and what a client who asks for
    // "the scan" usually means. Written by our own encoder, so the bytes are the same everywhere.
    bool saveTiff(std::string& savedPath, std::string& err);
    // Save to a path someone picked: the same pixels Save produces, with the name and format
    // taken from the path. ".pdf" writes a one-page PDF on this session's sheet size.
    bool saveAs(const std::string& targetUtf8, std::string& err);
    // Take the last save back, and put it back again. The result file is moved aside rather than
    // deleted, so nothing a person could not recover is ever destroyed.
    bool undoSave(std::string& err);
    bool redoSave(std::string& err);
    bool canUndoSave() const;
    bool canRedoSave() const;
    // Pick up the job left in this folder last time: the same pages in the same order, the ones
    // still on disk. False when there is no job for the folder, or nothing of it is left.
    bool continueJob(const std::string& dirUtf8, std::string& err);
    bool hasJobFor(const std::string& dirUtf8) const;
    // Pull a point, in image pixels, onto the nearest strong corner. Returns whether it
    // moved. `invert` flips the toggle for this one call (the Cmd/Ctrl override).
    bool snapPointToCorner(float& ix, float& iy, bool invert = false) const;
    // How long the magnet may hold a dragged point against a pointer that keeps moving
    // before it lets go for the rest of that drag. 0 releases as soon as the pointer is
    // seen fighting; tests use it to avoid sleeping.
    void setSnapFightDelay(double sec);
    bool snapLetGo() const { return _snapFight.released; }   // the magnet gave up on this drag
    // The corner the magnet is holding (or held a moment ago), for the little brackets
    // that answer "did that snap?" without a line of text. -1 when nothing is marked.
    int snapMark() const;

    // One corner, in image pixels. Empty (0,0) when the index is out of range.
    QwPt pointAt(int i) const;

    // -- eight handles: four corners (0..3) and one bend point per edge (4..7: top, right,
    // bottom, left). A bend point is kept as an offset from the plain midpoint of its edge, so
    // moving a corner takes the bend with it instead of leaving it behind in image space.
    static int handleCountTotal() { return 8; }
    QwPt handleAt(int i) const;                 // image pixels, corners and bend points alike
    void setHandle(int i, float ix, float iy);  // clamp inside the image, redraw, re-preview
    bool midMoved(int edge) const;              // edge 0..3: is this edge bent?
    bool anyMidMoved() const;
    void resetMids();                           // all four edges straight again
    int selection() const { return _sel; }      // 0..7, or -1

    // Image pixels to view pixels and back, through the current fit and zoom. Front ends
    // and tests both need this, and neither should have to re-derive the fit by hand.
    void imgToScreen(float ix, float iy, float& sx, float& sy) const;
    void screenToImg(float sx, float sy, float& ix, float& iy) const;

    void note(const std::string& s) { setStatus(s); }
    // A short confirmation over the canvas: rounded, translucent, fades out on its own.
    void toast(const std::string& msg, bool ok = false);

    // The last successful warp, kept in memory so a front end can hand it to the
    // clipboard without going back to the file it just wrote.
    bool hasResult() const { return _lastOut.ok(); }
    const Img& lastResult() const { return _lastOut; }
    // Built-in file picker: used where there is no system dialog (Linux);
    // Windows and macOS use the native one instead.
    void chooserOpen();
    void chooserClose();
    void chooserRefresh();
    void chooserAccept();
    void chooserDraw(std::vector<QwCmd>& out);
    void chooserOpenFolder();         // take every image in the current folder
    bool chooserActive() const { return _chOpen; }

    int takeRequest();
    bool applyWarp(std::string& savedPath, std::string& err);
    const char* status() const { return _status.c_str(); }
    std::string title() const;   // "page1.jpg — QuadWarp", or just "QuadWarp"
    std::string suggestedName(const char* ext) const;   // default file name for a save dialog
    int windowW() const { return _w; }
    int windowH() const { return _h; }

    // Recompute the control rectangles (needed after a label changes width).
    void layout();

    void pushUndo();          // snapshot the corners before they change
    bool undo();              // Ctrl+Z: back to the previous set of corners
    bool nudgePoint(int dx, int dy, int step = 1);   // arrow keys, 1 px (x10 with Shift)
    QwRect loupeRect();      // where the magnifier currently sits (tests and front ends)
    bool loupeVisible() const;

private:
    void fitParams(float& scale, float& ox, float& oy) const;
    int hitPoint(float sx, float sy) const;
    void addPoint(float sx, float sy, bool cmd);
    void clampPoint(QwPt& p) const;
    void detect();
    void rebuildCorners();                      // Harris map for the current image
    void outSize(int& ow, int& oh) const;
    void pointsChanged();
    void schedulePreview();
    void refreshPreview();
    void markSnap(int idx);           // remember where the magnet landed, for the brackets
    float textW(const char* utf8, float size) const;
    const char* snapLabel() const;    // "Snap: On" / "Snap: Off" on the toolbar button


    void setStatus(std::string s);
    bool quad(float q[8]) const;
    void midPoint(int edge, QwPt& out) const;      // where that edge's bend point sits now
    bool mesh(float q[8], float m[8]) const;       // corners plus the four bend points
    void drawSidebar(std::vector<QwCmd>& out);
    void drawToast(std::vector<QwCmd>& out);
    void drawLoupe(std::vector<QwCmd>& out);
    void refreshLoupe(const QwPt& target);
    void saveLoupeSpot();
    int listRowAt(float x, float y) const;
    void revealRow(int i);
    void advanceAfterSave();
    void ensureThumbs();      // decode at most a few missing thumbnails per tick
    void clearThumbs();

    Img _src;              // source image
    Img _prevSrc;          // downscaled source for the preview
    Img _prev;             // preview result
    Img _lastOut;          // last warped image, for "copy the result"
    std::string _toastMsg;
    bool _toastOk = false;
    double _toastAt = 0;
    std::string _path;     // source path, empty when the image came from the clipboard
    std::string _outBase;  // export name without extension
    std::string _status;

    Img _loupe;            // magnified 18 x 18 patch, rebuilt when the target moves
    QwPt _loupeAt;         // target it was built for (image pixels)
    bool _loupeBuilt = false;
    float _loupeOffX = 0, _loupeOffY = 0;   // offset from the default bottom-right spot
    bool _loupePlaced = false;

    std::vector<std::string> _list;   // batch: files to work through, in list order
    std::vector<char> _listDone;
    std::vector<std::string> _results;   // files this session wrote, in the order it wrote them
    // Which page each row stands for, kept by the three edits (save / remove / move) so that
    // drawing a row does not have to ask the ledger and hit the disk once per frame.
    std::vector<int> _rowPage;
    // The last result written in this session, so it can be taken back: where it went, what it
    // came from, which row it ticked and which page it took.
    std::string _lastSaved, _lastSavedSrc;
    int _lastSavedRow = -1;
    int _lastSavedPage = -1;
    void recomputeRowPages();
    void writeJob();
    void applyHabitFor(const std::string& dirUtf8);   // pull a folder's paper/quality/dpi in
    void saveHabit();                                // and put the current three back                // the page list, next to the ledger
    bool collectOutputPages(std::vector<Img>& out);   // what PDF and TIFF are built from
    std::string outputPathFor(const char* ext);       // <base>_scanned.<ext>, never overwriting
    std::string _jobNote;           // "Continued the job you left", re-said once the row is picked
    // The folder's own paper/quality/dpi: applied when a folder is opened, written back whenever
    // one of the three is changed. _habitDir empty means no folder has been opened yet.
    std::string _habitDir;
    std::string _habitNote;         // "This folder: A4 · Balanced · 300 dpi", said once per folder
    bool renderOut(Img& out, QwRefineResult& refined, std::string& err);
    void rememberCrop();            // the corners this file was left with, into the ledger
    std::vector<std::pair<int, std::string>> _removed;   // pages taken out of the PDF, with their place
    struct Thumb { Img img; int state = 0; };   // 0 not tried, 1 ready, 2 unreadable
    std::vector<Thumb> _thumbs;
    int _hoverRow = -1;
    int _listSel = -1;
    float _listScroll = 0;
    QwRect _rList;

    QwCorners _corners;      // magnetic snap target map, rebuilt per image
    bool _snapOn = true;
    int _enh = 0;             // QwEnhance mode for the output
    int _refine = 0;          // QwRefine mode: straighten and trim before the cleanup
    int _pdfSize = 1;         // QwPdfSize for the export: A4 by default
    int _dpi = 300;           // scan resolution written into files and used for PDF pages
    int _quality = QW_QUAL_HIGH;   // saving preset, only JPEG responds
    QwSnapFight _snapFight;  // gives up on the magnet when the pointer keeps fighting it
    int _snapMark = -1;      // the corner the magnet just landed on, for the brackets
    double _snapMarkAt = 0;  // when that happened; the brackets fade out on their own

    std::vector<QwPt> _pts;
    QwPt _midOff[4];                  // bend of each edge: offset from its midpoint, image px
    QwPt _hoverImg;                 // pointer in image pixels, for the magnifier
    bool _hoverValid = false;
    int _sel = -1, _drag = -1;      // -1 none, -2 panning the view, -3 dragging the magnifier
    float _dragX = 0, _dragY = 0;

    float _zoom = 1.0f, _panX = 0, _panY = 0;
    std::vector<std::vector<QwPt>> _undo;
    std::vector<std::array<QwPt, 4>> _undoMid;   // undo keeps the bends in step with the corners

    QwRect _rOpen, _rPaste, _rNew, _rDetect, _rSnap, _rWarp, _rClear, _rFit, _rRatio, _rLang, _rTheme;
    QwRect _rEnh, _rPdf, _rRefine;   // cleanup cycle, PDF export, geometry cycle
    float _sepX[2] = {0.f, 0.f};   // the two vertical rules that group the toolbar
    float _sepY = 0.f, _sepH = 0.f;
    QwRect _rCanvas, _rPanel;
    int _hoverBtn = -1, _pressBtn = -1;

    int _w = 1240, _h = 840;
    int _ratioIdx = 0;
    bool _hasPrev = false;
    bool _dirty = true;
    bool _suppressClick = false;
    bool _previewDirty = false;
    bool _previewOn = true;
    double _previewAt = 0;
    int _req = QW_REQ_NONE;

    bool _chOpen = false;
    std::string _chDir;
    std::vector<std::string> _chName;
    std::vector<bool> _chDirFlag;
    int _chSel = -1;
    float _chScroll = 0;
    QwRect _chPanel, _chList, _chUp, _chAll, _chOpenBtn, _chCancel;

    MeasureFn _measure = nullptr;
    void* _mctx = nullptr;
};
