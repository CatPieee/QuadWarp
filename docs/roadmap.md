# Where QuadWarp is, and what comes next

_Written 2026-12-31, after 1.6.0 (cleanup modes, multi-page PDF, 300 dpi metadata) and updated for 1.7.0._

## What a scan app is judged on

Read ten of them (Zoho Scanner, Paperwren, Doc Scanner, Adobe Scan, Universal Scanner,
Zency Scan, CamScanner) and the feature list is nearly identical. It is not four corners — we
already do that, and in some ways more honestly (supersampled warp, magnetic corners, a real
magnifier). The list splits into four groups:

1. **Geometry after the crop.** Edges, perspective, then: straighten the last degree or two,
   trim the sliver of table that came with the page, and a slim white border so the scan does
   not look cut off.
2. **Cleanup.** Shadows and uneven light gone, "clean colour" white paper, black & white for
   printing, quality presets with the file size shown *before* saving.
3. **The document.** Multi-page PDF, page size (A4 / Letter / auto), margins, reorder and
   delete pages, merge and split.
4. **Text.** OCR, searchable PDF, search inside scans. Platform-bound; deliberately out of scope
   here (Apple Vision / Windows.Media.Ocr / nothing on Linux — a three-way split that belongs
   in a separate decision, not in a one-hour pass).

## Done

| Version | What |
| --- | --- |
| 1.5.x | Perspective warp with 4× supersampling, detection, batch queue with a ledger that survives restarts, magnifier, undo, themes, both languages |
| 1.5.2 | Magnetic corners with a Cmd/Ctrl override, a magnet that lets go when fought, brackets as feedback |
| 1.6.0 | Cleanup (Original / Grayscale / Black & white / Shadow off) on preview *and* file, multi-page PDF, 300 dpi written into PNG and JPEG |
| 1.7.0 | Refine (straighten ±6°, trim the margin) on preview *and* file, PDF on A4 / Letter with an 18 pt margin or the scan's own size, PDF info dictionary (Title / Producer / CreationDate), file size in the status line after a save |
| 1.12.1 | The macOS CI job had been red at the Test step since 1.10.0, and its log needs admin rights to read — so the failing assertion is now lifted into an annotation, and it turned out to be a literal: Save As to `.tif` went through ImageIO on macOS (free to write a thumbnail IFD first) and the test asserted the width `1787`, a number that rounds a pixel differently on another compiler. Save As now writes `.tif` with our own writer on every platform, and the assertion compares the read-back against the page in the file rather than a constant. All three platforms green |
| 1.12.0 | A batch gets two explicit verbs: *skip the finished images* (⌥⌘D / `D`) walks to the first row without a tick and says how many it went over, *redo every image* (⌥⌘A / `A`) clears the ticks, the page list and the job file while leaving the output files to be overwritten in place — and `qwProgressForget` now writes a tombstone (`-`) instead of deleting the line, because a forgotten row used to come back done through the "a result sits next to the source" fallback |
| 1.11.0 | A folder keeps its own paper, quality and resolution: `habits.txt` holds one line per folder (`dir<TAB>sheet<TAB>quality<TAB>dpi`), `applyHabitFor` runs on every open — batch, folder or single picture — and says "This folder keeps A4 · Balanced · 200 dpi" in the status line, while `setPdfSize` / `setQuality` / `setDpi` write it back, so a change *is* the teaching. A folder nobody has taught is left alone, two folders never leak into each other, and the job file gained a `dpi` line so a resumed batch comes back at the resolution its pages were scanned at |
| 1.10.0 | Multi-page TIFF: `qwWriteTiffMulti` writes the page list as one baseline TIFF with our own encoder (no compression, no re-encoding, DPI written, gray stays gray), reachable as ⌥⌘T on macOS and Alt+T on Windows and Linux; `savePdf` and `saveTiff` now share `collectOutputPages` and `outputPathFor`. Save As to `.tif` on the portable back end used to fall through to PNG and now writes a real TIFF |
| 1.10.1 | TIFF can be read back on Windows and Linux: `qwReadTiffPage` reads baseline TIFF with our own code (both byte orders, IFD chain with a page count, strips, 8-bit gray/RGB/RGBA, `WhiteIsZero` flipped, uncompressed or PackBits, LZW refused), so a `.tif` saved by the portable build is no longer a one-way door; `qwctl` and `qw_eval` link `qw_tiff.cpp` so the Windows/Linux build is green again, and the two tests gained the assertions that had been failing there |
| 1.9.1 | Folders are listed the way they were scanned: `qwNaturalLess` compares digit runs as numbers ("scan 2" before "scan 10", "007" = "7") and ignores case, and both the folder scan and `qwCollectImages` sort with it, so a batch arrives in page order |
| 1.9.0 | The job survives the app: `job.txt` next to the ledger holds the page order, the pages taken out and where they were, the sheet size and the quality preset; reopening the folder continues it, dropping only the results that are no longer on disk, and `New task` clears it |
| 1.8.1 | A save can be taken back: ⌥⌘R (Alt+R on the window builds) moves the just-written result to `<name>.undone`, drops it from the PDF page list and from the ledger, un-ticks the row and leaves the source with its corners — pressing it again puts the file back where it was. Nothing is deleted, and only one generation is kept |
| 1.8.0 | The corners a page was left with come back with it: saving writes the four corners and any edge bends into the batch ledger (same row, optional fields, an older two-field ledger still reads), and reopening that file places them again with the status line saying so — "corners from last time (I detects again)". Only used when the picture is the same size and its mtime is unchanged, so a replaced scan still goes through detection |
| 1.8.0 | Save As: `saveAs(path)` in the shared model with `renderOut` split out of `applyWarp`, so both saves produce identical pixels; the extension picks the format (`.png .jpg .tif .bmp .pdf`, the last as a one-page PDF), an extension it cannot write is refused with a message, and a Save As deliberately does not join the page list. Windows: Ctrl+Shift+S with a real save dialog; macOS already had one in the result window; Linux has no dialog |
| 1.7.10 | The tests stopped assuming a POSIX filesystem, which is what had the Windows job red since 2026-12-30: scratch paths come from `fs::temp_directory_path()` instead of a hard-coded `/tmp` (a `/tmp` path on Windows means the root of whatever drive the runner is on), and every file the tests read back goes through `fs::u8path` + `std::ifstream` instead of a narrow `fopen`, which on Windows goes through the ANSI code page and misses a result named `before_校正.pdf`. Found by cross-compiling the two test binaries with MinGW and running them under Wine on the Linux build box: 4 failing assertions, 174 passing, all four in the PDF read-back |
| 1.7.9 | The batch list says where each finished row ended up: a row that contributed a page reads "done · p.3" instead of a bare "done", so a PDF that was reordered can still be read against the list. Which page a row owns is kept as a cache (`_rowPage`) that a save, a removal, a move or a restore updates, instead of asking the progress ledger on every frame |
| 1.7.8 | Page operations reach Windows and Linux: four model-level page keys move the page a row produced, take it out of the PDF and bring it back, sent as Alt+↑ / Alt+↓ / Alt+Delete / Alt+Z by the two windows — the same model calls the macOS Pages menu makes, and `pageOfRow` answers which page belongs to a row from the progress ledger |
| 1.7.7 | Opening several files at once is one batch: Finder's per-file `openFile:` calls are collected for 0.12 s and flushed together, so a multi-selection (or several dropped files) no longer loads one after another and keeps only the last |
| 1.7.6 | The grayscale assertion says what it means on every platform: stb's JPEG writer has no one-component mode, so `qw_ui_test` now accepts a three-channel file whose pixels are all gray (CI on Linux and Windows had been red since the cleanup filters landed while macOS, which writes a true 1-channel JPEG, stayed green) |
| 1.7.5 | Windows DPI awareness: the process opts into per-monitor DPI (v2, then the Vista call, then nothing, all through `GetProcAddress`), every coordinate crossing between the model's 96-dpi logical pixels and the screen goes through one scale factor, fonts are measured and hinted at the physical size, and `WM_DPICHANGED` relayouts instead of blurring |
| 1.7.4 | Edge midpoint handles: eight handles instead of four, so a folded corner or a curved spine can be pulled back — the warp becomes a 3x3 mesh with bilinear cells, the outline follows the bend, `M` (or Process ▸ Put the edges back straight) straightens everything again, and with all eight points unmoved the output stays pixel-identical to 1.7.3 |
| 1.7.3 | Paths that are not ASCII come out right everywhere: the PDF Title is written as UTF-16BE instead of raw bytes (a Chinese file name used to read as mojibake in every viewer), and on Windows the settings folder comes from the wide environment while the settings and the progress ledger are read through wide paths, not the ANSI code page |
| 1.7.2 | Page list before the PDF: move a page up or down, take one out, put it back (`⌥⌘↑ ↓ ⌫ Z` on macOS), on a list that never touches the files on disk; macOS PDF status line no longer mangles non-ASCII paths |
| 1.7.1 | Saving preset in words (High / Balanced / Small, JPEG 92 / 82 / 70) as a saved setting, `q` steps it on all three platforms, **Process ▸ Quality** on macOS, and the status line names the preset it wrote with |

