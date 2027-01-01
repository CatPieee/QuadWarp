# QuadWarp internals (C++ / Objective-C++)

The C++ rewrite of an earlier Python version. No Qt, no OpenCV, no bundled Python
runtime — only the frameworks the operating system already ships.

- Whole app: about 1 MB (the Python build was 144 MB)
- Executable: 460 KB, universal arm64 + x86_64
- Launch to window: about 0.4 s
- 2600×2000 skewed photo to 1785×2524: about 60 ms

## Building

macOS needs 11+ and the Xcode command line tools (`clang++`); Windows needs MSVC 2019+
or MinGW-w64; Linux needs a compiler and the X11/FreeType/fontconfig development
packages. No third-party libraries in any case.

```bash
cmake -S . -B build
cmake --build build -j
open build/QuadWarp.app          # macOS product (universal, ad-hoc signed)
ctest --test-dir build           # regression tests
```

Or the one-shot script (macOS, no CMake needed), which leaves `QuadWarp.app` in the
project root:

```bash
bash scripts/build.sh
```

## Files

| File | Role |
| --- | --- |
| `include/qw_core.h`, `src/qw_core.cpp` | Algorithm core, plain C++, no system dependencies: point ordering, homography solve, perspective warp with supersampling, area downscale, grayscale, detection (hysteresis edges + connected components + hull + minimum-area rectangle + Huber line refinement) |
| `include/qw_io.h`, `src/qw_io.mm` | Image I/O on macOS: ImageIO decoding (HEIC/TIFF/WebP, EXIF orientation applied), PNG/JPEG encoding |
| `src/qw_io_portable.cpp` | Image I/O on Windows/Linux: bundled stb headers, EXIF orientation parsed and applied by hand |
| `include/qw_ui_model.h`, `src/qw_ui_model.cpp` | Platform-independent UI logic: layout, hit-testing, adding/dragging/removing points, zoom and pan, debounced preview, output size and ratio, default export naming, built-in file browser. Front ends only execute draw commands and forward events |
| `include/qw_snap.h` | `QwSnapFight`: the "the pointer is fighting the magnet, let go" timer. Header-only and platform-free so the three front ends and the tests share one definition |
| `include/qw_enhance.h`, `src/qw_enhance.cpp` | Document cleanup: grayscale + unsharp mask, Sauvola black & white with a paper-level floor, shadow removal by dividing by a blurred copy |
| `include/qw_io.h` (presets) | `QwQuality`: High / Balanced / Small as JPEG 92 / 82 / 70, header-only so the model, the writers and the tests share one mapping |
| `include/qw_refine.h`, `src/qw_refine.cpp` | Geometry cleanup after the warp: skew estimate by ink projection, bilinear rotation, margin trim |
| `include/qw_pdf.h`, `src/qw_pdf.cpp` | Multi-page PDF writer: one JPEG per page as `DCTDecode`, sheet = the scan's own size, A4 or Letter, with an info dictionary |
| `include/qw_i18n.h`, `src/qw_i18n.cpp` | English/Chinese string table and language detection |
| `src/qw_ui.mm` | macOS front end: AppKit. Canvas (zoom/pan/drag/loupe/drop), toolbar, live preview panel, result window, menus and shortcuts |
| `src/ui_win32.cpp` | Windows front end: Win32 + GDI. Double buffering, system open dialog, `Ctrl+V` from CF_DIB, dropped files, DPI left to the system |
| `src/ui_linux.cpp` | Linux front end: X11 + FreeType + fontconfig. Software framebuffer flushed with one `XPutImage`, fontconfig for the font |
| `tools/qwctl.cpp` | Cross-platform CLI: detect / auto / warp, with ratio, size and JPEG options |
| `tests/qw_test.cpp` | Algorithm regression test (cross-platform, see below) |
| `tests/qw_ui_test.cpp` | UI model regression test: no window; detection on load, no point on the activating click, four clicks, Return export, naming rules, in both languages; the magnet's Cmd/Ctrl override and its "let go" timer, including end to end through `mouseDown`/`mouseDrag` |
| `third_party/stb/` | stb_image, stb_image_write (public-domain single headers) |
| `CMakeLists.txt` | CMake build: universal binary, icon, Info.plist, ad-hoc signing, ctest |
| `resources/Info.plist.in` | Info.plist template |
| `resources/AppIcon.icns` | App icon |
| `scripts/build.sh` | One-shot build and packaging script (works without CMake) |

## Relationship to the Python version

The algorithm is a line-by-line port of the earlier Python + PyQt6 + OpenCV
implementation and behaves the same (that implementation is no longer maintained):

- `orderPoints` / `autoSize` / `warpByQuad` (4× supersampling plus area downscale, so
  shrinking never produces moire)
