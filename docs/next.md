# The work queue

_Started 2026-12-31, after 1.7.0. One item at a time, in this order. Tick a box when it is
shipped, not when it is coded._

Order is by what can be finished and verified on this machine first, not by how impressive it
looks in a changelog: #1 and #2 are small and testable here, #3 is the real geometry work, #4
cannot be verified without a Windows box, #5 is a decision rather than a task.

| # | Item | Size | Verify here? | Status |
| --- | --- | --- | --- | --- |
| 1 | Quality presets in the UI | S | yes | **done, 1.7.1** |
| 2 | Page reorder and delete before the PDF | M | yes | **done, 1.7.2** |
| 3 | Edge-midpoint control points | L | yes | **done, 1.7.4** |
| 4 | Windows DPI awareness | S/M | no (needs a 150% Windows screen) | **done, 1.7.5** |
| 5 | OCR and searchable PDF | XL | — | parked, see the note |
| 6 | Page keys where there is no page list (Windows, Linux) | M | model side yes, the two windows only by CI compile | **done, 1.7.8** |
| 7 | Windows CI has been red at the Test step since 2026-12-30 | S | yes — under Wine, see the note | **done, 1.7.10** |
| 8 | Remember the corners of an image it has already seen | M | yes | **done, 1.8.0** |
| 9 | Save As: pick the folder, the name and the format, once | S/M | model yes, the Windows dialog by compile | **done, 1.8.0** |
| 10 | Undo a save: put the previous version of a file back | S | yes | **done, 1.8.1** |
| 11 | A scan job that survives closing the app | M | yes | **done, 1.9.0** |
| 12 | Folders listed in the order they were scanned | S | yes | **done, 1.9.1** |
| 13 | Multi-page TIFF output | M | yes | **done, 1.10.0** |
| 14 | A folder that remembers its paper, quality and resolution | M | yes | **done, 1.11.0** |
| 15 | Batch, two explicit verbs: skip the finished, redo every image | S | yes | **done, 1.12.0** |

## Definition of done, for every item

1. Preview and file go through the same path — the panel must not show something the saved file
   is not.
2. Assertions added where they can be: `tests/qw_test.cpp` for anything pure, `tests/qw_ui_test.cpp`
   for model state and file output, `QW_SELFTEST=1` for the macOS window when the change is
   visible.
3. All four docs touched when they apply: `README.md` + `README.中文.md` (one line each),
   `docs/manual.md` (what the user sees), `docs/internals.md` (the mechanism), `docs/roadmap.md`
   (Done row).
4. One screenshot of the state, checked by eye, not just by the assertions.
5. Version bumped if the item lands alone, commit message a sentence of plain English, `main`
   pushed, working tree clean.

## 1. Quality presets in the UI — done (1.7.1)

**Why.** The save path already takes a quality (`saveImageFile(img, path, 95, dpi)`) and the
status line already reports the resulting size, but the number 95 is buried in the code. "Will
this fit in one email" is the question every scan app answers with a preset.

**Where.**

- `include/qw_ui_model.h`, `src/qw_ui_model.cpp` — `_quality` member, `setQuality()`,
  `qualityLabel()`, read from defaults key `Quality` (default `QW_QUAL_HIGH`).
- `src/qw_ui.mm` — a fourth state on an existing cycling button, or a `Quality` submenu under
  **Process**. Prefer the menu: the toolbar already has thirteen controls and the four things
  users touch most are not quality.
- `src/ui_win32.cpp`, `src/ui_linux.cpp` — same menu equivalent; they draw their own popups, so
  check what the existing `输出比例` popup does and reuse it.
- `src/qw_i18n.cpp` — `Quality: High / Balanced / Small`, `High`, `Balanced`, `Small`.

**Steps.** Map the three presets to 92 / 82 / 70 at JPEG, and to "PNG stays PNG" (quality does not
apply). Pass `_quality` into every `saveImageFile` call. Show the preset in the status line next to
the size (`Saved … (1.2 MB, balanced)`).

**Assertions.** Three presets over one 2600×2000 page must give strictly decreasing byte counts;
the preset must survive a model reload; JPEG quality 0 or 100 out of range must clamp rather than
produce a broken file.

## 2. Page reorder and delete before the PDF — done (1.7.2)

