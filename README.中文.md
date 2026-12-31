# QuadWarp · 中文说明

> 拍歪的照片，在四个角上点四下，直接拉成正的矩形。原生 macOS 小工具，整个 App 不到 1 MB。

[English](README.md) | **中文**

## 直接下载

不用装 Git、不用编译、不用碰命令行，选一个文件下就行：

| 平台 | 文件 | 拿到之后 |
| --- | --- | --- |
| **macOS 11+** | `QuadWarp-1.5.1-macOS.dmg` | 双击挂载 → 把 **QuadWarp** 拖进「应用程序」→ 打开 |
| Windows 10/11 | `quadwarp-windows-x64.zip` | 解压双击 `QuadWarp.exe`，用法见[平台说明](docs/platforms.md) |
| Linux x86_64 | `quadwarp-linux-x86_64.tar.gz` | 解压后 `./QuadWarp`，用法见[平台说明](docs/platforms.md) |

➡️ **[全部版本下载](../../releases/latest)**

macOS 版是 ad-hoc 签名（没有付费的苹果开发者账号），所以第一次打开会提示「无法验证开发者」。一次性解决，以后不再提示：

1. 在访达里**右键点 App → 打开 → 对话框里再点「打开」**，或者
2. 双击打开，然后去**系统设置 → 隐私与安全性**，点「仍要打开」

之后就能正常双击启动了。程序不联网，没有任何数据外发。

## 效果

左：斜拍的原图（2600×2000）。右：点四个角之后的结果（1787×2527，A4 竖版比例，原分辨率重采样）。

<table>
<tr>
<td align="center"><img src="examples/before.jpg" width="420" alt="斜拍原图"><br><sub>原图</sub></td>
<td align="center"><img src="examples/after.jpg" width="420" alt="校正结果"><br><sub>校正后</sub></td>
</tr>
</table>

界面长这样：四个点落在纸的四角，右侧是实时预览，状态栏报识别把握。

<img src="examples/screenshot.png" width="760" alt="主界面（中文）">

## 这是什么

把一张斜着拍的白纸、屏幕、名片、书页，用鼠标在四个角上点四下，程序做透视变换（不是仿射）把它拉成正矩形，原分辨率输出 PNG / JPG。

- 拍文档、拍发票、拍白板、拍屏幕都能用
- 印刷品网点也不会出摩尔纹（缩小输出时 4× 超采样再面积降采样）
- 带智能识别：载入时自动找最像"一整张纸"的四边形，把握 90% 以上基本可以直接用
- 智能吸附顶点：拖点、点新点时自动吸到最近的强角点，点位正好落在纸边上；工具栏「吸附：开 / 吸附：关」按钮切换（macOS 另有 `⇧⌘S`）
- 不想吸的时候不用去关开关：**按住 `⌘`（Windows/Linux `Ctrl`）**这一次就不吸，松开鼠标就恢复；反过来说开关关着时，按住它可以把这一次吸上去
- 一直在被磁铁拽着走？**它会自己松手**：指针停在离角点 4 像素以外、却一直来回移动超过 0.45 秒，程序就判定你要放的不是那个角点，这一拖剩下的时间里不再吸附，并弹一条提示

| | |
| --- | --- |
| App 体积 | 约 1 MB（可执行文件 460 KB，arm64 + x86_64 通用） |
| 启动到窗口出现 | 约 0.4 秒 |
| 一次变换（2600×2000 → 1785×2524） | 约 60 ms |
| 智能识别（2600×2000） | 约 0.3 秒 |
| 第三方依赖 | **无** |