## This pass (1.7.0, shipped)

Chosen because they are the geometry and document gaps that every one of those apps has and we
do not, they need no new dependency, and they are cheap to test:

- **Refine** — one toolbar button cycling `Off / Straighten / Straighten + trim`.
  - _Straighten_: residual skew from the projection profile of the ink mask, ±6°, applied only
    when it is worth at least a quarter of a degree. The warp leaves the last degree or two;
    this is what makes lines sit flat instead of "almost flat".
  - _Trim_: cut uniform paper-coloured bands from the four edges (a sliver of table, the shadow
    line at the fold), then keep a 2 px inset so nothing is clipped.
- **PDF page size and margins** — A4 or Letter (orientation from the scan) with a small margin,
  or "fit the scan" as before. A scan is made to print; a page that is 428.88 pt wide prints
  nowhere.
- **PDF document info** — Title, Producer, CreationDate, so a reader shows something sane.
- **File size in the status line** after every save, because "is this small enough to email" is
  the question the next click always asks.

## Next

Split out into `docs/next.md`, one item at a time, with the files to touch, the assertions to add
and what "done" means for each:

1. Page reorder and delete before the PDF — a page list, editable, that the PDF is written from.
2. Edge-midpoint control points — a page with a folded corner is not a quadrilateral.
3. Windows DPI awareness — needs a 150% Windows screen to verify on, which this one is not.
4. OCR and searchable PDF — parked, with the reasons written down in `docs/next.md`.

This list is the short version; `docs/next.md` is the one that gets edited as items are picked up.
