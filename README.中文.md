# 四点校正 QuadWarp · macOS

> 拍歪的照片，在四个角上点四下，直接拉成正的矩形。原生 macOS 小工具，整个 App 不到 1 MB。

[English](README.md) | **中文**

## 效果

左：斜拍的原图（2600×2000）。右：点四个角之后的结果（1787×2527，A4 竖版比例，原分辨率重采样）。

<table>
<tr>
<td align="center"><img src="examples/before.jpg" width="420" alt="斜拍原图"><br><sub>原图</sub></td>
<td align="center"><img src="examples/after.jpg" width="420" alt="校正结果"><br><sub>校正后</sub></td>
</tr>
</table>

界面长这样：四个点落在纸的四角，右侧是实时预览，状态栏报识别把握。

<img src="examples/screenshot.png" width="760" alt="主界面">

## 这是什么

把一张斜着拍的白纸、屏幕、名片、书页，用鼠标在四个角上点四下，程序做透视变换（不是仿射）把它拉成正矩形，原分辨率输出 PNG / JPG。

- 拍文档、拍发票、拍白板、拍屏幕都能用
- 印刷品网点也不会出摩尔纹（缩小输出时 4× 超采样再面积降采样）
- 带智能识别：载入时自动找最像"一整张纸"的四边形，把握 90% 以上基本可以直接用

| | |
| --- | --- |
| App 体积 | 约 1 MB（可执行文件 460 KB，arm64 + x86_64 通用） |
| 启动到窗口出现 | 约 0.4 秒 |
| 一次变换（2600×2000 → 1785×2524） | 约 60 ms |
| 智能识别（2600×2000） | 约 0.3 秒 |
| 第三方依赖 | **无** |

不打包 Python、不用 Qt、不用 OpenCV，只调 macOS 自带的 Cocoa / ImageIO / CoreGraphics。同一套功能如果走 PyQt + OpenCV 打包，体积是 144 MB。

## 用法

1. 打开图片：`⌘O`、把文件拖进窗口，或 `⌘V` 粘贴剪贴板里的图
2. 在四个角上点四下，顺序随便（程序自己判断谁在左上）
3. `回车` 变正，弹出结果窗口，保存为 `原图名_校正.png`

`⌘I` 重新智能识别，`⌘N` 新建清空，`R` 全部重来，方向键微调点位，右键删点。

详细说明见 [`docs/使用说明.md`](docs/使用说明.md)。

## 编译

需要 macOS 11+ 与 Xcode 命令行工具（`clang++`），不需要安装任何第三方库。

用 CMake（推荐）：

```bash
cmake -S . -B build
cmake --build build -j
open build/QuadWarp.app
```

产物是 `build/QuadWarp.app`（通用二进制 arm64 + x86_64，自动 ad-hoc 签名，双击即用）。
算法回归测试：

```bash
ctest --test-dir build --output-on-failure
```

或者用仓库里的一键脚本（产物是中文名的 `四点校正-原生版.app`，放在项目根目录）：

```bash
bash scripts/build.sh
```

## 目录结构

```
CMakeLists.txt           构建脚本：通用二进制、图标、Info.plist、ad-hoc 签名、ctest
include/qw_core.h        算法接口
include/qw_io.h          图像读写接口
src/qw_core.cpp          算法核心，纯 C++：四点排序、单应矩阵、透视变换、智能识别
src/qw_io.mm             图像读写：ImageIO 解码（HEIC/TIFF/WebP，按 EXIF 转正）、PNG/JPEG 编码
src/qw_ui.mm             AppKit 界面：画布、工具条、实时预览、结果窗口、快捷键
tests/qw_test.mm         算法回归测试
resources/AppIcon.icns   图标
resources/Info.plist.in  App 的 Info.plist 模板
scripts/build.sh         一键编译打包脚本（不装 CMake 也能用）
docs/使用说明.md          给用户看的用法说明
docs/实现说明.md          架构、算法细节、测试与调试开关
examples/                一张输入样张、它的校正结果、一张界面截图
```

算法说明、实现细节、调试开关见 [`docs/实现说明.md`](docs/实现说明.md)。

## 智能识别怎么做的

1. **找候选**：5 组掩膜（两组滞后阈值边缘、高斯窗口自适应阈值、Otsu 及反相），连通域填充取闭合区域，凸包后给两种四边形候选（逐次删最钝顶点、最小面积外接矩形）
2. **打分**：边缘梯度支持度 0.45 + 面积 0.25 + 矩形贴合度 0.17 + 直角程度 0.13
3. **精修**：四条边沿法线找梯度峰值，每条边 40 个点做 Huber 加权拟合，四线求交得到角点

把握低于 0.4 时直接清空点位让人手点，不硬给一个错的框。

## 许可证

[MIT](LICENSE)。