识别是两条线索并行：一条按亮度把画面切成连通区域（纸和桌面亮度差得开时又准又快）；
另一条在细化到单像素的边缘图上用 RANSAC 找长直线，把近似平行的两两配成上下、左右两对，
四条线求交得到四边形——所以白纸放白桌、深色照片里一张亮幻灯片这种"亮度没差"的情况也能认出
候选。候选按梯度支撑、边缘覆盖率、"四条边亮度跳变方向一致"、面积、矩形度和直角来打分，最后
把四条边用 Huber 加权拟合、求交做亚像素微调。`qw_eval` 用已知答案的合成照片跑回归，CI 每次
推送都会验证。

不打包 Python、不用 Qt、不用 OpenCV。macOS 调 Cocoa / ImageIO / CoreGraphics，Windows 调 Win32 + GDI，Linux 调 X11 + FreeType。同一套功能如果走 PyQt + OpenCV 打包，体积是 144 MB。

## 语言

中英双语，随时切换，不用重启：macOS 走菜单栏（`显示 ▸ 语言 ▸ 跟随系统 / English / 中文`），
Windows 和 Linux 用工具栏最右边的按钮（`EN` / `中文`）。默认跟随系统语言，也可以用
`QuadWarp --lang zh` / `--lang en` 强制指定。

语言同时决定导出的文件名：中文界面是 `原图名_校正.png`，英文界面是 `原图名_rectified.png`。App、可执行文件和程序坞里的名字都叫 `QuadWarp`。

英文界面长这样：

<img src="examples/screenshot-en.png" width="760" alt="主界面（英文）">

## 批量：一次处理一叠图

一次选中多张图片，或者直接选中一整个文件夹，左边就会出现待处理清单：每一行都是那张图的
缩略图，存好一张自动打勾，接着跳到下一张。

