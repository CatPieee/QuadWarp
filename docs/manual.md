# QuadWarp manual

A small local tool: open an image, click the four corners you want squared up, get a
straight rectangle back.

The current build is native C++ / Objective-C++ that only calls the frameworks the
operating system already ships (Cocoa, ImageIO, CoreGraphics on macOS; Win32 + GDI on
Windows; X11 + FreeType on Linux). No Python, no Qt, no OpenCV.

- The whole app is about 1 MB (460 KB executable, universal arm64 + x86_64 on macOS)
- Launch to window: about 0.4 s
- 2600×2000 skewed photo to 1785×2524: about 60 ms
- Detection on a 2600×2000 image: about 0.3 s

Features: detection, live preview, output-ratio presets, full-resolution output,
`<name>_rectified.png` naming, clipboard paste, one-key new task, English and Chinese UI.

## Using it

1. Open the app (macOS: double-click `QuadWarp.app`; Windows: `QuadWarp.exe`; Linux: `./QuadWarp`).
2. Bring an image in, any of three ways: click **Open**, paste from the clipboard, or drop a file onto the window.
3. Click the four corners in **any order** — the app works out which one is top left.
4. When the preview on the right looks right, press **Return** (or click **Warp**). The result window appears; **Save…** writes PNG or JPG. The default name is `<original-name>_rectified.png` in the folder of the source image, so pressing Return again is enough.

**Language**: the button at the right end of the toolbar switches between English and
Chinese at any time. The app follows the system language on start; `--lang en` or
`--lang zh` forces one. The UI language also sets the export suffix: English UI writes
`_rectified`, Chinese UI writes `_校正`.

**Theme**: the app follows the system light/dark setting and repaints live when it
changes. The button left of the language switch cycles `Auto → Light → Dark`, and the
View menu carries the same three choices. `--theme dark`, `--theme light` or
`--theme auto` pins it for one run.

**Snap** (the button after **Detect**, labelled `Snap: On` / `Snap: Off` so the state is
never a guess) keeps every point on the paper edge: a point you click or drag is pulled
onto the nearest strong corner within 14 screen pixels. It is on by default and remembered
between launches.

Three ways out of a corner you do not want:

- **Hold `Cmd`** (Windows and Linux: `Ctrl`) while clicking or dragging: the magnet is
  flipped for that one point only, and the toggle is left where it was.
- **Fight it anyway**: if a dragged point keeps getting pulled back, the magnet lets go on
  its own — a pointer that stays more than 4 px away from the corner and keeps moving for
  0.45 s means you are aiming somewhere else, so the rest of that drag follows the pointer
  and a short confirmation fades in. The next drag is magnetic again.
- **Switch it off** in the toolbar (macOS also `Shift+Cmd+S`) when you want it off for a
  whole page or a whole batch.

On macOS the two on/off options (**Auto-detect on load**, **Live preview**) sit in the
View menu; the toolbar keeps the buttons only.

## What the window tells you

The toolbar reads in four groups, split by thin rules: the file buttons, the output size,
the corner tools, and the theme switch pinned to the right end.

The right end of the status bar is a standing readout — `Output 1787 × 1487 · 38%` once
four corners are set — so the size you will get and how far you are zoomed in are always
on screen. The left end carries the passing message ("4/4 corners set…", "Magnet let go…")
and gets clipped rather than run underneath when it is long. Scroll to zoom; the number
follows. The handle you last touched wears a second ring, so it is clear which point a
drag or an arrow key will move.

## Cleanup and the PDF

A photo of a page is not a scan yet. The **Cleanup** button cycles four states and applies the
one you pick to the warped page — the preview and the file you save both go through it, so the
panel never lies about what you are about to get:

- **Original** — untouched, the warp's own output.
- **Grayscale** — luminance only plus a mild unsharp mask. One channel, so the file is smaller too.
- **Black & white** — Sauvola local threshold: paper turns white, type turns black, and a lamp
  falling across the page does not turn half of it into ink. Anything clearly darker than the
  page's own paper level stays ink, so a solid black stamp does not vanish.
