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
| `include/qw_i18n.h`, `src/qw_i18n.cpp` | English/Chinese string table and language detection |
| `src/qw_ui.mm` | macOS front end: AppKit. Canvas (zoom/pan/drag/loupe/drop), toolbar, live preview panel, result window, menus and shortcuts |
| `src/ui_win32.cpp` | Windows front end: Win32 + GDI. Double buffering, system open dialog, `Ctrl+V` from CF_DIB, dropped files, DPI left to the system |
| `src/ui_linux.cpp` | Linux front end: X11 + FreeType + fontconfig. Software framebuffer flushed with one `XPutImage`, fontconfig for the font |
| `tools/qwctl.cpp` | Cross-platform CLI: detect / auto / warp, with ratio, size and JPEG options |
| `tests/qw_test.cpp` | Algorithm regression test (cross-platform, see below) |
| `tests/qw_ui_test.cpp` | UI model regression test: no window; detection on load, no point on the activating click, four clicks, Return export, naming rules, in both languages |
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

## Tests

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
placement, preview, warp, new task):

```bash
QW_SELFTEST=1 QW_SELFTEST_SHOT=/tmp/sheet.png \
  QuadWarp.app/Contents/MacOS/QuadWarp examples/before.jpg
```

## Debug switches

| Environment variable | Effect |
| --- | --- |
| `QW_DEBUG=1` | Print each mask's candidates and scores during detection |
| `QW_SHOT=<png>` | Write the window content to a PNG after launch (drawing checks without a screenshot permission); `QW_SHOT_QUIT=1` exits afterwards |
| `QW_TIMING=1` | Print the launch timing |
| `QW_SHOT=path.png` | Render the main window to a PNG, then exit |
| `QW_SHOT_RESULT=path.png` | Also render the result window |
| `QW_SELFTEST=1` | Run the UI self-test |

Detection can also be run on its own from the command line:
`QuadWarp --detect image` prints the score and the four corner coordinates.