- **扫描件成品能收拾干净**：工具栏一个按钮循环「原样 → 灰度 → 黑白 → 去阴影」，预览看到的就是写进文件的那一页
- **一次导出一份多页 PDF**：这个会话做出的每一页按清单顺序合成一个文件，页面尺寸按真实分辨率算，也可以直接套 A4 / Letter 并按真实留白摆放
- **导出前改页序**：PDF 按一份可以编辑的页清单生成——上移、下移、把某一页从这次 PDF 里拿掉、再放回来（macOS：`⌥⌘↑ ↓ ⌫ Z`；Windows / Linux：`Alt+↑ ↓ Delete Z`）；磁盘上的文件一个都不动，导出的就是眼前这份清单
- **整批存成一个 TIFF**：macOS `⌥⌘T`、Windows / Linux `Alt+T`，用自研编码器写多页 TIFF——不压缩、不二次编码、带 DPI
- **文件夹按扫描的顺序排**：`scan 2` 排在 `scan 10` 前面，`007` 与 `7` 是同一个号，大小写不参与比较——300 页的批次直接就是 1 到 300 的顺序
- **关掉软件也能接着排**：页顺序、被拿掉的页及其原位置、纸张与质量档都会写进台账目录的 `job.txt`，下次打开同一个文件夹，清单原样回来
- **文件夹会记住**：在某个文件夹里改过纸张、质量或分辨率，它就记住了——一个月后再打开，工具栏已经是那三样，状态栏写着「这个文件夹用 A4 · 均衡 · 200 dpi」
- **批处理的两个动作**：*跳过已经做完的*（macOS `⌥⌘D`，Windows / Linux `D`）直接跳到第一张还没做的；*全部重做*（`⌥⌘A` / `A`）清掉勾、页清单和续排的作业，让这个文件夹从头再来——已经保存的文件留在原地、下次保存时覆盖，被"忘掉"的一行不会又自己变回已完成
- **TIFF 也能读回来**：Windows / Linux 上这里存的 `.tif`，这里还能再打开（baseline TIFF，不压缩或 PackBits），格式不再是单向门
- **收回上一次保存**：macOS 按 `⌥⌘R`（Process ▸ 收回上一次保存），Windows / Linux 按 `Alt+R`——结果文件只是改名挪开、不删，这一页也从 PDF 清单里退出，再按一次原样放回
- **另存为**：Windows 上按 `Ctrl+Shift+S`（macOS 的结果窗口本来就是保存面板），同样的像素换个名字、换个文件夹、换个格式存——`.png .jpg .tif .bmp .pdf`，`.pdf` 按当前的纸张尺寸出一张单页 PDF
- **四角会记住**：已经存过的图再打开，四角（连同弯过的边）回到上次的位置，状态栏写着「沿用上次的四角（按 I 重新识别）」；按 `I` 重新识别，文件在磁盘上改过就当没存过、照常识别
- **页面不是四边形时，可以把边掰弯**：每条边的中间有一个弯边点，用来救折角、救书脊的弧线——拖它只有那一条边跟着走；按 `M`（或菜单「把四条边拉直」）一次收回，弯边点没动过的话，结果和没有这个功能时一模一样
- **精修也在同一个按钮上循环**：关 → 校直（量出残余倾斜，上限 ±6°，把页面转平）→ 校直+裁边（再把桌沿裁掉一点，留一条细白边）；本来就正的页面不会白转一次
- **保存质量用词说**：高 / 均衡 / 小（JPEG 92 / 82 / 70），是记住的设置，按 `q` 循环切换，状态栏在文件大小旁边写出档位
- 文件里写着分辨率（300 dpi），打印出来就是原纸大小
- 只有一张时还是普通单图窗口，清单只在两张以上出现
- 保存后自动打勾并载入下一张没处理的图：一页只要点四个角 + 回车
- 做完一张会弹出结果，**保存并继续**（回车）直接把图写在源文件旁边，**复制并继续**（`⌘C`）直接放进剪贴板，两种都是一个键完成、自动跳到下一张；`⌘S` 仍然可以另选位置保存，`Esc` 表示这张先跳过
- **进度会记住**：设置目录里有一份小台账，另外只要源文件旁边已经有 `<原名>_rectified` / `<原名>_校正` 的结果，也算做完。下周再打开同一个文件夹，做完的还是带绿勾，列表自动停在第一张没做的上面；把结果文件删掉，那张就重新回到队列里。扫描文件夹时会跳过这些结果文件，做过的文件夹不会把自己的产物当成新任务
- `⌘]` / `⌘[`（macOS）或 `Ctrl+→` / `Ctrl+←`（Windows、Linux）手动前后翻
- 每一行是缩略图 + 文件名 + 进度（还没处理显示"第几张 / 共几张"，处理完变绿色 done 并出现对勾），
  顶部还有一条绿色进度条；缩略图在后台一张一张解码，所以拖进一百张文件夹也是瞬间打开，
  只有真正载入的那张才读全尺寸

<img src="examples/screenshot-batch-light.png" width="760" alt="左侧批量清单">

## 放大镜

选中一个角点，或者鼠标停在图上时，画布右下角会出现放大镜，把鼠标下的像素放大约 8 倍——
这样点角点可以压在真正的那条线上，不用猜。

它同时是个把手：抓住角上的三个点拖到画布任意位置，就不会挡住正在对的那个角；双击回到右下角。
拖动后的位置会记住，下次打开还在那儿。三个平台都一样。

命令行：`quadwarp --help` 列出参数（`--lang`、`--theme`、`--detect`），`quadwarp --version` 打印版本号。

## 支持格式

存进来什么格式，就存出去什么格式，通道数也不变——这两件事都不用设置。灰度扫描件出来还是灰度，带透明的 PNG 保住 alpha，`.tif` 出来还是 `.tif`。

| | macOS | Windows / Linux |
| --- | --- | --- |
| 导入 | PNG、JPEG、TIFF、BMP、GIF、WebP、HEIC、PSD、TGA† | PNG、JPEG、TIFF、BMP、TGA、GIF、PSD、PNM、HDR |
| 导出 | PNG、JPEG、TIFF、BMP、GIF、HEIC、WebP‡、PSD† | PNG、JPEG、TIFF、BMP、TGA |