- `detectQuad` started as the same five edge masks, but the masks only work when the sheet
  and the desk differ in brightness, so detection now has two candidate tracks: the
  region track (five masks → hulls → reduced quad and minimum-area rectangle) and a line
  track (Canny → RANSAC long straight lines → near-parallel pairs → four intersections).
  Candidates are scored with gradient support, edge coverage and a sign-consistent
  brightness step, and the winner is refined by fitting the four sides as lines and
  intersecting them
- `tests/qw_eval.cpp` builds synthetic photographs with a known answer and measures the
  corner error; it is the regression test for any change to detection
- UI: same toolbar layout, same shortcuts, same export naming

Batch list: thumbnail, name and state per row, on all three platforms. The macOS list is a
native `NSTableView` with a custom cell and row view; Windows and Linux draw the same layout
through `QwUi::drawSidebar`. Thumbnails come from `loadImageThumb` — ImageIO decodes straight
to the small size on macOS, stb decodes and then area-averages elsewhere — and are produced
two per tick, only for rows on screen, and cached for the session.

## Shortcuts

| Action | Shortcut |
| --- | --- |
| Open an image | Cmd+O / Ctrl+O |
| Paste from clipboard | Cmd+V / Ctrl+V |
| New task | Cmd+N / Ctrl+N |
| Smart detect | Cmd+I / Ctrl+I |
| Warp | Return |
| Fit to window | Cmd+F / Ctrl+F |
| Remove a point | Delete, or right-click the point |
| Start over | R |
| Nudge the selected point | arrow keys (Shift = 10 px) |
| Zoom | wheel / trackpad |
| Pan | right-drag, or Option + left-drag |
| Skip the magnet for one point | Cmd (macOS) / Ctrl (Windows, Linux) while clicking or dragging |

## Magnetic corners

`buildCorners` scores a Harris response on a grid downscaled to ~1400 px on the long side,
once per image; `snapToCorner` then looks for the strongest cell within 14 *screen* pixels
(converted through the current zoom, so the magnet feels identical at any scale) and refuses
weak responses, so a shadow or a ripple never grabs the pointer.

Two things keep the magnet from becoming a trap:

- **The Cmd/Ctrl override.** `snapPointToCorner(..., invert)` flips the toggle for one call.
  It is a parameter and never a state change, because it must not touch the saved preference
  — otherwise one held modifier would silently rewrite the user's setting.
- **`QwSnapFight`.** While a point is dragged, `mouseDrag`/`mouseDragged` feed it how far the
  magnet pulled (`off`, screen px) and where the pointer is. Holding still is not fighting:
  after an imprecise click most people pause with the button down. So the magnet lets go only
  when the pointer stayed more than `minOff` (4 px) away **and** kept moving more than
  `minMove` (4 px) for `need` (0.45 s), and only once per drag; `mouseDown`/`mouseUp` arm it
  again. The release puts the point back under the pointer immediately, so the feedback is
  the movement itself plus a toast.

`qw_ui.mm` keeps its own copy of the canvas logic rather than using `QwUi` (it predates the
shared model), so both sides drive the same `QwSnapFight` — that is the reason the timer lives
in a header instead of in one of the two implementations.

While the magnet is on, a point that lands on a corner is bracketed for a second: four short
accent arms around it (`snapMark`, `kSnapMarkSeconds`), drawn in `QwUi::build` and in the
canvas' `drawRect:`. It is a visual echo rather than another toast, because it fires on every
click and every drag; placing a point with Cmd/Ctrl or after the magnet gave up clears it.

## The chrome

`QwUi::layout` parks the toolbar's control rectangles and also records two x positions
(`_sepX`), which `build` draws as full-height rules: a rule at button height in button-border
grey reads as an extra button edge rather than a divider, so it spans the whole bar. The
theme button is pinned to the right edge; its rule moves with it. `qw_ui.mm` builds the same
three groups out of `QWSeparatorView` instances mixed into `_toolbarItems`, and `layoutAll` slides the
theme button to the right edge once the flow leaves room for it.

The end of the status bar is a standing readout — zoom always, output size once there are
four corners — drawn right-aligned, with the transient message clipped on a UTF-8 boundary to
stop short of it. The zoom is reported as real scale (one image pixel per screen pixel is
100%), on both the shared model and the Cocoa canvas, so the number means the same thing
everywhere. The selected handle gets an extra accent `QW_RING` (a halo) because the fill
colour is the same for every handle; that is the only thing that says which point a drag is
about to move.

## Windows DPI

`src/ui_win32.cpp`. The shared model lays out in 96-dpi logical pixels and knows nothing about
screens; the Win32 front end is the only place that meets the real one.

- `enableDpiAwareness()` runs before the first window: `SetProcessDpiAwarenessContext` with
  `DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2`, then `SetProcessDPIAware` (Vista), then nothing.
  Both are looked up with `GetProcAddress`, so the binary still starts on a Windows that has
  neither. Without the opt-in Windows bitmap-stretches the window at 150% and every 1-px frame and
  font comes out soft — which is what the old builds did.