- **Shadow off** — divides the image by a heavily blurred copy of itself. The lamp gradient and
  the vignetting flatten out, the type survives, colour is kept.

The choice is remembered between launches. There is no "apply" step: change it and the preview
follows.

## Refine

Four corners get you close; the page left over is still a photograph of paper. The **Refine**
button sits next to Cleanup and cycles three states, applied to the warped page before the
cleanup runs:

- **Off** — the page is left exactly where the four corners put it.
- **Straighten** — measures the leftover tilt (ink projected onto rows and columns, searched
  ±6° in 0.2° steps) and turns the page level. Below 0.25° it does nothing: resampling for a
  tilt nobody can see only costs sharpness.
- **Straighten + trim** — then cuts the desk edge off. A row or column counts as margin when it
  is nearly flat and either close to the paper's own brightness or already only a thin sliver;
  every edge is capped at a third of the side and 2 px of paper are left so the cut line is not
  visible. A page filled to the edge stays as it is.

Straightening is reported in the status line (`straightened 2.5°`, `trimmed`) so you can see what
happened. On macOS the same three states are in **Process ▸ Refine**.

**PDF** writes one file with every page this session finished, in list order, next to the source
(`<name>_scanned.pdf` / `<name>_扫描件.pdf`). The sheet is chosen in **Process ▸ PDF page**
(macOS) and defaults to A4:

- **Fit the scan** — the page is as big as the scan, exactly as before.
- **A4** / **Letter** — the scan is scaled to fit inside the sheet minus an 18 pt margin and
  centred, so the page matches the paper in the printer. A landscape scan automatically gets a
  landscape sheet.