**Why.** The PDF is written in the order the files happened to be saved, and a page saved by
mistake cannot be taken out. Every scanner app lets you fix both before exporting. With thirty
pages this is the difference between "one PDF" and "one PDF then a fight in Preview".

**Where.**

- macOS: `_pdfPages` (`NSMutableArray` in `src/qw_ui.mm`), the batch list view that already draws
  rows, `- (void)doPdf:`.
- Model (Windows/Linux): `_list`, `_listDone`, `_results` in `include/qw_ui_model.h`;
  `QwUi::savePdf()`; the sidebar drawing in `drawSidebar()`.

**Steps.** One new idea, used by everything else: the PDF uses a *page list*, which starts as the
list of files this session wrote, and can then be edited (drop one, move one) without touching the
files themselves. Row gets a delete affordance that only removes it from the page list; a
`Undo` / re-add puts it back. Reordering by drag, or by `Cmd/Ctrl+↑ ↓` on the selected row —
keyboard first, because it is testable and the drag can come later. The status line and the PDF
menu both read "N pages".

**Assertions.** After removing a page the PDF has one fewer page object; after moving a page the
first embedded image is the one that moved; a reordered export still opens (xref offsets are
rebuild-from-scratch, so a mistake here corrupts the file rather than truncating it — check both).

**Risk.** Three front ends, three list renderings. Do the model and macOS first, land it, then port.
Do not attempt a shared list widget in one sitting.

## 3. Edge-midpoint control points — done (1.7.4)

**Why.** Four corners describe a page that is a quadrilateral. A page with a folded corner, a
spine that curves, or a sheet held down by a thumb is not one, and the warp has to guess. The
honest fix is to let the user pull the middle of an edge, which is what the better scanners do.

**Where.**

- `include/qw_core.h`, `src/qw_core.cpp` — `warpByQuad()` is the only entry point today. Add a
  mesh variant: split the quad into an N×N grid in bilinear space, displace the grid by a
  bilinear-blended offset field driven by the four edge midpoints, then sample as now
  (4× supersample, area downscale — that part must not change).
- `include/qw_ui_model.h` — `_edgeMid[4]` offsets in image space, hit-testing, dragging, undo.
- Front ends — four smaller hollow handles at the edge midpoints; they must not steal hits from
  the corner handles.

**Assertions.** With all four offsets at zero the output must be **byte-identical** to the old
`warpByQuad` on a real sample (that is the regression that matters); one offset moved must bend the
edge toward that side; output size and ratio must not change; the mesh must not leave seams at the
grid lines (sample a gradient image and check the second derivative).

**Risk.** This is where sharpness dies if the mesh interpolates in the wrong space. Keep the
existing supersample/downscale path and only change where the source coordinate comes from.

## 6. Page keys for Windows and Linux — done (1.7.8)

**Why.** 1.7.2 put the page list behind **Process ▸ Pages** on macOS, and 1.7.4/1.7.5 left Windows
and Linux with the model API but no way to reach it: no rows to click, no keys. Those two builds
could reorder the batch, but a page could not be dropped from the PDF at all.

**What shipped.** Four model keys — `QW_KEY_PAGE_UP`, `QW_KEY_PAGE_DOWN`, `QW_KEY_PAGE_OUT`,
`QW_KEY_PAGES_BACK` — handled in `QwUi::key()` against `selectedPage()`, which is
`pageOfRow(_listSel)`: `qwProgressDone` names the row's result, and that path is found in
`_results`. No new state, and pages stay the single source of truth. Win32 sends `Alt+Up/Down/
Delete/Z` (`WM_SYSKEYDOWN` had to be handled — Alt chords never arrive as `WM_KEYDOWN`), X11 sends
`Mod1Mask` chords. Edge presses say "already first" / "already last" instead of doing nothing
quietly; a row that is not in the PDF says so; `Alt+Z` with nothing removed says "no pages to bring
back". Four i18n strings and a tooltip line went in with them.

**Verified.** `qw_ui_test` `pageKeyPass`: a three-image batch in a scratch folder, three real pages,
each row knows its own page, `Alt+Up` on the last row swaps the order and the row keeps pointing at
its page, `Alt+Down` walks it back and stops at the edge with the status line saying so, `Alt+Delete`
drops the page (file still on disk) and the row is then out of the PDF, `Alt+Z` puts it back in its
old place. 176 PASS / 0 FAIL. The two front ends are still compile-and-read only, as with 1.7.5 —
the Win32 and X11 key mapping is only exercised by the CI build.