- `gScale` = dpi / 96, set in `WM_CREATE` from `GetDpiForWindow` (device-context fallback) and
  recomputed in `WM_DPICHANGED`, which also takes the rectangle Windows suggests, drops the font
  cache (it was hinted for the old scale) and relayouts.
- Two helpers are the whole bridge: `qwPx(v)` for anything going to GDI (every `QwCmd` coordinate
  and thickness, every font size), `qwLp(v)` for anything coming from the window (mouse, wheel,
  `WM_SIZE`, the remembered window size). `measureText()` measures at the physical size and
  divides the answer back, because the model uses it for layout in logical pixels.
- The window size in the settings file is stored logical, so the window keeps its share of the
  screen when it is reopened on a display with another scale.

What this cannot prove from a Mac: whether the result looks right at 150%. The compile is covered
by CI's `windows-latest` job; the eye check needs one corner dragged on a scaled Windows screen.

`src/ui_win32.cpp` also has to state `_WIN32_WINNT 0x0A00` before `<windows.h>`, or the MinGW
headers hide `WM_DPICHANGED` and the whole case fails to compile — MSVC's SDK defaults hide that
mismatch, which is why it only surfaced when the front end itself was cross-compiled:

```bash
cmake -S . -B build-win-gui -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
  -DCMAKE_EXE_LINKER_FLAGS="-static -static-libgcc -static-libstdc++" \
  -DQUADWARP_BUILD_TESTS=OFF -DQUADWARP_BUILD_GUI=ON && make -C build-win-gui -j8
```

That is now part of how a change to the Windows front end is checked from the Linux box: the two
test binaries under Wine for behaviour, `QuadWarp.exe` for the parts that only the window touches.

## Cleanup

`include/qw_enhance.h`, `src/qw_enhance.cpp`. Four modes, no dependencies:

- `QW_ENH_GRAY` — `grayOf()` then `qwSharpen(0.5)`. Result is 1-channel, which the save path and
  the three front ends all already understand.
- `QW_ENH_BW` — Sauvola over summed-area tables (`t = m(1 + k(sd/R - 1))`, `k = 0.34`,
  `R = 128`), window radius `min(w,h)/25`. Sauvola alone fails on a large solid black area:
  inside it the deviation is zero, the threshold collapses to `0.66·m`, and the area classifies
  as paper. So there is a floor: anything below `0.42 ×` the paper level (the 75th percentile of
  the histogram) is ink regardless. That is what keeps a stamp, a signature block or a photo in
  the corner of the page from turning white.
- `QW_ENH_SHADOW` — box blur with radius `max(w,h)/16`, then `p × 235 / bg` per channel, then a
  light sharpen. 235 rather than 255 keeps the highlights off the clip.
- `qwSharpen()` is an unsharp mask against a 3×3 box blur: `p + a(p − blur)`.

One platform detail: stb's JPEG writer has no one-component mode, so on Windows and Linux a gray
page is written as a three-component JPEG whose three channels hold the same value (a real
grayscale JPEG on macOS, through ImageIO). Same picture, same small file, different channel count
in the header — which is why the assertion in `qw_ui_test` asks "is every pixel gray", not "is
there one channel".

Both call sites matter and must stay in step: `QwUi::refreshPreview()` (the panel) and
`QwUi::applyWarp()` (the file). macOS has its own pair in `qw_ui.mm` — `-refreshPreview` and
`-doWarp:` — because it does not use the shared model.

## Saving quality

`QwQuality` lives in `include/qw_io.h` as three values and two `inline` functions
(`qwQualityJpeg`, `qwQualityLabel`) — no new translation unit, because the mapping is three
numbers and the writers must not disagree about them.

`QwUi::_quality` reads the `quality` pref (default `QW_QUAL_HIGH`) and feeds
`saveImageFile(..., qwQualityJpeg(_quality), _dpi)`. `cycleQuality()` is bound to the letter `q`
in the model's key map, which all three front ends already forward; macOS also has
**Process ▸ Quality** with a tick, and there the result sheet reads the same pref straight from
`NSUserDefaults` because it is a separate window class.

Only JPEG responds, so the status line only mentions the preset when the file it just wrote was
JPEG: `Saved … · 1.2 MB · Balanced`.

## The mesh

`include/qw_core.h`, `src/qw_core.cpp`. The warp has two entry points, and they share every line
except where the source coordinate comes from:

