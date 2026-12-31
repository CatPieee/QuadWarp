# QuadWarp

> Click four corners on a skewed photo, get a straight rectangle back. A native desktop app for macOS, Windows and Linux, under 1 MB.

**English** | [中文](README.中文.md)

## Download

No Git, no compiler, no terminal — just pick your file:

| Platform | File | Then |
| --- | --- | --- |
| **macOS 11+** | `QuadWarp-1.5.1-macOS.dmg` | Double-click, drag **QuadWarp** into *Applications*, open it |
| Windows 10/11 | `quadwarp-windows-x64.zip` | Command line only — see [platforms](docs/platforms.md) |
| Linux x86_64 | `quadwarp-linux-x86_64.tar.gz` | Command line only — see [platforms](docs/platforms.md) |

➡️ **[All releases](../../releases/latest)**

The macOS build is signed ad-hoc (no paid Apple Developer account), so the first launch will say *"cannot be opened because the developer cannot be verified"*. Fix it once, permanently:

1. Right-click the app → **Open** → **Open** again in the dialog, **or**
2. Double-click it, then go to **System Settings → Privacy & Security** and click **Open Anyway**

After that it opens normally forever. Nothing is sent anywhere; the app has no network code.

## Demo

Left: the source photo (2600×2000). Right: what you get after clicking its four corners (1787×2527 at A4 portrait ratio, resampled from the full-resolution original).

<table>
<tr>
<td align="center"><img src="examples/before.jpg" width="420" alt="Photo shot at an angle"><br><sub>before</sub></td>
<td align="center"><img src="examples/after.jpg" width="420" alt="Rectified result"><br><sub>after</sub></td>
</tr>
</table>

