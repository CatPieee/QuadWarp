# QuadWarp · macOS

> Click four corners on a skewed photo, get a straight rectangle back. A native macOS app under 1 MB.

**English** | [中文](README.中文.md)

## Demo

Left: the source photo (2600×2000). Right: what you get after clicking its four corners (1787×2527 at A4 portrait ratio, resampled from the full-resolution original).

<table>
<tr>
<td align="center"><img src="examples/before.jpg" width="420" alt="Photo shot at an angle"><br><sub>before</sub></td>
<td align="center"><img src="examples/after.jpg" width="420" alt="Rectified result"><br><sub>after</sub></td>
</tr>
</table>

The interface: four handles snapped to the paper corners, live preview on the right, confidence score in the status bar.

<img src="examples/screenshot.png" width="760" alt="Main window">

## What it does

Load a photo of a page, a screen, a business card or a receipt that was shot at an angle, click its four corners, and the app applies a projective transform to turn that quadrilateral into a proper rectangle — at the original resolution, saved as PNG or JPEG.

- Documents, invoices, whiteboards, monitors — anything with four corners
- No moiré on printed halftones: output is 4× supersampled and then area-averaged down
- Built-in detection: on load it looks for the most paper-like quadrilateral; above 90% confidence it is usually good to go as-is

| | |
| --- | --- |
| App size | ~1 MB (460 KB binary, universal arm64 + x86_64) |
| Launch to window | ~0.4 s |
| Warp, 2600×2000 → 1785×2524 | ~60 ms |
| Corner detection, 2600×2000 | ~0.3 s |
| Third-party dependencies | **none** |

No Python, no Qt, no OpenCV — only the frameworks that ship with macOS: Cocoa, ImageIO, CoreGraphics. The same feature set bundled with PyQt + OpenCV weighs 144 MB.

The UI and in-code comments are in Chinese; the app is called 四点校正 ("four-point correction") in the Dock.

## Platforms

| | macOS | Windows | Linux |
| --- | --- | --- | --- |
| GUI app (click four corners) | ✅ | — | — |
| `qwctl` command line | ✅ | ✅ | ✅ |

The window is written straight against AppKit, so it is macOS-only. The algorithm is plain C++17 with no system dependencies, and `qwctl` runs it from the terminal on all three platforms — same detection, same warp, same 4× supersampling:

```bash
qwctl auto scan.jpg --ratio a4p        # detect + rectify
qwctl warp page.png --corners 120,80,980,60,1000,720,110,700 --out page_out.png
```

Build and usage notes per platform: [`docs/platforms.md`](docs/platforms.md).

## Usage

1. Load an image: `⌘O`, drag a file onto the window, or `⌘V` to paste from the clipboard
2. Click the four corners — order does not matter, the app figures out which one is top-left
3. Hit `Return` to warp; the result window saves it as `<original-name>_校正.png`

`⌘I` re-runs detection, `⌘N` starts a new task, `R` clears the points, arrow keys nudge the selected point, right-click deletes one.

Full manual (Chinese): [`docs/使用说明.md`](docs/使用说明.md).

## Build

Requires macOS 11+ and the Xcode command line tools (`clang++`). Nothing else to install.

```bash
cmake -S . -B build
cmake --build build -j
open build/QuadWarp.app
```

The product is `build/QuadWarp.app` — universal binary, ad-hoc signed, ready to double-click.
Algorithm regression test:

```bash
ctest --test-dir build --output-on-failure
```

There is also a dependency-free script that assembles the app in the repository root under its Chinese name:

```bash
bash scripts/build.sh
```

## Project layout

```
CMakeLists.txt              build: macOS app bundle, portable CLI, tests, ctest
include/qw_core.h           algorithm interface
include/qw_io.h             image I/O interface
src/qw_core.cpp             core algorithm, plain C++: point ordering, homography, warp, detection
src/qw_io.mm                image I/O for macOS: ImageIO (HEIC/TIFF/WebP, EXIF), PNG/JPEG
src/qw_io_portable.cpp      image I/O for Windows/Linux: bundled stb headers, EXIF orientation
src/qw_ui.mm                AppKit UI: canvas, toolbar, live preview, result window, shortcuts
tools/qwctl.cpp             cross-platform command line front end
tests/qw_test.cpp           algorithm regression test (portable)
third_party/stb/            stb_image + stb_image_write, public domain
resources/AppIcon.icns      app icon
resources/Info.plist.in     Info.plist template
scripts/build.sh            one-shot macOS build script (works without CMake)
docs/使用说明.md             user manual (Chinese)
docs/实现说明.md             architecture, algorithm details, tests, debug switches (Chinese)
docs/platforms.md           Windows / Linux build notes and CLI reference
examples/                   a sample input, its output, a UI screenshot
```

Architecture notes and debug switches: [`docs/实现说明.md`](docs/实现说明.md).

## How detection works

1. **Candidates** — five edge masks (two hysteresis-threshold pairs, Gaussian-window adaptive threshold, Otsu and its inverse) are hole-filled per connected region; each hull yields two quads: one from collapsing the dullest vertex, one from the minimum-area rotated rectangle
2. **Scoring** — edge-gradient support 0.45 + area ratio 0.25 + rectangular fit 0.17 + right-angle score 0.13
3. **Refinement** — for each side, sample gradient peaks along the normal, fit a line through 40 points with Huber weighting, then intersect the four lines

Below 0.4 confidence the points are cleared instead of guessing, so you start from a clean slate.

## License

[MIT](LICENSE).