- `warpByQuad(src, quad, outW, outH)` — one homography, corners only. Unchanged since 1.2.
- `warpByMesh(src, quad, mids, outW, outH)` — a 3×3 grid of control points: `g[0][*]` is TL, the
  top midpoint, TR; `g[1][0]` and `g[1][2]` are the left and right midpoints; `g[2][*]` is BL, the
  bottom midpoint, BR. The centre point is not a handle — it comes from Coons' formula,
  `0.5·(sum of the four edge midpoints) − 0.25·(sum of the four corners)`, which is the value that
  makes the four cells meet smoothly there.

Each cell is a **bilinear** map from its unit square to the quadrilateral it spans, and the inverse
is a 2×2 Newton solve (three iterations, seeded with the affine guess). Output-to-grid uses the
forward map; grid-to-source is where the sample comes from. Pixels are collected with the same 4×4
supersample grid and `resizeArea()` downscale, the same 60 000 000-pixel guard and the same
`sampleBicubic()` / `sampleBilinear()` split as `warpByQuad()`, so sharpness and cost do not depend
on which entry point was taken.

Why not one homography per cell: two adjacent projective maps disagree about where the points on
their shared edge go, so the shared edge shows up as a one-pixel double line in every export. A
bilinear cell reproduces its edge exactly, and two cells that share an edge agree on it point for
point — the seam cannot exist. The price is that the edge between two handles is a straight line, so
a large pull reads as a crease. For the intended use (following a lens curve, a folded corner) the
displacement is small and the crease is invisible.

`orderHandles(quadIn, midsIn, quadOut, midsOut)` sorts the corners with exactly the same rule as
`orderPoints()` — angle, then the top-left-most point as the start of the ring — and carries the
midpoints through the same permutation. It is a cyclic shift, never a reversal, which is why the
midpoint that was on the top edge stays the top edge's midpoint.

Bends are stored in the model as `QwPt _midOff[4]`, an **offset from the edge's own midpoint**
rather than an absolute position, so moving a corner drags its bends along at the same fraction of
the edge. `anyMidMoved()` is the switch that keeps the old path for every document that has no
bends: preview and export call `warpByQuad()` unless a bend is actually displaced, which is what
makes 1.7.4 pixel-identical to 1.7.3 on untouched pages.

## Refine

`include/qw_refine.h`, `src/qw_refine.cpp`. Runs after `warpByQuad()` and before `qwEnhance()`,
in `refreshPreview()` and `applyWarp()` alike, so the panel and the file take the same path.

- `qwEstimateSkew()` — the page is scaled to 640 px on its long side and reduced to a 1-channel
  ink mask (`< 0.55 ×` paper level, the 75th percentile again). For every angle in ±6° at 0.2°
  steps the mask is projected onto rows, and the score is the sum of squared differences between
  neighbouring row counts: level text gives one tall spike per line and empty rows between, tilted
  text smears. The angle with the highest score wins. Cheap, and it needs no line detection.
- `qwRotate()` — bilinear, same canvas, out-of-bounds filled with paper white. Same-size rather
  than cropped so nothing silently falls off the edge; the trim step is what removes corners.
- `qwTrimMargins()` — a row/column is margin when its ink range is ≤ 28 levels (flat) **and**
  either it is within ±45 of the paper level (blank paper) or the thickness already cut on that
  side is < 24 px (a thin dark sliver, like a desk edge or a page border). Per-edge cap is a third
  of the side, then 2 px of paper are put back, and the result never drops below 32 px.
- `qwRefine()` applies straighten first, then trim, and reports both (`skewDeg`, `cut[4]`) so the
  status line can say what happened. Straighten does nothing below 0.25°.

## Opening a selection

Finder calls `-application:openFile:` once per file, which used to mean five quick loads and only
the last one visible. `queueOpenedFile:` appends the path and (re)schedules `flushOpenedFiles` for
0.12 s later, cancelling the previous request with `cancelPreviousPerformRequestsWithTarget:`, so a
selection that arrives over several run-loop turns still ends as a single call: one path that is a
plain image goes straight to `loadPath:` as before, anything else — several files, or a folder —
goes to `openInputs:` and becomes a batch. `-application:openFiles:` is implemented too, for the
case AppKit prefers the array form.

## The page list

`QwUi::savePdf()` no longer walks `_results` directly. It walks a page list, which is `_results`
itself — the vector *is* the list, so there is one source of truth and no second edit surface to
keep in sync. `pageCount()`, `pageAt(i)`, `removePage(i)`, `movePage(from, to)`,
`removedPageCount()`, `restorePages()` are the whole API; `removePage` and `movePage` return false
on an out-of-range or no-op request rather than throwing.

Deletion is reversible because it remembers where the page was: `_removed` is a
`std::vector<std::pair<int, std::string>>` of original position and path. `removePage` also
decrements any remembered position above the one being removed, so the indices stay meaningful after
several deletes; `restorePages` sorts by that position and inserts back, which is why restored pages
land in their old places instead of at the end. `movePage(to, from)` on the file path is only ever
a shuffle of the vector — no file is read, moved or rewritten, so a mistake costs a menu item, not
data.