The interface (English), four handles snapped to the paper corners, live preview on the right, confidence score in the status bar. The same window runs in Chinese — see [Languages](#languages).

<img src="examples/screenshot-en.png" width="760" alt="Main window, English interface">

Dark mode, same window:

<img src="examples/screenshot-dark.png" width="760" alt="Main window in dark mode">

## What it does

Load a photo of a page, a screen, a business card or a receipt that was shot at an angle, click its four corners, and the app applies a projective transform to turn that quadrilateral into a proper rectangle — at the original resolution, saved as PNG or JPEG.

- Documents, invoices, whiteboards, monitors — anything with four corners
- No moiré on printed halftones: output is 4× supersampled and then area-averaged down
- Built-in detection: on load it looks for the most paper-like quadrilateral; above 90% confidence it is usually good to go as-is
- Magnetic corners: drag or click a point and it jumps onto the nearest strong corner, so the handle lands exactly on the paper edge — toggle it in the toolbar, or with `Shift+Cmd+S` on macOS
- Never fight the magnet: hold `Cmd` (`Ctrl`) to skip it for one point, and if a dragged point keeps being pulled back the magnet gives up on its own instead of forcing you into the toolbar
- Fine tuning that actually lands on the line: draggable magnifier, arrow keys nudge a corner one pixel at a time, `Cmd/Ctrl+Z` undoes
- **Cleanup for the finished scan**: one button cycles Original → Grayscale → Black & white → Shadow off; the panel shows the cleaned page, and the file that gets written is the same page
- **One PDF, many pages**: everything a session produced, in list order, as one file with real page geometry; the page itself can be the size of the scan, A4 or Letter, at a real margin
- **One TIFF for the pages**: ⌥⌘T (Alt+T on Windows and Linux) writes the page list as a multi-page TIFF with our own encoder — uncompressed, nothing re-encoded, DPI written
- **Folders list in scan order**: `scan 2` before `scan 10`, `007` equals `7`, case does not decide — a 300-page batch arrives numbered 1 to 300
- **The job survives the app**: the page order, the pages taken out and the sheet/quality settings are written next to the ledger as `job.txt`, and opening the same folder again continues exactly where you stopped
- **A folder that remembers**: change the paper, quality or resolution in a folder and it keeps them — reopen it a month later and the toolbar is already there, with the status line saying "This folder keeps A4 · Balanced · 200 dpi"
- **Two verbs for a batch**: *skip the finished images* (⌥⌘D, `D` on Windows and Linux) jumps to the first picture still to do, and *redo every image* (⌥⌘A, `A`) clears the ticks, the page list and the resumed job so the folder starts over — saved files stay on disk to be overwritten, and a forgotten row no longer comes back ticked
- **TIFF reads back too**: on Windows and Linux a `.tif` saved here opens here again (baseline TIFF, uncompressed or PackBits), so the format is not a one-way door
- **Take a save back**: ⌥⌘R on macOS (Process ▸ Take the last save back), Alt+R on Windows and Linux — the file is moved aside, not deleted, and the page leaves the PDF list until you press it again
- **Save As**: Ctrl+Shift+S on Windows (macOS already has a save panel in the result window) writes the same pixels under any name, folder or format — `.png .jpg .tif .bmp .pdf`, the last as a one-page PDF on the current sheet size
- **The corners come back**: reopening an image it already saved puts the four corners (and edge bends) back where you left them; `I` re-detects, and a file that changed on disk is detected as usual
- **Fix the pages before the PDF**: a page list you can edit — move a page up or down, take one out, put it back (`⌥⌘↑ ↓ ⌫ Z` on macOS, `Alt+↑ ↓ Delete Z` on Windows and Linux); the files on disk are never touched, the PDF exports exactly the list you see
- **Bend an edge when the page is not a quadrilateral**: each edge has a bend point in its middle for a folded corner or a curved spine — drag it and only that edge follows; `M` straightens all four again, and with the bend points untouched the result is exactly what it was before they existed
- **Refine, on the same button**: Off → Straighten (measures the leftover tilt, up to ±6°, and turns the page level) → Straighten + trim (then cuts the desk edge off and leaves a hair of paper); a page already square is left alone
- **Saving quality in words**: High / Balanced / Small (JPEG 92 / 82 / 70) as a saved setting, `q` steps through it, and the status line names it next to the file size
- Files carry their resolution (300 dpi), so a print comes out the size of the paper you scanned
- Copy the result straight to the clipboard, or let it save next to the source
- Remembers theme, language, output ratio, last folder and the magnifier spot between launches

| | |
| --- | --- |
| App size | ~1 MB (460 KB binary, universal arm64 + x86_64) |
| Launch to window | ~0.4 s |
| Warp, 2600×2000 → 1785×2524 | ~60 ms |
| Corner detection, 2600×2000 | ~0.3 s |
| Third-party dependencies | **none** |

No Python, no Qt, no OpenCV — only the frameworks that ship with macOS: Cocoa, ImageIO, CoreGraphics. The same feature set bundled with PyQt + OpenCV weighs 144 MB.

## Languages

English and Chinese, switchable at any time without a restart — on macOS from the menu bar
(`View ▸ Language ▸ Follow system / English / 中文`), on Windows and Linux from the button at the
right end of the toolbar (`EN` / `中文`). The app follows the system language until you pick one;
`QuadWarp --lang en` or `--lang zh` forces it at launch.

The choice also changes the exported file name: English UI saves `<original-name>_rectified`, Chinese UI saves `<原图名>_校正`, and the extension is the one the source file had. The bundle, the executable and the Dock entry are all called `QuadWarp`.

## Batch: many images, one pass

Select several files at once — or a whole folder — and the app keeps them in a list down the
left side, each row a thumbnail of the page itself, ticking each one off as it is saved and
jumping straight to the next. Folders work
everywhere folders make sense: in the open dialog (macOS and Windows open panels accept
directories), in the Linux file picker (`All in folder`), and by dropping a folder on the
window on any platform.

<img src="examples/screenshot-batch-light.png" width="760" alt="Batch list on the left">

- One image stays a plain single-image window: the list only appears when there is more than one
- Saving a result ticks the row and loads the next unfinished image, so four clicks and Return
  are all one page costs
- Finishing an image shows the result with **Save & next** (Return) and **Copy & next** (`⌘C`):
  one key writes it next to its source as `<name>_rectified.<ext>` — no dialog — or drops it on
  the clipboard, and either way the list moves on. `⌘S` still opens a save dialog, `Esc` skips
- **Progress is remembered.** The app keeps a small ledger in its settings folder and, on top of
  that, counts any `<name>_rectified` / `<name>_校正` file next to a source as done. Reopen the same
  folder next week and the finished pages are still ticked, the list starts on the first one left
  to do, and deleting a result puts that page back in the queue. Folder scans skip those result
  files themselves, so a finished folder never lists its own output as new work
- `⌘]` / `⌘[` (macOS) or `Ctrl+→` / `Ctrl+←` (Windows, Linux) step through the list by hand
- Every row carries a square thumbnail, the file name, and either its place in the queue or a
  green tick; the bar at the top of the list fills up as the batch gets done. Thumbnails are
  decoded in the background, one file at a time, so a folder of a hundred photos still opens
  at once — full size only when a page is actually loaded

Dark mode, batch list:

<img src="examples/screenshot-batch-dark.png" width="760" alt="Batch list in dark mode">

## Magnifier

While a corner is selected, or the pointer rests on the photo, a magnifier in the bottom-right
of the canvas shows the pixels under it at about 8×, which is how you land a corner on the exact
line without guessing.

It is also a handle: drag it by its grip corner (the three dots) anywhere on the canvas so it
stops covering the corner you are working on, and double-click it to send it back to the
bottom-right. The position is remembered between launches, on all three platforms.

## Formats

Open anything the system can decode, save in the same format, with the same channels — no
setting for either. What goes in decides what comes out: a grayscale scan comes back
grayscale, a PNG with transparency keeps its alpha, and a `.tif` produces a `.tif`.

| | macOS | Windows / Linux |
| --- | --- | --- |
| Read | PNG, JPEG, TIFF, BMP, GIF, WebP, HEIC, PSD, TGA† | PNG, JPEG, TIFF, BMP, TGA, GIF, PSD, PNM, HDR |
| Write | PNG, JPEG, TIFF, BMP, GIF, HEIC, WebP‡, PSD† | PNG, JPEG, TIFF, BMP, TGA |

† read only. ‡ WebP writing needs macOS 14 or newer. The list is not a promise guessed from
the docs: on macOS it comes from `CGImageSourceCopyTypeIdentifiers` /
`CGImageDestinationCopyTypeIdentifiers` at run time, so it matches the machine.

Pick another format in the save dialog (the extension you type wins), or with `qwctl`:
`qwctl auto page.tif --out page.png` writes PNG from a TIFF source.

## Light and dark

The app follows the system appearance by default, and never restarts for it. The button next to the language switch cycles `Auto → Light → Dark`; the same three choices are in the View menu (`Theme: Auto / Light / Dark` on macOS, the toolbar button elsewhere). `QuadWarp --theme dark` (or `light`, `auto`) forces one at launch.

Both palettes are defined in `src/qw_theme.cpp`. macOS reports the preference through `NSApp.effectiveAppearance` and flips live; Windows reads `AppsUseLightTheme` from the registry and listens for `WM_SETTINGCHANGE`; Linux reads the `GTK_THEME` hint.

## Platforms

| | macOS | Windows | Linux |
| --- | --- | --- | --- |
| GUI app (click four corners) | ✅ AppKit | ✅ Win32 + GDI | ✅ X11 + FreeType |
| `qwctl` command line | ✅ | ✅ | ✅ |

Each platform gets its own window code, written directly against what the system already ships — no Qt, no Electron, no bundled runtime anywhere:

| | macOS | Windows | Linux |
| --- | --- | --- | --- |
| Window toolkit | AppKit | Win32 + GDI | X11 + FreeType + fontconfig |
| Extra runtime downloaded | none | none | none (`libX11`, `libfreetype`, `libfontconfig` ship with every desktop) |
| App size | ~1 MB | ~1 MB | ~0.9 MB |

The layout, hit-testing, drag behaviour, preview scheduling and export naming live in one shared, platform-free file (`src/qw_ui_model.cpp`); each front end is only ~500 lines of "draw these commands, forward these events". The shared layer has its own regression test (`qw_ui_test`) that runs on all three platforms in CI, so the three windows behave the same.

Drag and drop a file onto the window, or start the app with a path, to open an image. On Windows you can also `Ctrl+V` a screenshot straight from the clipboard; on Linux use `Ctrl+O`, which opens a built-in file browser.

`qwctl` runs the same algorithm from the terminal on all three platforms — same detection, same warp, same 4× supersampling:

```bash
qwctl auto scan.jpg --ratio a4p        # detect + rectify
qwctl warp page.png --corners 120,80,980,60,1000,720,110,700 --out page_out.png
```

Build and usage notes per platform: [`docs/platforms.md`](docs/platforms.md).

## Usage

1. Load an image: `⌘O` (`Ctrl+O`), drag a file onto the window, or `Ctrl+V` to paste from the clipboard
2. Click the four corners — order does not matter, the app figures out which one is top-left
3. Hit `Return` to warp; the result window saves it as `<original-name>_rectified.png` (in Chinese UI: `<原图名>_校正.png`)

`Ctrl+I` re-runs detection, `Ctrl+N` starts a new task, `R` clears the points, `F` fits the image to the window, `Delete` removes the selected point, arrow keys nudge the selected corner by one pixel (ten with `Shift`), right-drag pans, wheel zooms.

**Snap** (toolbar, `Shift+Cmd+S`) is on by default: every new point and every dragged point is pulled onto the nearest strong corner within 14 screen pixels. For the one point you want somewhere a corner does not exist, hold `Cmd` (`Ctrl`) instead of switching the toggle off — and if you keep dragging a point that the magnet keeps pulling back, it lets go by itself: a pointer that stays more than 4 px away from the corner and keeps moving for 0.45 s means you want to be somewhere else, so the rest of that drag ignores the magnet and a short confirmation fades in. The next drag is magnetic again.

The result window also has **Copy image** (`⌘C` on macOS, `Ctrl+C` on Windows and Linux): the
warped picture goes straight to the clipboard, ready to paste into a chat or a document. A soft
dark toast fades in across the middle of the window to confirm it.
`Esc` closes the window without saving, so you can throw a bad result away and start again.

Everything the app remembers lives in one small text file — theme, language, output ratio,
last folder and the magnifier spot:

| | |
|---|---|
| macOS | `~/Library/Application Support/QuadWarp/settings.conf` |
| Windows | `%APPDATA%\QuadWarp\settings.conf` |
| Linux | `$XDG_CONFIG_HOME/quadwarp/settings.conf` |

Command line: `quadwarp --help` lists the options (`--lang`, `--theme`, `--detect`),
`quadwarp --version` prints the version.

Full manual: [`docs/manual.md`](docs/manual.md).

## Build

**macOS** — requires macOS 11+ and the Xcode command line tools. Nothing else:

```bash
cmake -S . -B build
cmake --build build -j
open build/QuadWarp.app
```

**Windows** — requires Visual Studio 2019/2022 (Desktop C++) and CMake. Nothing else, no vcpkg:

```bat
cmake -S . -B build
cmake --build build --config Release
build\Release\QuadWarp.exe
```

**Linux** — requires a compiler, CMake, and three system libraries:

```bash
sudo apt install build-essential cmake libx11-dev libfreetype-dev libfontconfig-dev   # Debian/Ubuntu
cmake -S . -B build && cmake --build build -j
./build/QuadWarp
```

If those libraries are missing, CMake simply skips the window and still builds `qwctl`.

The product is `build/QuadWarp.app` — universal binary, ad-hoc signed, ready to double-click.
Algorithm regression test:

```bash
ctest --test-dir build --output-on-failure
```

There is also a dependency-free script that assembles the app in the repository root under its Chinese name, and one that packages it into a drag-to-Applications `.dmg` (this is what produces the release download):

```bash
bash scripts/build.sh
bash scripts/make_dmg.sh      # -> dist/QuadWarp-1.5.1-macOS.dmg
```

Publishing a download for end users needs no local machine: push a tag and CI builds the `.dmg`, the Windows `.zip` and the Linux tarball and attaches them to a GitHub Release.

```bash
git tag v1.5.1 && git push origin v1.5.1
```

## Project layout

```
CMakeLists.txt              build: macOS app bundle, portable CLI, tests, ctest
include/qw_core.h           algorithm interface
include/qw_io.h             image I/O interface
src/qw_core.cpp             core algorithm, plain C++: point ordering, homography, warp, detection
tests/qw_eval.cpp           detection benchmark on synthetic pictures with a known answer
src/qw_io.mm                image I/O for macOS: ImageIO (HEIC/TIFF/WebP, EXIF), PNG/JPEG
src/qw_io_portable.cpp      image I/O for Windows/Linux: bundled stb headers, EXIF orientation
src/qw_formats.cpp          format table: extension <-> format, save-in-the-source-format rule
src/qw_ui_model.cpp         shared UI logic: layout, hit-testing, points, preview, export naming
include/qw_ui_model.h       its interface + the draw-command list back ends execute
src/qw_ui.mm                macOS front end: AppKit
src/ui_win32.cpp            Windows front end: Win32 + GDI
src/ui_linux.cpp            Linux front end: X11 + FreeType
tools/qwctl.cpp             cross-platform command line front end
tests/qw_test.cpp           algorithm regression test (portable)
tests/qw_ui_test.cpp        shared-UI regression test: load, click four points, export
third_party/stb/            stb_image + stb_image_write, public domain
resources/AppIcon.icns      app icon
resources/Info.plist.in     Info.plist template
src/qw_i18n.cpp             English/Chinese string table and language detection
include/qw_i18n.h           its interface
src/qw_theme.cpp            light/dark palettes, mode state, system hint
include/qw_theme.h          its interface
scripts/build.sh            one-shot macOS build script (works without CMake)
scripts/make_dmg.sh         build + package dist/QuadWarp-<ver>-macOS.dmg
.github/workflows/          CI: build/test on three platforms; tag v* publishes releases
docs/manual.md              user manual
docs/internals.md           architecture, algorithm details, tests, debug switches
docs/platforms.md           Windows / Linux build notes and CLI reference
examples/                   a sample input, its output, UI screenshots (English + Chinese)
```

Architecture notes and debug switches: [`docs/internals.md`](docs/internals.md).

## How detection works

Two candidate tracks run on the downscaled copy and their best quadrilateral wins:

1. **Region track** — five edge masks (two hysteresis-threshold pairs, Gaussian-window
   adaptive threshold, Otsu and its inverse) are hole-filled per connected region; each
   hull yields two quads: one from collapsing the dullest vertex, one from the
   minimum-area rotated rectangle. This is quick and accurate whenever the sheet and the
   desk differ in brightness.
2. **Line track** — a one-pixel Canny map of the same copy feeds a RANSAC search for long
   straight edges (scored by length × coverage, near-duplicates merged), near-parallel
   lines are paired into two side pairs, and the four intersections give a quad. No
   brightness difference is needed, so white paper on a white desk, a bright slide inside
   a dark photo or a screenshot inside a frame still produce a candidate.
3. **Scoring** — gradient support + edge coverage + a *sign-consistent* brightness step
   (every side must agree which way is "inside", which is what separates a sheet from an
   arbitrary rectangle cutting through the desk) + area ratio + rectangular fit + right
   angles.
4. **Refinement** — for each side, sample gradient peaks along the normal, fit a line
   through 40 points with Huber weighting, then intersect the four lines.

Below 0.4 confidence the points are cleared instead of guessing, so you start from a clean slate.

`qw_eval` (built with the rest, no dependencies) renders synthetic photographs — plain,
rotated, strong perspective, low contrast, white on white, textured desk, page filling the
frame — with a known answer and reports the corner error:

```
./build/qw_eval 4          # reps per case; exit code 1 if more than 15% miss by over 8 px
QW_EVAL_VERBOSE=1 ./build/qw_eval 1
QW_EVAL_DUMP=/tmp/case.png ./build/qw_eval 1
```

CI runs it on every push; the current suite lands 98% of corners within 8 px, worst case
24 px at a 38% perspective squeeze.

## License

[MIT](LICENSE).
