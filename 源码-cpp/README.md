# 四点校正 · 原生版源码（C++ / Objective-C++）

Python 版的 C++ 重写。不依赖 Qt、不依赖 OpenCV、不打包 Python 运行时，
只用 macOS 自带框架（Cocoa / ImageIO / CoreGraphics）。

- 整个 App：约 1 MB（Python 版是 144 MB）
- 可执行文件：460 KB，arm64 + x86_64 通用二进制
- 从进程启动到窗口出现：约 0.4 秒
- 把 2600×2000 的斜拍图变换成 1785×2524：约 60 ms

## 编译

需要 macOS 11+ 与 Xcode 命令行工具（`clang++`），不需要任何第三方库。

用 CMake：

```bash
cmake -S . -B build
cmake --build build -j
open build/QuadWarp.app          # 产物（通用二进制，已 ad-hoc 签名）
ctest --test-dir build           # 算法回归测试
```

或者用一键脚本（产物是上层目录的 `四点校正-原生版.app`）：

```bash
bash build.sh
```

## 文件结构

| 文件 | 作用 |
| --- | --- |
| `qw_core.h / qw_core.cpp` | 算法核心，纯 C++，无任何系统依赖：四点排序、单应矩阵求解、透视变换（超采样抗锯齿）、面积降采样、灰度化、智能识别（滞后阈值边缘 + 连通域 + 凸包 + 最小外接矩形 + 边线 Huber 拟合精修） |
| `qw_io.h / qw_io.mm` | 图像读写：ImageIO 解码（支持 HEIC/TIFF/WebP，自动按 EXIF 转正）、PNG/JPEG 编码 |
| `qw_ui.mm` | AppKit 界面：画布（缩放/平移/拖点/放大镜/拖入文件）、工具条、实时预览面板、结果窗口、菜单与快捷键 |
| `qw_test.mm` | 算法回归测试（见下） |
| `CMakeLists.txt` | CMake 构建：通用二进制、图标、Info.plist、ad-hoc 签名、ctest |
| `Info.plist.in` | App 的 Info.plist 模板 |
| `build.sh` | 一键编译打包脚本（不装 CMake 也能用） |

## 和 Python 版的对应关系

算法源自早期那份 Python + PyQt6 + OpenCV 实现的逐段移植，行为保持一致（那份实现已不再维护）：

- `orderPoints` / `autoSize` / `warpByQuad`（含 4× 超采样 + 面积降采样，避免缩小时出摩尔纹）
- `detectQuad`：先用两组滞后阈值边缘、自适应阈值、Otsu 及其反相共 5 组掩膜找候选区域，
  再用「边缘支持度 0.45 + 面积 0.25 + 矩形贴合度 0.17 + 直角程度 0.13」打分，
  最后沿四边找梯度峰值、拟合直线、两两求交得到精确角点
- 界面：同样的工具条布局、同样的快捷键、同样的导出命名 `原名_校正.png`

## 快捷键

| 操作 | 快捷键 |
| --- | --- |
| 打开图片 | ⌘O |
| 粘贴剪贴板图片 | ⌘V |
| 新建任务 | ⌘N |
| 智能识别 | ⌘I |
| 变正 | 回车 |
| 适应窗口 | ⌘F |
| 删点 | Delete / 右键单击该点 |
| 全部重来 | R |
| 微调选中点 | 方向键（Shift 加速 10 像素） |
| 缩放 | 滚轮 / 触控板 |
| 平移 | 右键拖动 或 Option + 左键拖动 |

## 测试

算法回归测试（含排序、变换颜色、点顺序无关、抗锯齿、真实样本识别）：

```bash
clang++ -std=c++17 -O2 -fobjc-arc -I. -o /tmp/qwtest \
    qw_core.cpp qw_io.mm qw_test.mm \
    -framework Foundation -framework ImageIO -framework CoreGraphics
/tmp/qwtest ../示例/原图-斜拍.jpg
```

界面自检（用合成的鼠标/键盘事件驱动真实界面，验证落点、预览、变正、新建）：

```bash
QW_SELFTEST=1 QW_SELFTEST_SHOT=/tmp/sheet.png \
  "../四点校正-原生版.app/Contents/MacOS/四点校正" ../示例/原图-斜拍.jpg
```

## 调试开关

| 环境变量 | 作用 |
| --- | --- |
| `QW_DEBUG=1` | 智能识别过程打印每个掩膜的候选与打分 |
| `QW_TIMING=1` | 打印启动耗时 |
| `QW_SHOT=path.png` | 把主窗口渲染成图片后退出 |
| `QW_SHOT_RESULT=path.png` | 顺便把结果窗口也渲染出来 |
| `QW_SELFTEST=1` | 跑界面自检 |

命令行也可以单独跑识别：`四点校正 --detect 图片`，输出分数与四个角坐标。