macOS owns the same list twice by necessity: `_pdfPages` feeds the export, and the selected row is
mapped back to a result path with `qwProgressDone(src, &out)`, then to an index with
`selectedPageIndex`. When the selected row is not in the PDF, `selectedResultPath` returns nil and
the command reports "that row is not in this PDF". The keys are model-level enums in spirit but the
macOS side keeps its own menu items, because a list is a view concern and the shared model has no
view.

Two small consequences of the list being editable: the row subtitle carries the page number
("done · p.3"), and `pageOfRow` cannot afford to ask the ledger every frame — `qwProgressDone` falls
back to scanning the folder when it has no entry, which at 60 fps across a hundred rows is a lot of
directory walks. So the answer is cached in `_rowPage`, one int per row, and the four events that can
change it update it directly: a save sets the row's page to the new last page, `removePage` clears
that row and shifts the ones after it down, `movePage` permutes the entries the same way it permutes
`_results`, and `restorePages` recomputes from the ledger because the pages came back at remembered
places. macOS keeps the same information independently in `_pdfPages`, and its table cell asks
`resultPathForRow:` for the row's result and looks it up there.

Windows and Linux have no list UI to hang a menu on, so 1.7.8 put the four operations in the model
as keys — `QW_KEY_PAGE_UP`, `QW_KEY_PAGE_DOWN`, `QW_KEY_PAGE_OUT`, `QW_KEY_PAGES_BACK` — and each
front end maps Alt to them (`WM_SYSKEYDOWN` on Win32, `Mod1Mask` on X11; Alt chords arrive as
`WM_SYSKEYDOWN`, never `WM_KEYDOWN`, which is why that case had to be added). They act on
`selectedPage()`, which is `pageOfRow(_listSel)`: the row's result path comes from
`qwProgressDone(src, &out)` — the same ledger the batch list is rebuilt from, so no new state — and
that path is found in `_results`. A row that was never saved, or whose page has been dropped, gets
`-1` and the status line says "That row is not in this PDF". Pages are unique in `_results` because
every save picks a name that does not exist yet, so the first match is the right one.

## What the ledger remembers

`include/qw_progress.h` started as one row per finished file, `src<TAB>result`. Since 1.8.0 the row
can carry a second payload after the result path, and it holds the four corners the page was left
with:

```
src <TAB> result <TAB> crop <TAB> 2480x3508@1767100000 <TAB> x0,y0,...,x3,y3 <TAB> mx0,my0,...
```

The fields are appended rather than put in a second file for two reasons: an older ledger has two
fields per line and still parses (everything after the second tab is optional), and a newer ledger
read by an older build ignores what it does not understand instead of losing it — the store keeps the
raw tail per source in its own map next to the `kv` map, so writing a result path never disturbs the
corners and vice versa.

What goes in: image size, the source's `last_write_time` in seconds (`qwFileStamp`), the four corner
pairs in image pixels, and the four bend offsets. What comes out is only used when both the size and
the stamp match the file on disk — those are the two cheap ways a different picture can appear under
the same name, and a scan that was replaced but kept its size still gets a new mtime. `setImage`
restores after `detect()`, because detection is what fills the corners on every other path; the
restore overwrites `_pts` and `_midOff`, and the status line says where they came from so nobody
wonders why the page is already placed. `I` re-detects, `R` clears, both unchanged.

The record is written by `rememberCrop()`, called from `applyWarp` (the save path every front end
uses) and from `saveAs`. Pasted images have no source path and are not recorded.

Save As reuses the pixels instead of re-deriving them: the warp/refine/enhance block of `applyWarp`
moved into `renderOut(out, refined, err)`, and both callers run it. `saveAs(target, err)` then
decides the format from the extension — `qwFormatFromPath` for images, a literal `.pdf` suffix for
the one-page PDF that reuses `qwWritePdfWith` and this session's sheet size — refuses anything
`qwFormatCanWrite` says no to, creates the folder if needed, and leaves `_results` alone: a Save As
is a copy, not a page of this session's PDF, so it does not appear in the list and does not tick the
row. Win32 reaches it through `QW_KEY_SAVE_AS` → `QW_REQ_SAVE_AS` → `GetSaveFileNameW`, the same
request-then-dialog shape as Open. macOS needs nothing: the result window's Save… button is already
an `NSSavePanel`. Linux has no dialog and keeps saving beside the source.

Since 1.12.1 a `.tif` from Save As goes through `qwWriteTiffMulti` rather than `saveImageFile`, so the
macOS build stops asking ImageIO for a TIFF it can lay out itself: same bytes as a page of a
multi-page TIFF, same resolution pair, and no thumbnail IFD for a later reader to come back with.
That was not a cosmetic change — the macOS CI job had been red at the Test step since 1.10.0 because
ImageIO's TIFF, read back, sometimes answers with the thumbnail's width.