† 只能读。‡ WebP 写入要 macOS 14 及以上。macOS 的能力表不是照文档猜的，运行时直接问 `CGImageSourceCopyTypeIdentifiers` / `CGImageDestinationCopyTypeIdentifiers`，所以跟这台机器实际能做什么一致。

想换格式就在保存对话框里改扩展名（以你输入的为准），或者用 `qwctl`：`qwctl auto page.tif --out page.png` 会把 TIFF 存成 PNG。

## 深色 / 浅色

默认跟随系统外观，系统切换时窗口当场换色，不用重启。语言按钮左边的主题按钮按 `自动 → 浅色 → 深色` 循环；macOS 的视图菜单里也有同样的三项。启动时可以用 `QuadWarp --theme dark`（或 `light`、`auto`）固定一种。

两套颜色都写在 `src/qw_theme.cpp`。macOS 通过 `NSApp.effectiveAppearance` 实时感知，Windows 读注册表 `AppsUseLightTheme` 并监听 `WM_SETTINGCHANGE`，Linux 读 `GTK_THEME`。

## 平台支持

| | macOS | Windows | Linux |
| --- | --- | --- | --- |
| 图形界面（点四个角） | ✅ AppKit | ✅ Win32 + GDI | ✅ X11 + FreeType |
| 命令行 `qwctl` | ✅ | ✅ | ✅ |

三个平台各自用系统本来就有的界面 API，**没有一个打包第三方的 UI 框架**：

| | macOS | Windows | Linux |
| --- | --- | --- | --- |
| 界面库 | AppKit | Win32 + GDI | X11 + FreeType + fontconfig |
| 需要额外下载的运行时 | 无 | 无 | 无（桌面系统自带那三个库） |
| 体积 | 约 1 MB | 约 1 MB | 约 0.9 MB |

布局、命中判定、拖点、预览防抖、导出命名这些逻辑只有一份，在 `src/qw_ui_model.cpp` 里，与平台无关；每个前端只有约 500 行，活是「把这些绘制指令画出来、把这些事件转发进去」。这层共享逻辑有自己的回归测试 `qw_ui_test`，CI 三平台都跑，所以三个窗口的行为是一致的。

打开图片：把文件拖进窗口，或者启动时把路径作为参数；Windows 上还能 `Ctrl+V` 直接粘截图，Linux 上按 `Ctrl+O` 走内置文件浏览器。

命令行 `qwctl` 用的是同一套算法，三个平台识别和变换结果一致：

```bash
qwctl auto scan.jpg --ratio a4p        # 自动识别后校正
qwctl warp page.png --corners 120,80,980,60,1000,720,110,700 --out page_out.png
```

各平台的编译与用法见 [`docs/platforms.md`](docs/platforms.md)。

## 用法

1. 打开图片：`⌘O`（Windows/Linux 是 `Ctrl+O`）、把文件拖进窗口，或 `Ctrl+V` 粘贴剪贴板里的图
2. 在四个角上点四下，顺序随便（程序自己判断谁在左上）
3. `回车` 变正，弹出结果窗口，保存为 `原图名_校正.png`（英文界面下是 `_rectified.png`）

`⌘I` 重新智能识别，`⌘N` 新建清空，`R` 全部重来，方向键微调点位，右键删点。

**吸附**默认就是开的：新建的点和拖动的点，只要离强角点在 14 屏幕像素以内，就会被拉过去。要往没有角点的地方放点时，按住 `⌘`（Windows/Linux `Ctrl`）放这一个点就行，不必去关开关；
如果一直放着不放、点却总被拽回角点，程序会判断你是在跟它较劲——指针停在离角点 4 像素以外、又一直在动超过 0.45 秒，它就会自己松开，这一拖剩下的时间里点跟着鼠标走，并淡出一条提示。松手后下一次拖点又恢复吸附。