## 7. The Windows test failure — done (1.7.10)

**What it was.** Two bugs, both in the tests, both invisible on macOS and Linux. First, every scratch
file was a hard-coded `"/tmp/..."`, and on Windows a path starting with a slash means "the root of
the drive I am on" — `C:\tmp`, which no runner has, so the write failed and the assertion that read
it back failed with it. Second, every read-back used a narrow `fopen` on a UTF-8 path: the result
name carries the language's suffix (`before_校正.pdf`), and Windows resolves a narrow name through
the ANSI code page, so a file that `fs::u8path` wrote was simply not there for `fopen`. The first one
was never reachable from Wine (`Z:\tmp` exists), the second one was reproduced exactly.

**How it was found.** No job log was available (the Actions log endpoint wants repository admin
rights, `gh` is not installed), so the two test binaries were cross-compiled for Win32 with
`x86_64-w64-mingw32-g++` on the Linux build box and run under Wine. That gave the four failing
assertions by name in one run: 174 PASS, 4 FAIL, all four in the PDF read-back.

**The fix.** `scratchPath()` (from `fs::temp_directory_path()`) and `readAllBytes()` (through
`fs::u8path` + `std::ifstream`) at the top of each test file, used everywhere a path or a read-back
appeared. Under Wine afterwards: `qw_test` 90 PASS, `qw_ui_test` 178 PASS, both exit 0. macOS and the
Linux box stayed green.

**Confirming run.** `52951719203` on `6e3a119`: `macos-latest`, `windows-latest` and
`ubuntu-latest` all `completed success` — the Windows **Test** step is green for the first time
since 2026-12-30. The run and job conclusions are readable without a token
(`api.github.com/repos/CatPieee/QuadWarp/actions/runs/<id>/jobs`); only the log bytes need admin.

**Repro recipe, for next time.** On a Linux box: `apt-get install g++-mingw-w64-x86-64 wine64`
(the archive mirror may answer 503; `mirrors.aliyun.com` works), then
`cmake -B build-win -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++
-DCMAKE_EXE_LINKER_FLAGS="-static -static-libgcc -static-libstdc++" -DQUADWARP_BUILD_TESTS=ON
-DQUADWARP_BUILD_GUI=OFF` and `wine64-stable build-win/qw_ui_test.exe examples/before.jpg`. The
`-static` matters: otherwise the exe wants `libwinpthread-1.dll` and Wine exits 53 with no output.
For a change that touches the window itself, build the front end too (`-DQUADWARP_BUILD_GUI=ON`,
`-DQUADWARP_BUILD_TESTS=OFF`, same flags): that is the only way the Gui code gets compiled on this
box, and 1.8.0 proved it is worth doing — it found a missing `_WIN32_WINNT` that hid
`WM_DPICHANGED`, and two `std::string` arguments passed where the helpers want `const char*`.

## 8. Remember the corners — done (1.8.0)

**Why.** Save & next ticks a row off, and reopening a file that was done shows it fresh: detection
runs again and the four corners a person placed by hand (or the bends on a folded spine) are gone.
On a batch of 300 scans the same page sometimes comes back — a re-scan, a rotated copy, the same
document photographed twice — and the work is repeated for nothing. Lens and the scanner apps keep
the crop with the document; this is the same idea, and the ledger that already remembers which files
are done is where it belongs.

**Shape.** The ledger line is `src<TAB>result` today; add optional fields after it rather than a new
file, so an older ledger still loads and a newer one still reads on an older build (unknown fields
are ignored). Store the four corners as image pixels, the four bend offsets, the output size, and
the source's size + mtime so a file that changed underneath is not warped with yesterday's corners.
`loadFile` then: if the record matches, place the corners and say "corners from last time (I detects
again)" instead of running detection; `I` and `R` stay the way out. Do not restore for a file whose
mtime or pixel size differs.

**Verify.** `qw_ui_test`: save a file with moved corners, reopen it, the four points come back where
they were and no detection happened; touch the mtime, reopen, detection runs instead; an older
two-field ledger still parses.