### Forgetting a row, without it coming back

`qwProgressForget(src)` used to delete the row's line. That reads correct and is wrong: `qwProgressDone`
falls back to "does a `<name>_rectified` file sit next to the source" when a source has no line, so the
moment a forgotten row was asked about again the answer came back "done" from the very result file the
user wanted to redo. Since 1.12.0 the row is kept with a tombstone in the result field — a single `-`
(`kNotDone`) — and `qwProgressDone` checks for it before the guess is allowed to run. The crop fields
are left where they are, so a redo still opens with the corners from last time.

`redoAllBatch` is then thin: `qwProgressForget` for every file in the list, clear the ticks, the page
list, the removed list and the last-saved memory, `qwJobClear()`, select the first row, say "Every image
is to do again (3)". Files on disk are deliberately untouched — `applyWarp` overwrites
`<name>_rectified`, and deleting scans a user may still want is not something a menu item should do.

`skipDone` walks `_listSel + 1 .. n-1` for the first row `qwProgressDone` says no to, counts how many it
passed, and does not wrap: reaching the end says "No finished rows left below this one" and stays put.
Both are reachable as `QW_KEY_SKIP_DONE` / `QW_KEY_REDO_ALL`, which is how Windows (`D` / `A`) and
Linux (`XK_d` / `XK_a`) get them. The macOS front end holds no `QwUi` at all — it keeps `_files`,
`_doneIdx`, `_pdfPages` and `_pdfRemoved` itself — so `batchSkipDone:` and `batchRedoAll:` are written
against those four containers directly, which is the price of a window that predates the model.

## The TIFF writer, and the reader that was missing

`include/qw_tiff.h` + `src/qw_tiff.cpp`, about 250 lines and no dependencies. Header is `II`, 42, and
the offset of the first IFD; each page is an IFD of twelve entries (width, height, bits, compression,
photometric, strip offset, samples, rows per strip, strip bytes, x/y resolution, resolution unit)
followed by its pixels, and each IFD's last four bytes point at the next one, so the pages are a
linked list the reader walks.

Two things are worth knowing. Offsets cannot be known before the bytes are written, so the buffer is
built in one pass and then patched: the header's first-IFD pointer, each page's `next` pointer, and
each page's `StripOffsets` (which sits at a fixed place, `ifd + 2 + 5 * 12 + 8`, because the entries
are always written in tag order). Values that do not fit in four bytes — the three `BitsPerSample`s,
the two resolutions — are stored right after their IFD, and their value field holds the offset.

The other thing is that TIFF has no notion of "page": a reader that only wants the first page stops at
the first IFD, and a reader that wants them all follows the chain. That is why `sips` and
`tiffutil -info` both accept our files, and why the test parses the chain itself instead of trusting
a loader.

### The reader that was missing

1.10.0 shipped a writer and no reader. On macOS that was invisible, because ImageIO reads TIFF; on
Windows and Linux the portable back end leans on stb, which decodes JPEG, PNG, BMP, TGA, GIF, PSD,
PNM and HDR and stops there. The result: after 1.9.9's `.tif` fix, saving a TIFF on those two
platforms produced a file the same program could not open again — and the Windows test run said so,
three assertions in `qw_test` and one in `qw_ui_test`, which the cross-compiled build found before
anyone did.

`qwReadTiffPage(path, pageIndex, out, &pageCount)` is that reader, in the same file, and it doubles
as "open the TIFF a scan shop sent you": both byte orders, IFDs walked as a chain, `pageCount`
reported so a caller can say how many pages there are, strips concatenated with `RowsPerStrip` (and
the default of "one strip"), `StripOffsets`/`StripByteCounts` read as arrays, 8-bit samples only,
gray / RGB / RGBA, `WhiteIsZero` flipped so 0 is black like everywhere else here, and two
compressions: none, and PackBits. LZW and Deflate are refused rather than half-decoded — a page that
fails loudly is worth more than a page that comes out as grey noise.

`loadImageFile` on the portable back end calls it when stb has already said no, and
`qwFormatCanRead(QW_FMT_TIFF)` now answers true there, so a `.tif` can be opened, warped and saved
again on all three platforms.

## The job file

`include/qw_job.h` + `src/qw_job.cpp`. A tab-separated text file, `job.txt`, in the same folder as
the ledger — the folder is `QW_CONFIG_DIR` or the platform's config directory, never the user's photo
folder. Lines: a version line `qwjob<TAB>1`, then `dir`, `sheet`, `quality`, one `page<TAB>path` per
page in PDF order, and `gone<TAB>place<TAB>path` for each page taken out of the PDF. It is small
enough to open in an editor and read, which is the whole point of a format this boring: a job that
goes wrong can be repaired by hand.