结果窗口里：`回车` 保存，`⌘C`（Windows/Linux 是 `Ctrl+C`）直接把结果图片复制走，复制成功时窗口正中会淡出一个半透明的提示条，`Esc` 不保存直接关掉。

详细说明见 [`docs/manual.md`](docs/manual.md)。

## 编译

**macOS**：需要 macOS 11+ 与 Xcode 命令行工具，不需要任何第三方库。

```bash
cmake -S . -B build
cmake --build build -j
open build/QuadWarp.app
```

**Windows**：需要 Visual Studio 2019/2022（勾选「使用 C++ 的桌面开发」）与 CMake，不需要 vcpkg。

```bat
cmake -S . -B build
cmake --build build --config Release
build\Release\QuadWarp.exe
```

**Linux**：需要编译器、CMake 和三个系统库。

```bash
sudo apt install build-essential cmake libx11-dev libfreetype-dev libfontconfig-dev   # Debian/Ubuntu
cmake -S . -B build && cmake --build build -j
./build/QuadWarp
```

缺那几个库时 CMake 会跳过图形界面，仍然照常构建 `qwctl`。

产物是 `build/QuadWarp.app`（通用二进制 arm64 + x86_64，自动 ad-hoc 签名，双击即用）。
算法回归测试：

```bash
ctest --test-dir build --output-on-failure
```

或者用仓库里的一键脚本（产物是项目根目录的 `QuadWarp.app`）：

```bash
bash scripts/build.sh
```

## 目录结构

```
CMakeLists.txt             构建脚本：三个平台的界面、命令行、测试
include/qw_core.h          算法接口
include/qw_io.h            图像读写接口
src/qw_core.cpp            算法核心，纯 C++：四点排序、单应矩阵、透视变换、智能识别
src/qw_io.mm               macOS 图像读写：ImageIO（HEIC/TIFF/WebP，EXIF 转正）、PNG/JPEG
src/qw_io_portable.cpp     Windows/Linux 图像读写：自带 stb 头文件，处理 JPEG 的 EXIF 方向
src/qw_ui_model.cpp        与平台无关的界面逻辑：布局、命中、拖点、预览、导出命名
include/qw_ui_model.h      它的接口 + 后端要执行的绘制指令
src/qw_ui.mm               macOS 前端：AppKit
src/ui_win32.cpp           Windows 前端：Win32 + GDI
src/ui_linux.cpp           Linux 前端：X11 + FreeType
tools/qwctl.cpp            跨平台命令行入口
tests/qw_test.cpp          算法回归测试（跨平台）
tests/qw_ui_test.cpp       共享界面逻辑回归测试：载入、点四下、导出
third_party/stb/           stb_image + stb_image_write，公有领域
resources/AppIcon.icns     图标
resources/Info.plist.in    App 的 Info.plist 模板
scripts/build.sh           macOS 一键编译打包（不装 CMake 也能用）
docs/manual.md              给用户看的用法说明
docs/internals.md           架构、算法细节、测试与调试开关
docs/platforms.md           Windows / Linux 编译与命令行用法
examples/                  一张输入样张、它的校正结果、中英文界面截图
```

算法说明、实现细节、调试开关见 [`docs/internals.md`](docs/internals.md)。

## 智能识别怎么做的

1. **找候选**：5 组掩膜（两组滞后阈值边缘、高斯窗口自适应阈值、Otsu 及反相），连通域填充取闭合区域，凸包后给两种四边形候选（逐次删最钝顶点、最小面积外接矩形）
2. **打分**：边缘梯度支持度 0.45 + 面积 0.25 + 矩形贴合度 0.17 + 直角程度 0.13
3. **精修**：四条边沿法线找梯度峰值，每条边 40 个点做 Huber 加权拟合，四线求交得到角点

把握低于 0.4 时直接清空点位让人手点，不硬给一个错的框。

## 许可证

[MIT](LICENSE)。