The document itself carries Title (the file's base name), Producer, Creator and CreationDate, so
a viewer's title bar shows the page name instead of `Untitled`. If nothing has been saved yet,
the PDF is just the current warp.

Files carry their resolution: 300 dpi by default, written into PNG (`pHYs`) and JPEG (JFIF
density) alike, which is what makes "print at actual size" behave.

## Formats and channels

The file you open decides both the output format and the number of channels: open a TIFF,
the result is a TIFF; open a grayscale JPEG, the result is a grayscale JPEG; open a PNG
with transparency, the result is a PNG with the alpha channel intact. Nothing is converted
on the way through, and there is no format menu to set.

To write something else, change the extension in the save dialog (macOS) — the extension
you type wins. The same rule applies on the command line:

```
qwctl auto page.tif            # -> page_rectified.tif
qwctl auto page.tif --out x.png  # TIFF in, PNG out
qwctl auto page.jpg --jpeg     # source already JPEG, same thing
```

macOS reads and writes whatever ImageIO supports on that machine (PNG, JPEG, TIFF, BMP,
GIF, WebP, HEIC, PSD, TGA — WebP writing needs macOS 14). Windows and Linux use the bundled
stb decoders: PNG, JPEG, BMP, TGA, GIF, PSD, PNM, HDR in; PNG, JPEG, BMP, TGA out. Requesting
a format that cannot be written falls back to PNG.

## Saving quality

JPEG is the only lossy format here, so it is the only one with a choice to make: **High**
(92), **Balanced** (82) or **Small** (70). On macOS it is under **Process ▸ Quality**, and the
letter `q` steps to the next one on all three platforms — the same key style as `r`, `f`, `n`.

It is a saved setting, not a per-save dialog, and it shows up twice: in the status line when you
change it, and after a save next to the file size (`Saved … · 1.2 MB · Balanced`). PNG, TIFF and
BMP ignore the preset entirely — there is nothing to squeeze — so the line does not mention it.

## Detection

When an image is opened or pasted (**Auto-detect on load** is on by default), the app
looks for the quadrilateral that most looks like one sheet of paper or one screen, drops
four points on it, and lets you drag them for fine-tuning. **Smart detect** (Cmd+I /
Ctrl+I) runs it again at any time.

Three steps:

1. **Candidates** — five edge masks (two hysteresis-threshold pairs in the Canny spirit,
   where a weak edge survives while it touches a strong one; a Gaussian-window adaptive
   threshold; Otsu and its inverse). Each mask is hole-filled, its connected components
   are taken, and each hull yields two quads: one by repeatedly dropping the dullest
   vertex, one from the minimum-area rotated rectangle. The rectangle hugging the image
   border is rejected — it always exists and means nothing.
2. **Scoring** — four things: edge support along the four sides (0.45), area share
   (0.25), how well the shape fills its bounding rectangle (0.17), and how close the
   corners are to right angles (0.13).
3. **Refinement** — for the winning quad, each side searches along its normal for the
   strongest gradient (40 samples), the samples are fitted with a Huber-weighted line,
   and four lines are intersected pairwise. This pulls corners back to 2–3 pixels even
   when a shadow pushed them tens of pixels off.

The status bar reports a confidence score:

- above 90%: usually good to go as-is
- 55–90%: normally right, glance at the preview
- 40–55%: points are given but marked unsure, nudge them
- below 40%: treated as "not found" (for example a picture full of scattered objects);
  the points are cleared so you can click them yourself instead of being handed a wildly
  wrong frame

Measured: an ordinary skewed sheet lands within 2–3 pixels at 0.9 confidence; a handwritten
card on a pale desk is around 0.5 and worth a look; a dark pile of overlapping documents
drifts, which is what the fine-tuning is for.

## Details worth knowing

- **Four points mean a perspective transform (homography), not an affine one.** An affine
  transform handles three points and keeps parallel lines parallel; squaring up a general
  quadrilateral needs a projective transform.
- **Automatic ordering** — the four points are re-sorted to top-left, top-right,
  bottom-right, bottom-left, so clicking order does not matter.
- **Output ratio** — four points alone cannot fix the true aspect ratio (that ambiguity is
  built into projective geometry). The default is an estimate from the points; better to
  pick a ratio: A4 portrait / A4 landscape / 1:1 / 16:9 / business card. With a ratio you
  only set the width and the height follows. Pick **Custom** to type both.
- **Output resolution** — resampled from the full-resolution original, never from the
  on-screen preview.
- **Supersampling before shrinking** — up to 4×4 source samples per output pixel, then
  area-averaged down. Without it, printed halftones and fabric weave turn into shifting
  speckle (that was the origin of the "noisy output" in the first version).
- Preview is a low-resolution fast render; the export is full precision.
- HEIC / TIFF / WebP are supported, and phone photos are turned upright by their EXIF
  orientation.
- On Windows the window is DPI aware: at 125% or 150% the text, the frames and the corner
  handles are drawn at that scale instead of being stretched, and dragging the window to a
  screen with another scale relayouts it instead of blurring it.
- Paths with Chinese (or any non-ASCII) characters work everywhere, including the PDF's
  document title and the settings folder on Windows, where a user name with Chinese characters
  used to land the settings in a folder with a mangled name.

## Keyboard

| Action | How |
| --- | --- |
| Open an image | Cmd+O (Ctrl+O), or drop a file on the window |
| Paste from clipboard | Cmd+V (Ctrl+V; not on Linux) |
| Smart detect | Cmd+I (Ctrl+I) |
| New task (clear everything) | Cmd+N (Ctrl+N) |
| Zoom | wheel / trackpad, around the cursor |
| Pan | right-drag, or Option + left-drag |
| Nudge a point | select it, then arrow keys (Shift = 10 px); a bend point nudges too |
| Remove a point | right-click it, or select and press Delete (a bend point straightens its edge) |
| Straighten every edge | M |
| Start over | R |
| Fit to window | Cmd+F (Ctrl+F) |
| Move a row's page up / down in the PDF | Alt+↑ / Alt+↓ (Windows, Linux; macOS uses Process ▸ Pages) |
| Take the last save back (or put it back) | ⌥⌘R (macOS), Alt+R (Windows, Linux) |
| Save the page list as one TIFF | ⌥⌘T (macOS, Process ▸ Save the pages as TIFF…), Alt+T (Windows, Linux) |
| Skip to the first picture still to do | ⌥⌘D (macOS, Batch ▸ Skip the finished images), `D` (Windows, Linux) |
| Make the whole batch to do again | ⌥⌘A (macOS, Batch ▸ Redo every image…), `A` (Windows, Linux) |
| Take a row's page out of the PDF | Alt+Delete (Windows, Linux) |
| Put removed pages back | Alt+Z (Windows, Linux) |
| Magnetic corners on/off | toolbar button (macOS also Shift+Cmd+S) |
| Skip the magnet for one point | hold Cmd (Ctrl) while clicking or dragging |
| Save As (Windows) | Ctrl+Shift+S — pick folder, name and format |
| Warp | Return |
| Save the result (result window) | Return |
| Save As (result window, macOS) | **Save…** / **Save as…** in the result window is a save panel already |
| Copy the result image (result window) | Cmd+C (Ctrl+C) |
| Leave the result window without saving | Esc |

A loupe sits in the bottom-right corner, showing ±9 pixels around the cursor so corners
are easy to hit.

The first click after switching back from another window only brings the window forward;
it does not add a corner. The second click places the point.

## First launch

The macOS build is signed ad-hoc (no paid Apple Developer account), so the first launch
may say "cannot be opened because the developer cannot be verified". Right-click the app,
choose **Open**, then **Open** again — once is enough. Windows may show SmartScreen: click
**More info → Run anyway**.

## Layout

```
CMakeLists.txt          build: app bundle, CLI, tests, ctest
include/ src/           sources: algorithm core, image I/O, UI model, per-platform UI
resources/              icon, Info.plist template
scripts/build.sh        one-shot macOS build and packaging
scripts/make_dmg.sh     package dist/QuadWarp-<version>-macOS.dmg
docs/                   this manual, internals, platform notes
examples/               sample input, its output, UI screenshots
```

## Changing it

Edit the files under `src/`, then from the project root:

```bash
bash scripts/build.sh          # macOS, no CMake needed
```

A few seconds later you have a fresh `QuadWarp.app`. The algorithm lives in
`qw_core.cpp`, the macOS window in `qw_ui.mm`, the shared UI logic in `qw_ui_model.cpp`.
After changing the algorithm, run the regression test (see
[`internals.md`](internals.md)).

## Batch

Open several images at once, or a whole folder. The list appears on the left; each row is one
file, the current one is highlighted, and saved ones get a tick.

- A folder is listed the way it was scanned, not the way a computer sorts text: `scan 2` comes
  before `scan 10`, `007` and `7` are the same number, and upper or lower case does not decide.
  That ordering is the page order of the PDF, so a folder of 300 scans arrives numbered 1 to 300
  without any arranging.

- Finishing a page shows the result with three ways out: **Save & next** (Return) writes
  `<name>_rectified.<ext>` next to the source and loads the next unfinished image, **Copy & next**
  (Cmd+C) puts the result on the clipboard and moves on, and **Save as…** (Cmd+S) picks a folder.
  Esc skips the page and leaves it in the queue. On Windows and Linux Return saves and moves on
  in one step.
- The corners come back with the file. Saving a page writes its four corners (and any bends) into
  the same ledger, so reopening that file later shows the page as you placed it, with the status
  line saying so — **I** detects again, **R** clears. The record is only used when the picture is
  the same size and its modification time has not changed; edit or replace the scan and detection
  runs as usual.
- Progress survives the session: a small ledger in the settings folder records every finished
  image with its result, and a `<name>_rectified` / `<name>_校正` file next to the source counts as
  done even without a record. Reopening the same folder keeps the ticks and starts on the first
  page still to do; deleting a result puts that page back in the queue.
- A single image behaves exactly as before: list hidden, save dialog shown.
- Step through by hand with `Cmd+]` / `Cmd+[` (macOS) or `Ctrl+Right` / `Ctrl+Left`.
- Selecting five photos in Finder and choosing **Open** is one batch of five, not five loads in a
  row: the app waits a tenth of a second for the rest of the selection to arrive. The same is true
  for dropping several files on the window or on the icon.
- Folders can also be dropped on the window, and on Linux the built-in picker has an
  "All in folder" button.

## Skipping ahead, and starting over

Two verbs in a batch, both under **Batch** on macOS:

- **Skip the finished images** (⌥⌘D, or `D` on Windows and Linux) moves the cursor to the first row
  without a tick and says "Skipped 2 finished ones". Nothing to skip says "Nothing to skip"; the
  bottom of the list says there is nothing finished below.
- **Redo every image…** (⌥⌘A, or `A`) clears every tick, the page list and the resumed job, so the
  folder starts again from the first picture. The result files on disk are **not** deleted — they are
  overwritten when you save again — but the app stops treating them as done, so reopening the folder
  after a redo does not quietly tick them back.

A redo is the way to change the paper size or the quality for a folder you already finished, or to
talk yourself out of a batch you had half done. It cannot be undone, so it asks first on macOS.

## Pages before the PDF

The PDF is written from a **page list**, not straight off the pile of files this session saved. The
list starts as everything you produced, in order, and you can edit it before exporting — without
touching anything on disk. A page you take out is still saved as its own file; it just is not in
this PDF.

On macOS, select a row in the list on the left and use **Process ▸ Pages**:

| Menu item | Keys | What it does |
| --- | --- | --- |
| Move page up | `⌥⌘↑` | One place earlier in the PDF |
| Move page down | `⌥⌘↓` | One place later |
| Remove page from the PDF | `⌥⌘⌫` | Out of this PDF, file untouched |
| Put removed pages back | `⌥⌘Z` | Back where they were, not at the end |

The status line counts what is left — "Removed from the PDF (1 page left)", "Moved to page 2 of 2",
"All 2 pages are back" — and the PDF button exports exactly the list you see. Rows that are not part
of this session's PDF (an older result already on disk, say) answer "that row is not in this PDF"
instead of silently doing nothing.

A finished row says which page it took: **done · p.3** means that file is page 3 of the PDF you are
about to export, which is not always the row's own place in the list — move pages and the numbers
follow. A plain "done" means the file is saved but is not part of this PDF (it came from an earlier
session, or its page was taken out).

The two window builds have no page list to click in, so the same four operations are on the keyboard
and they act on the row the list is showing: **Alt+↑** / **Alt+↓** move that row's page one place,
**Alt+Delete** takes it out of the PDF, **Alt+Z** puts the removed pages back where they were. Click a
row first — the page being moved is the one that row produced, not the one at the top of the list.

## A TIFF of the pages

**⌥⌘T** (macOS, Process ▸ **Save the pages as TIFF…**) or **Alt+T** on the two window builds writes
the same page list the PDF button uses as one multi-page TIFF, `<name>_scanned.tif` beside the source.
Nothing is re-encoded and nothing is compressed: the pages are the pixels that were saved, which is
what makes a TIFF the right thing to hand over when someone else will run OCR on it, retouch it, or
archive it for a decade. The resolution in the file is the one in the DPI setting; gray pages stay
gray, so a black-and-white scan is a third of the size of an RGB one.

The writer is our own (baseline TIFF, little-endian, one strip per page), so the file is the same on
all three platforms and no library is involved. It also means **Save as… → `.tif`** now really writes
a TIFF, on every platform — a `.tif` holding PNG bytes, which is what the portable build used to do,
is the kind of lie a file extension must not tell.

## The job picks up where you left it

A batch is not over when the window is. Everything the page list holds — which pages are in the PDF,
in what order, which ones you took out and where they came from, plus the sheet size and the quality
preset — is written next to the ledger as `job.txt`. Open the same folder again (File ▸ Open folder,
or whatever way you got the list last time) and the whole arrangement comes back, with the status
line saying "Continued the job you left (23 pages)".

Nothing is silent about it: if a result has been moved or deleted between sessions, that page is
simply gone and the line says how many — "23 pages, 1 gone". If every page of the job has vanished,
the folder opens empty rather than pretending. Jobs belong to their folder, so a different folder
starts with a clean list. **New task** throws the job away on purpose: that is how you say the batch
is finished.

## The folder remembers what it needs

Paper, quality and resolution belong to the folder, not to the app. Change any of them while a
folder is open and that folder has been taught: the next time it is opened — as a batch, as a
folder, or by opening one picture from it — the status line says "This folder keeps A4 · Balanced ·
200 dpi" and the toolbar is already there. A folder nobody has taught is left exactly as it is, so
nothing changes behind your back.

The three are kept per folder, so a folder of A4 minutes and a folder of Letter invoices each come
back as themselves even when you alternate between them. They live in `habits.txt` next to the
settings; deleting a line (or the whole file) is how you forget a folder. `QW_CONFIG_DIR` moves the
file with the rest of the settings.

## Taking a save back

A page saved in haste is one key away from undone: **⌥⌘R** (macOS, Process ▸ **Take the last save
back**) or **Alt+R** on the two window builds. The result file is moved aside to
`<name>.undone` rather than deleted, it leaves this PDF, the row loses its tick, and the source comes
back with its corners still in place — so the usual fix is Refine or quality, then Return. Press the
same key again and the file goes back to its name, to its page and to the list, tick and all.

Only the last save is kept, and saving anything new replaces what was moved aside, so no pile of
`.undone` files accumulates. **New task** forgets the history. Deleting the `.undone` file by hand is
the same as saying the page is really gone.

## Saving where you want

Return saves where it always did — `<name>_rectified.<format>` next to the source — and that is
the right answer most of the time. When it is not, **Ctrl+Shift+S** (Windows) opens a real save
dialog: folder, name, and a format popup that decides the file type from the extension
(`.png .jpg .tif .bmp .pdf`; `.pdf` writes a one-page PDF on the current sheet size). An extension
the app cannot write is refused with a message instead of a half-written file.

On macOS the result window's **Save…** button already *is* a save panel, with the name filled in and
the same five formats plus PDF, so nothing extra is needed there. The Linux window has no dialog of
its own — it saves beside the source like Return does.

## Bending an edge

Four corners describe a quadrilateral. A page with a folded corner, a spine that curves, or a
corner held down by a thumb is not one — so each edge also has a **bend point** in its middle,
drawn as a small hollow ring. Drag it and that edge, and only that edge, follows your pointer; the
outline bends with it so you can see what will be sampled.

| What | How |
| --- | --- |
| Bend one edge | drag the small ring on the middle of the edge |
| Straighten the selected edge | select the ring, press Delete |
| Straighten every edge | `M`, or **Process ▸ Put the edges back straight** |
| Undo a bend | Cmd+Z (Ctrl+Z) |
| Nudge the selected ring | arrow keys (Shift = 10 px) |

Bend points do not snap: they are for following a curve by eye, and the magnet would fight you.
They follow their edge — move a corner and the bend moves with it, at the same place along the
edge. Moving the image's corners still works exactly as before, and with every ring left alone the
result is pixel-for-pixel what it was before bend points existed, so nothing changes for a page
that really is a quadrilateral.

Because the mesh interpolates straight lines between the handles, a large pull reads as a crease
in the middle of the edge rather than a smooth bow. That is the honest shape eight points can
describe: pull a little to follow a lens curve, and it looks like the page.

## Magnifier

The box in the bottom-right of the canvas enlarges the pixels under a selected corner or under
the pointer. Grab it by its grip corner -- the three dots -- and drag it anywhere so it does not
hide the corner you are working on; double-click it to put it back. The position survives
restarts on macOS, Windows and Linux alike.

## Settings and command line

Theme, language, output ratio, saving quality, the PDF sheet, last folder and the magnifier
spot are kept in a single
`key=value` file: `~/Library/Application Support/QuadWarp/settings.conf` on macOS,
`%APPDATA%\QuadWarp\settings.conf` on Windows, `$XDG_CONFIG_HOME/quadwarp/settings.conf` on
Linux. Next to it, `progress.txt` holds the batch ledger (one `source<TAB>result` per line).
Delete either file to start from defaults; `QW_CONFIG_DIR` points the app at another folder.

`quadwarp --help`, `--version`, `--lang en|zh`, `--theme auto|light|dark`, `--detect <image>`.