`QwUi::writeJob()` rebuilds it from `_results`, `_removed`, `_pdfSize` and `_quality` and is called
after every change that could survive the process — a save, a save taken back or put back, a page
moved, removed or restored, the sheet size, the quality preset. `continueJob(dir)` reads it back,
drops the pages whose files are gone (counting them), clamps remembered places into range, restores
the sheet and quality, and recomputes `_rowPage` so the ticks line up. `openList` calls it for any
selection of more than one image, so a batch is never silently emptied by a restart.

It is deleted, not rewritten empty, when there is nothing to say: a single image is a session rather
than a job, and `newTask` clears the file so the next folder does not inherit a finished batch.

## The habits file

`qwHabitSave` / `qwHabitLoad` in the same `qw_job.cpp`, but a different file on purpose: `job.txt` is
one folder's pages and order, `habits.txt` is one line per folder ever opened, `dir<TAB>sheet<TAB>
quality<TAB>dpi`, oldest first and capped at 240 lines so it cannot grow forever. A job is what a
batch is doing; a habit is what a folder always wants.

`QwUi::applyHabitFor(dir)` is called from `openList`, `openFolder` and `loadFile`, and returns
immediately when the folder is the one already in effect (`_habitDir`), which is what lets row
selection call it on every file without a habit chasing a change the user just made. A folder with
no line changes nothing — copying another folder's paper would be worse than leaving it alone. It
sets the three, relays the preview through `layout()` and `pointsChanged()` exactly like the setters
do, and says what it did in the status line (and in `_habitNote`, which `openList` re-says after
selecting a row has had its say — the same trick as `_jobNote`).

`saveHabit()` is called at the end of `setPdfSize`, `setQuality` and `setDpi`, so a change *is* the
teaching. The three are also written into the job file (which gained a `dpi` line), because a job
resumed tomorrow should come back at the resolution its pages were scanned at too.

## Taking a save back

`applyWarp` never overwrites: it walks `<name>_rectified`, `<name>_rectified2`, … until a name is
free. That makes "undo" mean something different from "revert to the previous version" — there is no
previous version, there is one file too many. So the model keeps the last one it wrote
(`_lastSaved`, `_lastSavedSrc`, and the row and page indices it took) and `undoSave` moves that file
to `<name>.undone`, drops the page from `_results` (shifting `_rowPage` and `_removed` down),
un-ticks the row and calls `qwProgressForget(src)` — the new function that erases a source's result
from the ledger while leaving its remembered corners alone. `redoSave` is the same move backwards,
re-inserting at the remembered index, re-ticking, re-marking. `QW_KEY_UNDO_SAVE` runs whichever of
the two applies, so one key is the whole feature; the status line says which way it went.

Nothing is deleted on the way through, which is the point: a mis-click costs a key, and the bytes are
always still somewhere. One generation is kept, deliberately — the next `applyWarp` removes any
`.undone` left from the same source before writing, so a day of batch work leaves no litter.

macOS keeps its own pair (`_lastSavedPath`, `_lastSavedSrc`) because its save path lives in
`QWResultSheet`, not in `applyWarp`; the command there is Process ▸ Take the last save back (⌥⌘R) and
does the same three things plus `_pdfPages`. Windows and Linux get Alt+R through the same
`mapPageKey` table as the page keys.

## PDF

`include/qw_pdf.h`, `src/qw_pdf.cpp`. One page = one JPEG embedded raw as `DCTDecode`, no
re-encoding second generation inside the writer, no library. Object numbering is fixed: 1
catalog, 2 page tree, 3 info, then `page, image, content` triples. The xref table is written by
hand from the byte offsets collected while the body is built.

`QwPdfLayout` decides the sheet. `QW_PDF_FIT` keeps the old behaviour, page size in points is
`pixels ÷ dpi × 72`. `QW_PDF_A4` (595.276 × 841.890) and `QW_PDF_LETTER` (612 × 792) swap width
and height for a landscape scan, then scale the image by `min(availW/wPt, availH/hPt)` and centre
it, leaving `marginPt` (18) all round. `qwPdfSheet()` is the pure geometry helper the tests call.

The info dictionary carries the file's base name as Title, plus Producer, Creator and
CreationDate, so a viewer shows the page name instead of "Untitled".

`qwPdfTextString()` builds every one of those strings. A PDF text string is either a literal in
PDFDocEncoding or a hex string of UTF-16BE with a BOM, and there is no UTF-8 in that slot: raw
UTF-8 bytes handed to the literal form read as mojibake in every viewer, which is what a Chinese
file name did to the Title. So printable ASCII stays a literal (with `(` `)` `\\` escaped) and
anything else is decoded from UTF-8, re-encoded as UTF-16BE and written as `<FEFF...>` — a byte
that does not decode becomes U+FFFD rather than disappearing.

The same rule bit the Windows side of the settings: `getenv("APPDATA")` returns ANSI, so a user
with a Chinese name got a config folder with a mojibake name, and `std::ifstream(std::string)`
reads a narrow path through the ANSI code page as well. `qwConfigDir()` now asks the wide
environment (`_wgetenv`) and converts to UTF-8, and settings and the progress ledger are read
through `fs::u8path`.

`encodeImageToMemory(img, "jpg", quality, out)` is what feeds it: ImageIO into a
`CFMutableData` on macOS, `stbi_write_jpg_to_func` elsewhere. Both back ends of `saveImageFile`
also take a `dpi` argument now — ImageIO writes it as a property, the portable PNG path builds
the bytes and splices a `pHYs` chunk after IHDR (with its own CRC32, since stb writes none).

## Tests

Both test binaries are meant to run on Windows as well, and for a long time they did not: the
Windows job was red at the `Test` step while the same two binaries passed on Linux and macOS. The
cause was in the tests, not the app, and it came in two parts. Every scratch file was a hard-coded
`"/tmp/..."`, and a path that starts with a slash on Windows means "the root of the drive I happen
to be on", which on a runner is a `C:\\tmp` that does not exist — the write fails, the assertion that
reads it back fails. And every read-back used a narrow `fopen(path.c_str(), "rb")` on a path that is
UTF-8: the result name carries the language's suffix (`before_校正.pdf`), and Windows resolves a
narrow name through the ANSI code page, so the file written by `fs::u8path` was invisible to
`fopen`. Both are now one pair of helpers at the top of each test file — `scratchPath()` from
`fs::temp_directory_path()`, `readAllBytes()` through `fs::u8path` + `std::ifstream`. Verified by
cross-compiling with MinGW and running under Wine: before, `qw_ui_test` reported 174 PASS / 4 FAIL,
all four in the PDF read-back; after, both binaries are green.

Algorithm regression test (ordering, warp colours, corner-order independence, antialiasing
on downscale, detection on a real sample):

The easy way, through CMake: `ctest --test-dir build --output-on-failure`.

By hand on macOS, from the project root:

```bash
clang++ -std=c++17 -O2 -fobjc-arc -Iinclude -o /tmp/qwtest \
    src/qw_core.cpp src/qw_io.mm tests/qw_test.cpp \
    -framework Foundation -framework ImageIO -framework CoreGraphics \
    -framework UniformTypeIdentifiers
