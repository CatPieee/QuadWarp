# Platforms & CLI

QuadWarp ships in two shapes:

| | macOS | Windows | Linux |
| --- | --- | --- | --- |
| GUI app (click four corners) | ✅ AppKit | ❌ | ❌ |
| `qwctl` command line | ✅ | ✅ | ✅ |
| Algorithm regression test | ✅ | ✅ | ✅ |

The GUI is written directly against AppKit (`NSView`/`NSBezierPath`/`NSEvent`), so it only exists on macOS. The algorithm (`src/qw_core.cpp`) is plain C++17 with no system dependencies, and `qwctl` drives it from the terminal on all three platforms — same detection, same warp, same supersampling.

On macOS the CLI and the app share the same image backend (ImageIO). On Windows and Linux the CLI uses the bundled [stb](https://github.com/nothings/stb) headers (`third_party/stb`), so there is still nothing to install.

## Build

### Linux (Ubuntu / Debian)

```bash
sudo apt install build-essential cmake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Fedora / Arch equivalent: `gcc-c++ cmake` / `base-devel cmake`.

### Windows

With Visual Studio 2022 (Desktop C++ workload):

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

With MSYS2 / MinGW-w64:

```bash
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The binary lands in `build\Release\qwctl.exe` (Visual Studio) or `build\qwctl.exe` (MinGW).

### macOS

```bash
cmake -S . -B build
cmake --build build -j
open build/QuadWarp.app        # GUI
./build/qwctl --help           # CLI
```

## Using `qwctl`

```
qwctl detect <image>                      # report the four corners and the confidence
qwctl auto   <image> [options]            # detect, then rectify
qwctl warp   <image> --corners x1,y1,x2,y2,x3,y3,x4,y4 [options]
```

Options:

| Option | Meaning |
| --- | --- |
| `--out <file>` | output path; default `<name>_校正.png` next to the input |
| `--suffix <s>` | default `_校正` |
| `--ratio a4p\|a4l\|a5p\|1:1\|16:9\|4:3\|3:2\|card` | lock the output aspect ratio |
| `--width N`, `--height N` | explicit output size |
| `--jpeg`, `--quality N` | write JPEG instead of PNG |
| `--min-score F` | reject detection below F (default 0.4) |

Examples:

```bash
# one photo
qwctl auto scan.jpg --ratio a4p

# a whole folder, 1200 px wide JPEGs
for f in scans/*.jpg; do qwctl auto "$f" --width 1200 --jpeg --quality 92; done

# manual corners when detection is not confident
qwctl warp page.png --corners 120,80,980,60,1000,720,110,700 --out page_out.png
```

Exit codes: `0` success, `1` bad arguments / unreadable image / write error, `2` detection below `--min-score` (nothing written).

Output order is always top-left, top-right, bottom-right, bottom-left, regardless of the order you typed the corners in.

## Differences from the macOS build

- Readable formats: JPEG, PNG, BMP, TGA, PNM (macOS also reads HEIC, TIFF, WebP through ImageIO)
- EXIF orientation is applied for JPEG; other formats are assumed upright
- On Windows all paths are handled as UTF-8 (files are opened through the wide-char API), so Chinese folder and file names work
- No live preview, no magnifier, no clipboard paste — the CLI is for batch work

A Qt (or wxWidgets) GUI port would bring the windowed experience to Windows and Linux; the algorithm layer is already platform-neutral, so that port is a UI-only job.

## Continuous integration

`.github/workflows/build.yml` builds and tests on `ubuntu-latest`, `macos-latest` and `windows-latest` for every push, and smoke-tests `qwctl detect examples/before.jpg` on each.