**Done.** The row grew optional fields instead of a second file: `src<TAB>result<TAB>crop<TAB>
WxH@mtime<TAB>corners<TAB>bends`. `Store` in `src/qw_progress.cpp` now holds two maps, `kv` (result)
and `crop` (the raw tail), so a save of one never rewrites the other, and a ledger written by 1.7.x —
two fields, no crop — is read as exactly that. New API: `qwProgressCrop`, `qwProgressCropSave`,
`qwFileStamp`; `setImage` restores after `detect()` when the size and the mtime both match and says
"corners from last time (I detects again)" in the status line; `applyWarp` and `saveAs` write the
record through `rememberCrop()`. Assertions: `qw_test` (round trip of all eight numbers, size and
mtime survive, `qwProgressMark` on the same row keeps the corners, a two-field row still reads as
done with no corners) and `qw_ui_test` (first visit detects, saving records, second visit returns the
exact corners with the status line, a touched file falls back to detection). One consequence worth
knowing: every `qw_ui_test` pass now starts with `freshLedger()`, because each pass works on
`examples/before.jpg` and a remembered bend would leak into the next pass's straight-edge
assertions.

## 9. Save As — done (1.8.0)

**Why.** Today a save always writes `<source>_rectified.<same format>` next to the source. That is
the right default and it should stay, but there is no way to say "into this folder, as a PDF, named
this" without moving files afterwards.

**Shape.** A `Save As…` command that opens the platform dialog (NSSavePanel on macOS, `GetSaveFileName`
on Win32, a small GTK-less dialog or a typeable path on X11 — the last one is why this is M, not S),
with the current name and folder pre-filled and a format popup that follows the file extension. The
shared model grows `saveAs(targetPath, err)` that reuses the warp/refine/enhance pipeline and skips
the `_rectified` suffix; the page list is untouched.

**Verify.** Model side in `qw_ui_test` (a `saveAs` into a scratch folder writes exactly that name and
format, and a name with no known extension is refused with a message). The three dialogs are
compile-and-read, like the DPI work.

**Done.** `QwUi::saveAs(target, err)` in the shared model; the warp/refine/enhance block of
`applyWarp` became `renderOut(out, refined, err)` so both saves produce identical pixels. The
extension decides everything: `qwFormatFromPath` + `qwFormatCanWrite` for images, a literal `.pdf`
for a one-page PDF at the current sheet size, and a refusal with a message for anything else — never
a half-written file. `_results` is untouched on purpose: a Save As is a copy, not a page of this
session's PDF, so it neither joins the list nor ticks a row. Win32 gets **Ctrl+Shift+S** →
`QW_KEY_SAVE_AS` → `QW_REQ_SAVE_AS` → `GetSaveFileNameW`, with the current name pre-filled and
`.png .jpg .tif .bmp .pdf` in the filter. macOS needed no new code: the result window's **Save…**
button is already an `NSSavePanel`, so it was already Save As, and the manual now says so instead of
adding a second path to the same dialog. Linux has no dialog here and keeps saving beside the
source.

## 4. Windows DPI awareness — done (1.7.5), cannot be verified here

**Why.** `src/ui_win32.cpp` never calls `SetProcessDpiAwarenessContext`, so at 150% Windows
bitmap-stretches the window: text and corner handles go soft, and the canvas stops being 1:1 with
the screen.

**Where.** `src/ui_win32.cpp` only. Opt in through `GetProcAddress` (the symbol does not exist on
older Windows, and the binary must still start there), then replace every literal pixel size with
`MulDiv(n, dpi, 96)` using `GetDpiForWindow`, and handle `WM_DPICHANGED` by resizing the window to
the suggested rect and rebuilding fonts.

**Assertions.** None possible on macOS. What can be done here: a compile-only check through CI, a
careful read of every `CreateFont`/`MoveWindow`, and a request for one screenshot from you at 150%.

## 10. Undo a save — done (1.8.1)

**Why.** Undo covers the corners, not the files. Batch work at speed produces the occasional wrong
page — four corners on the wrong photograph, Refine left on straighten, the wrong quality — and the
result is already written next to the source, with the row ticked. Today the way back is to notice
in the list, remember what the file looked like, and redo it by hand; on a 300-page job that is a
real cost. Every scanner app of this kind lets a page be redone.