/tmp/qwtest examples/before.jpg
```

On Linux / Windows swap in `src/qw_io_portable.cpp`, no frameworks needed:

```bash
g++ -std=c++17 -O2 -Iinclude -o qwtest \
    src/qw_core.cpp src/qw_io_portable.cpp tests/qw_test.cpp
./qwtest examples/before.jpg
```

UI self-test, driving the real window with synthetic mouse and keyboard events (point
placement, preview, warp, new task, the magnet and its Cmd override):

```bash
QW_SELFTEST=1 QW_SELFTEST_SHOT=/tmp/sheet.png \
  QuadWarp.app/Contents/MacOS/QuadWarp examples/before.jpg
```

It is safe to run twice in a row: the magnifier offset it saves is cleared at the start,
so a second run does not begin with the handle somewhere else.

`qw_ui_test` also has to clear the ledger between passes (`freshLedger()`), for the same reason in
reverse: every pass works on `examples/before.jpg`, and now that a save records the corners, a pass
that bent an edge would hand its bend to the next pass's "detection leaves the edges straight"
assertion. One pass, one empty ledger.

GitHub Actions is no longer part of the loop: since 2027-01-01 `.github/workflows/build.yml` only
runs on `workflow_dispatch`, so a push to `main` starts nothing. The three-platform job is still
there and unchanged — start it by hand when a platform check is actually wanted — but the tests
that matter are the two binaries above, run where the code is being written, and the Windows side
is covered locally with MinGW plus Wine. `release.yml` still fires on a `v*` tag, which is the one
automation worth keeping: it is what hands out the dmg and the zips.

## Debug switches

| Environment variable | Effect |
| --- | --- |
| `QW_DEBUG=1` | Print each mask's candidates and scores during detection |
| `QW_SHOT=<png>` | Write the window content to a PNG after launch (drawing checks without a screenshot permission); `QW_SHOT_QUIT=1` exits afterwards |
| `QW_TIMING=1` | Print the launch timing |
| `QW_SHOT=path.png` | Render the main window to a PNG, then exit |
| `QW_SHOT_RESULT=path.png` | Also render the result window |
| `QW_SHOT_BEND=edge,dx,dy` | Bend one edge (image pixels) before `QW_SHOT` captures, so a mesh screenshot needs nobody at the keyboard |
| `QW_SELFTEST=1` | Run the UI self-test |

Detection can also be run on its own from the command line:
`QuadWarp --detect image` prints the score and the four corner coordinates.