**Shape.** Keep one generation, not a history: when a save overwrites an existing result (the same
`<name>_rectified` path), move the old bytes to `<name>_rectified.bak` before writing, and record the
page in the ledger as "redoable". A **Redo this page** command (`⌥⌘R` on macOS, `Alt+R` in the two
window builds) then loads the source again with the corners from item #8, optionally warps straight
away, and writes it back, swapping the `.bak` for the new bytes so the command can be pressed twice.
The `.bak` is dropped when the next page is saved or when the task is closed — one generation, no
piling up. A Save As never produces a `.bak`: it does not overwrite anything the app owns.

**Verify.** `qw_ui_test`: save a page twice with a different Refine setting, the second save leaves a
`.bak` holding the first bytes; the redo command restores the first state and the `.bak` holds the
second, so it works both ways; closing the task removes the `.bak`; a Save As over an existing file
creates none. macOS side: the menu item appears only when there is something to redo.

**Done.** The shape changed once the code was open: `applyWarp` picks a free name (`_rectified`,
`_rectified2`, …), so a save never overwrote anything and a `.bak` would never have existed. What
"undo" has to take back is therefore the file that was just added, not replaced — the result moves to
`<name>.undone`, leaves `_results` (with `_rowPage` and `_removed` shifted), loses its tick through
the new `qwProgressForget` (which keeps the corners from #8), and `QW_KEY_UNDO_SAVE` becomes
`redoSave` on the second press: back to its name, its page index, its tick, its ledger row. One
generation, replaced by the next save. macOS: Process ▸ Take the last save back (⌥⌘R); Windows and
Linux: Alt+R through `mapPageKey`. Assertions in `qw_ui_test`: 23 of them, both directions, the page
count going down and back, the `.undone` file appearing and being replaced, and `newTask` clearing
the history.

## 13. Multi-page TIFF output — done (1.10.0)

**Why.** TIFF is what every document scanner has produced for thirty years; a scanner tool that can
only hand back a PDF is half a tool, and a client who asks for "the scan" usually means the TIFF.
It is also the format that survives retouching: no re-encoding, no JPEG generation loss.

**Shape.** Our own baseline writer (`qw_tiff.h/.cpp`): little-endian, uncompressed, one strip per
page, IFDs chained, resolution written from the DPI setting, gray kept gray. The model gained
`saveTiff` next to `savePdf`, with the page-collection and target-naming pulled out into
`collectOutputPages` / `outputPathFor` so both exports read the same list. Keys: ⌥⌘T on macOS
(Process ▸ Save the pages as TIFF…), Alt+T through `mapPageKey` on Windows and Linux.

**Verify.** `qw_test`, "multi-page TIFF": fourteen assertions — header and magic, a chain of three
pages with their own sizes, uncompressed, the strip being exactly the pixels, the first page reading
back through the platform loader with the pixels that went in, a gray page staying one channel, an
empty image refused. `qw_ui_test`, "pages as one TIFF": sixteen assertions — two saved pages make a
two-page file, dropping a page makes the next export one page and leaves the first file alone, and
Save As to `.tif` writes a real TIFF.

**Done.** Written as planned. Two things fell out of it: the `.tif` extension on the portable back end
used to fall through to the PNG encoder (a `.tif` holding PNG bytes — now it calls the TIFF writer,
and `qwFormatCanWrite` says yes), and the test's own IFD walker read offsets with signed chars, so a
byte above 0x7F turned the next-IFD pointer negative and the walk stopped after one page. The writer
was right both times; the walker was wrong. `tiffutil -info` on the produced file reports both pages
at 300 dpi, RGB, uncompressed, which is the check that matters.

## 12. Folders listed in the order they were scanned — done (1.9.1)

**Why.** A folder was sorted with `std::sort` on the full path, which is ASCII order: `scan 1,
scan 10, scan 11, scan 2`. For a 300-page book that is not a nuisance, it is a wrong PDF that has to
be reordered by hand every single time — and the page order of the job is the order the folder was
listed in, so the mistake travelled into the file.

**Shape.** One comparator, `qwNaturalLess(a, b)`: walk both names, compare digit runs as numbers
(leading zeros ignored, more digits first), everything else case-insensitively, and names that run
out first come first. Used in `qwCollectImages` (what drag-and-drop and the CLI expand folders with)
and in `QwUi::openFolder`, so all three platforms and the batch list agree.

**Verify.** `qw_test`, "folder order": twelve assertions — 2 before 10 both ways, `007` = `7`,
case ignored, numbers at the end and in the middle, no number at all sorts first, a copy next to its
original still has exactly one order — plus a real folder of `p1 p10 p2 p20 p3` that must come back
`p1 p2 p3 p10 p20`.

**Done.** Written as above. The tie-break that returned `a < b` for names that compared equal broke
the "007 is 7" case (it fell through to ASCII and put `007.jpg` first); the comparator now returns
false there, which is what an equivalence class means for `std::sort`. Both places that list a
folder sort with the comparator, and the manual says the order out loud so nobody re-arranges by
hand out of habit.

## 11. A scan job that survives closing the app — done (1.9.0)

**Why.** The page list is this session's, so closing the window throws away the order of a 300-page
book that took an hour to arrange — and the ledger only remembers "done", not "in this PDF, on page
7". Reopening the folder rebuilds the list from `_results` in save order, which is not the order that
was chosen. Resuming a job across days means the arranging has to start over.

**Shape.** Write the job next to the ledger: a `job.txt` holding the page list as result paths in
order, the removed ones with their positions, the PDF sheet and the quality preset. Written on
`newTask`, on close and after every page operation (it is a few hundred bytes; no need for anything
cleverer). On opening a folder, if the job's paths are all still on disk, offer it — "Continue the job
you left (23 pages)" — instead of rebuilding from `_results`; any path that has since been deleted is
dropped with one line in the status. `New task` clears it, like everything else.

**Verify.** `qw_ui_test`: arrange four pages into a non-save order, drop one, write the job, read it
back, the order and the removed position survive; delete one result and the loaded job drops exactly
that page and keeps the rest. macOS: closing and reopening the app on the same folder shows the same
list.

**Done.** Written as planned, with two decisions taken in the code: the job is adopted silently rather
than offered through a dialog (a dialog in the middle of a batch costs more than a wrong list, which
one key undoes), and it is adopted only for a selection of more than one image, because one image is
a session and not a job. `job.txt` holds `qwjob<TAB>1`, `dir`, `sheet`, `quality`, `page<TAB>path` and
`gone<TAB>place<TAB>path` — plain text, repairable by hand. `writeJob()` runs after every change that
outlives the process (save, save taken back or put back, move, remove, restore, sheet, quality);
`continueJob()` drops pages whose files are gone, counts them into the status line and clamps
remembered places. 30 assertions in `qw_ui_test` cover the order surviving, the removal coming back to
the same place, a deleted result dropping alone, another folder starting clean, and `newTask` deleting
the file.

One bug found by the tests: `openList` selects a row *after* adopting the job, and selecting a row
writes its own status, so "Continued the job you left" was being overwritten a moment later — the
note is now kept in `_jobNote` and said again once the row is picked.

## 5. OCR and searchable PDF — parked

**Why it is not in the queue.** Two independent costs, both structural:

1. Recognition is per-platform, and one of the platforms has nothing: Apple Vision
   (`VNRecognizeTextRequest`) and `Windows.Media.Ocr` both exist and cost little; Linux has no
   first-party engine, so the button would be permanently greyed out there.
2. A searchable PDF needs an invisible text layer, which needs a font embedded in the file. Base-14
   covers Latin only; Chinese text means shipping a font subset, which breaks the one rule this
   project has kept since the first commit — no third-party runtime, ~1 MB binary.

If it is ever wanted, the shape is: a `QwOcr` interface (`bool recognize(const Img&, std::string&
text, std::vector<QwWord>& words)`), a per-platform implementation, `Tr 3` text drawn in the
existing content stream, and a font decision taken separately from the recognition work.

## Done

- **1. Quality presets in the UI** (1.7.1) — `QwQuality` in `include/qw_io.h` (High 92 / Balanced
  82 / Small 70), pref `quality` in the model, letter `q` on all three platforms, **Process ▸
  Quality** on macOS, and the preset named in the status line when the file written was JPEG.
  Assertions: the mapping and the out-of-range fallback, three encodes that must shrink in order,
  the model's cycle and label, and two real saves where Small must be smaller than High. 11 new
  assertions in `qw_test`, 5 in `qw_ui_test`.

  What the plan did not anticipate: the macOS result sheet is its own window class and could not
  reach the main window's accessor, so the pref is read through one file-scope helper
  (`qwQualityPref()`) that both use.

- **2. Page reorder and delete before the PDF** (1.7.2) — the PDF now reads a *page list* instead
  of `_results` directly: `pageCount() / pageAt / removePage / movePage / removedPageCount /
  restorePages()` in the model, with `_removed` holding each deleted page's original position so a
  restore puts it back where it was. macOS gets **Process ▸ Pages** — move up `⌥⌘↑`, move down
  `⌥⌘↓`, remove from the PDF `⌥⌘⌫`, put removed pages back `⌥⌘Z` — driven by the selected row, and
  a row that is not in this session's PDF says so instead of doing nothing. Deleting never touches
  the file on disk. 13 assertions in `qw_ui_test` (`pagePass`), 5 in the macOS self-test.

  Two real bugs came out of clicking through it, both worth the trip: the macOS PDF status line
  built its text with `%s` on an `NSString` path, so the file name showed as mojibake and the last
  argument swallowed the object (the file on disk was always fine, only the label was wrong — the
  fix is the `%@` key); and `-application:openFile:` sent a dropped folder straight to `loadPath:`,
  so the window complained "cannot read this file" before the batch list loaded correctly. Two
  things the plan did not anticipate at all: the platform pref default for the sheet (`PdfSize`)
  fell through to *the scan's own size* while the shared model defaulted to A4, and the page
  operations only exist in the macOS menu — Windows and Linux have the model API but no row
  affordance yet.

- **3. Edge midpoint control points** (1.7.4) — eight handles instead of four. `orderHandles()` in
  `src/qw_core.cpp` sorts corners exactly as `orderPoints()` always has and carries the four edge
  midpoints through the same permutation, so a midpoint can never end up attached to the wrong
  edge; `warpByMesh()` builds a 3×3 grid (corners, edge midpoints, and a centre point from the
  Coons formula `0.5·(sum of edge midpoints) − 0.25·(sum of corners)`) and samples it as four
  bilinear cells, keeping the 4×4 supersample and the 60 MP guard from `warpByQuad()`. The model
  stores each bend as an **offset from its own edge midpoint**, so moving a corner carries the bend
  along with it; a bend never snaps, `Delete` straightens the selected edge, `M` straightens all
  four, and the outline follows the bend so what you drag is what gets sampled. Export and preview
  only take the mesh path when a bend is actually moved — with all eight points untouched the bytes
  are identical to 1.7.3. 8 assertions in `qw_test` (straight mesh ≈ `warpByQuad` within 6/255, a
  raised midpoint lands on that row, bending must change the output, ordering agrees with
  `orderPoints`), 11 in `qw_ui_test` (`meshPass`), 3 in the macOS self-test.

  The one design question worth recording: the first instinct was one homography per grid cell,
  which produces a visible double line along every shared edge, because two projective maps do not
  agree on where the shared edge's points go. Bilinear cells do agree, so the seams disappear by
  construction. The cost is that a big pull reads as a crease rather than a smooth bow — that is
  the interpolation being honest about what eight points can say. Screenshots come from
  `QW_SHOT_BEND="edge,dx,dy"`, a capture-only hook like the existing `QW_SHOT_HOVER`.

- **4. Windows DPI awareness** (1.7.5) — `enableDpiAwareness()` before the first window opts into
  per-monitor v2 through `GetProcAddress`, falls back to `SetProcessDPIAware`, and then to nothing,
  so an old Windows still starts. One factor (`gScale`, dpi/96) bridges the model's logical pixels
  and the screen: `qwPx()` on the way out (every command, every thickness, every font size),
  `qwLp()` on the way in (mouse, wheel, `WM_SIZE`, the remembered window size), and `measureText()`
  measures at the physical size and divides back because the model lays out with the answer.
  `WM_DPICHANGED` re-derives the factor, drops the font cache, takes Windows' suggested rectangle
  and relayouts. The remembered window size is now stored logical, so a 1240-wide window stays
  1240 logical wide on a 150% display.

  Honest limit: nothing here could be run. The compile is the CI `windows-latest` job; whether it
  *looks* right at 150% needs one drag on a scaled Windows screen, and if the corners drift from
  the pointer by half a point the fix is in `qwLp()`, not in the model. Worth recording from
  reading the code: `measureText()` is used twice for two different units — the model's layout
  (logical) and the text box in `render()` (physical) — which is the only place the two units meet
  in the same function, and the reason the divide is inside `measureText()` rather than at its call
  sites.

## 14. A folder that remembers its paper, quality and resolution — done (1.11.0)

**Why.** The job file already carried the sheet size and the quality preset, but only for a batch
that had pages in it: open a folder of one page and nothing was remembered, and the resolution was
never written down at all. What a folder wants is not really a property of a job — it is a property
of the folder, and it should survive finishing the batch, clearing the job and opening the same
folder a month later.

**Shape.** A second small file, `habits.txt`, one line per folder (`dir<TAB>sheet<TAB>quality
<TAB>dpi`, 240 folders at most), deliberately separate from `job.txt` so a clearing job does not
clear the folder's settings. `QwUi::applyHabitFor(dir)` runs on `openList`, `openFolder` and
`loadFile` and does nothing when the folder is the one already in effect, which is what makes it
safe to call on every row selection. The three setters call `saveHabit()`, so teaching is a side
effect of changing something, and `job.txt` gained a `dpi` line so the two documents agree.

**Verify.** `qw_test` has twelve assertions on the file itself (a folder with no line, two folders
kept apart, a re-teach replacing rather than appending, the empty path refused). `qw_ui_test` has
the model side: change all three in a folder, reopen in a new session and they come back; a second
folder is left alone until it is taught; alternating between the two keeps each its own; a batch in
the same folder inherits them too; and the status line says where they came from.

**Done.** 1.11.0. Version bumped, `QuadWarp.app` and the dmg rebuilt, both test binaries green on
macOS (290 assertions in `qw_ui_test`) and under Wine on the Linux box, Windows CI green.

## 15. Batch, two explicit verbs: skip the finished, redo every image — done (1.12.0)

**Why.** A batch found a way to mark a row done but no way to take that back, and no way to say
"this folder has forty pictures and five are left — put me on the five". The only route to either
was to finish the batch and clear it, which also threw away the page list.

**Shape.** Two commands, on every platform: *Skip the finished images* (⌥⌘D, `D` on Windows and
Linux) walks forward to the first row without a tick and says how many it went over, and *Redo
every image* (⌥⌘A, `A`) clears the ticks, the page list and the job file for the whole list while
leaving the output files on disk to be overwritten in place. The decay that had to be fixed first:
`progress.txt` used to forget a row by *deleting its line*, and `qwProgressDone` falls back to
"there is a result file next to the source" when a row has no line — so a forgotten row came back
done the moment the folder was opened again. `qwProgressForget` now writes a tombstone, a single
`-` in the file field, which `qwProgressDone` reads as "not done" before the guess is allowed to
run. The macOS front end does not hold the model, so it implements both verbs natively against its
own `_doneIdx` / `_pdfPages` / `_pdfRemoved`.

**Verify.** `qw_test` has the tombstone on its own (forget, still not done after forgetting twice,
done again once re-marked). `qw_ui_test` has `redoPass`: a three-picture batch with two saved, skip
landing on the third and saying "skipped 2", a second skip staying put and saying there is nothing
to skip, redo leaving the page count, the ticks, the selection and the job file empty — and the
saved pictures still on disk — then reopening the folder in a new session with no ticks left, and
saving again ticking the row as before. The pass starts from an empty directory, because a result
left over from an earlier run would itself be read as "already done".

**Done.** 1.12.0. Version bumped, `QuadWarp.app` and the dmg rebuilt, macOS green (`qw_test` all
passed, 314 assertions in `qw_ui_test`), the 47-check window self-test passed, Wine on the Linux
box green. 1.12.1 then fixed what that work uncovered in CI: the macOS job had been red at Test
since 1.10.0, so the failing assertions are now lifted into check annotations and the cause — a
literal width asserted against an ImageIO TIFF — is gone. All three platforms are green again.
