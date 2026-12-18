// QuadWarp —— 极简多语言支持（中英对照表 + 当前语言状态）
#include "qw_i18n.h"

#include <cstdlib>
#include <cstring>

namespace {

struct Entry { const char* zh; const char* en; };

// 表里没写的中文会原样显示，不影响使用。
const Entry kTable[] = {
    // ---- 工具条 / 常用按钮 ----
    {"打开", "Open"},
    {"粘贴", "Paste"},
    {"新建", "New"},
    {"识别", "Detect"},
    {"变正", "Warp"},
    {"清空", "Clear"},
    {"适应", "Fit"},
    {"取消", "Cancel"},
    {"上一级", "Up"},
    {"打开图片", "Open image"},
    {"比例：%s", "Ratio: %s"},
    {"自动", "Auto"},
    {"A4 竖", "A4 portrait"},
    {"A4 横", "A4 landscape"},

    // ---- 状态栏 ----
    {"新任务：Ctrl+O 打开图片，Ctrl+V 粘贴剪贴板图片",
     "New task: Ctrl+O opens an image, Ctrl+V pastes from the clipboard"},
    {"新任务：⌘V 粘贴剪贴板图片 / ⌘O 打开文件 / 也可以直接把图拖进来",
     "New task: ⌘V pastes from the clipboard, ⌘O opens a file, or just drop an image in"},
    {"先弄一张图进来再识别", "Load an image first, then detect"},
    {"没找到足够可信的四边形（可能是一堆散的物体），请手动点四个角",
     "No confident quadrilateral found (the image may be a jumble of objects). Click the four corners manually."},
    {"自动识别完成（把握 %.0f%%）；不准就拖动点位微调",
     "Detected automatically (%.0f%% confidence). Drag a corner if something is off."},
    {"自动识别把握不大（%.0f%%），请核对后微调这四个点",
     "Auto-detect is unsure (%.0f%%). Please check and nudge these four points."},
    {"已载入 %d×%d，正在识别四个角…", "Loaded %d×%d, detecting the four corners…"},
    {"已点 %d/4 个角，顺序随意", "%d/4 corners set, any order"},
    {"四点已就位，输出 %d × %d，按回车或点「变正」",
     "Four corners ready, output %d × %d. Press Enter or click Warp."},
    {"四个点已就位：拖动可微调，Delete 删掉选中点，R 全部重来",
     "Four corners placed: drag to fine-tune, Delete removes the selected point, R starts over"},
    {"已保存 %s（%d × %d）", "Saved %s (%d × %d)"},
    {"缩放 %.0f%%", "Zoom %.0f%%"},
    {"已适应窗口", "Fitted to window"},
    {"这个文件已经不在了，列表已刷新", "That file is gone; the list has been refreshed"},
    {"这个目录里没有图片", "No images in this folder"},

    // ---- 画布提示 ----
    {"点左上角「打开」（Ctrl+O）选一张图片",
     "Click Open (Ctrl+O) in the top-left corner to pick an image"},
    {"也可以把图片路径作为启动参数传进来",
     "You can also pass an image path as a launch argument"},
    {"把图片拖到这里，或用 ⌘O 打开\n\n然后在需要摆正的四个角上依次点击",
     "Drop an image here, or press ⌘O\n\nThen click the four corners you want squared up"},
    {"先复制一张图片（截图、网页上的图都行），再按 ⌘V。",
     "Copy an image first (a screenshot or any picture works), then press ⌘V."},
    {"请先打开一张图片。", "Open an image first."},
    {"先打开图片", "Open an image first"},

    // ---- 预览面板 ----
    {"预览", "Preview"},
    {"实时预览", "Live preview"},
    {"已关闭实时预览", "Live preview off"},
    {"四个角点齐了就出预览", "Preview appears once four corners are set"},
    {"还没有图片", "No image yet"},
    {"输出 %d × %d", "Output %d × %d"},
    {"输出比例", "Output size"},
    {"宽", "Width"},
    {"高", "Height"},
    {"自动（按点位估算）", "Auto"},
    {"自由（自己填宽高）", "Custom"},
    {"A4 竖 210×297", "A4 portrait"},
    {"A4 横 297×210", "A4 landscape"},
    {"A3 竖 297×420", "A3 portrait"},
    {"名片 90×54", "Business card"},

    {"%d × %d 像素", "%d × %d px"},
    {"正在识别…", "Detecting…"},
    {"还差几个点", "Not enough corners"},
    {"⌘O 打开图片，然后在需要摆正的四个角上依次点击（顺序随意）",
     "⌘O to open an image, then click the four corners in any order"},
    {"⌘V：读入剪贴板里的图片（截图也行）", "⌘V: paste an image from the clipboard (screenshots work)"},
    {"⌘N：清空当前图片和四个点，开始下一张",
     "⌘N: clear the image and the four points, start the next one"},
    {"⌘I：自动找图中最像一整张纸/屏幕的四边形",
     "⌘I: find the quadrilateral that looks most like a sheet or screen"},
    {"已载入 %d×%d", "Loaded %d×%d"},
    {"剪贴板_%@", "clipboard_%@"},

    // ---- 报错 ----
    {"读不了这张图（格式不支持或文件损坏）",
     "Cannot read this image (unsupported format or damaged file)"},
    {"还没有图片", "No image yet"},
    {"先在四个角上点四下", "Click the four corners first"},
    {"变换失败", "Warp failed"},
    {"写文件失败：", "Cannot write file: "},
    {"需要四个角，现在有 %ld 个。", "Four corners needed, got %ld."},
    {"透视变换没能完成，换个图片或调整四个点再试。",
     "The perspective transform did not finish. Try another image or adjust the four points."},
    {"尺寸太小", "Size too small"},
    {"打不开", "Cannot open"},
    {"处理失败", "Processing failed"},
    {"读图失败\n", "Cannot read image\n"},
    {"输出的宽高至少要是 2 像素。", "Output width and height must be at least 2 pixels."},

    // ---- 导出与命名 ----
    {"校正结果", "Result"},
    {"_校正", "_rectified"},
    {"图片", "image"},
    {"已保存", "Saved"},
    {"保存失败", "Save failed"},
    {"已保存到：\n%@", "Saved to:\n%@"},
    {"写不进这个位置：\n%@", "Cannot write to this location:\n%@"},
    {"无法读取这个文件：\n%@", "Cannot read this file:\n%@"},
    {"保存…", "Save…"},
    {"关闭", "Close"},

    // ---- macOS 菜单 ----
    {"文件", "File"},
    {"编辑", "Edit"},
    {"视图", "View"},
    {"处理", "Process"},
    {"关于 四点校正", "About QuadWarp"},
    {"退出 四点校正", "Quit QuadWarp"},
    {"打开图片…", "Open Image…"},
    {"关闭窗口", "Close Window"},
    {"从剪贴板粘贴", "Paste from Clipboard"},
    {"新建任务", "New Task"},
    {"载入时自动识别", "Auto-detect on load"},
    {"手动点出四个角", "Click the four corners"},
    {"智能识别", "Smart detect"},
    {"清除点", "Clear points"},
    {"变正 ▶", "Warp ▶"},
    {"适应窗口", "Fit to window"},
    {"选择图片", "Choose Image"},
    {"要打开的文件", "File to open"},
    {"剪贴板", "Clipboard"},

    // ---- 各平台前端 ----
    {"四点校正", "QuadWarp"},
    {"Ctrl+O 打开图片（或把图片路径作为启动参数），然后在四个角上依次点击",
     "Ctrl+O to open an image (or pass a path on the command line), then click the four corners"},
    {"Linux 版暂不支持从剪贴板读图，请用 Ctrl+O 打开文件",
     "Clipboard paste is not available on Linux yet; please use Ctrl+O"},
    {"Ctrl+O 打开图片，也可以把图片直接拖进窗口，或 Ctrl+V 粘贴剪贴板图片",
     "Ctrl+O to open an image, drag one into the window, or Ctrl+V to paste from the clipboard"},
    {"剪贴板里没有图片（先用截图工具复制一张）",
     "No image in the clipboard (copy one with a screenshot tool first)"},
    {"剪贴板里没有图片", "No image in the clipboard"},
    {"剪贴板_%02d%02d%02d", "clipboard_%02d%02d%02d"},
    {"图片 (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.webp)",
     "Image (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.webp)"},
    {"所有文件 (*.*)", "All files (*.*)"},
    {"警告：没找到可用字体，界面文字会缺失\n",
     "Warning: no usable font found, UI text will be missing\n"},

    // ---- 自检 ----
    {"已点 %ld/4 个角，顺序随意，点多了可以右键删掉",
     "%ld/4 corners set, any order; right-click to remove a point"},
    {"回车弹出结果窗口", "Enter opens the result window"},
    {"激活窗口那一下不落点", "The click that activates the window does not place a point"},
    {"新建后图片和点都清空", "New task clears the image and all points"},
    {"自动尺寸估算有合理值", "Automatic size estimate is sane"},
    {"输出文件能读回来", "The output file can be read back"},
    {"窗口刚激活时的第一下点击被吞掉", "First click after activation is swallowed"},
    {"四个点就位后预览面板出现", "Preview panel appears once the four points are set"},
    {"模拟点击四次后正好四个点", "Four simulated clicks give exactly four points"},
    {"自检全部通过", "Self-test passed"},
    {"自检有失败", "Self-test failed"},
};

int gLang = QW_LANG_ZH;

int detect() {
    const char* v = getenv("LC_ALL");
    if (!v || !*v) v = getenv("LC_MESSAGES");
    if (!v || !*v) v = getenv("LANG");
    if (v && *v) {
        if (strstr(v, "zh") || strstr(v, "ZH")) return QW_LANG_ZH;
        if (strstr(v, "C.UTF-8") || strstr(v, "POSIX") || strstr(v, "C=")) return QW_LANG_EN;
        return QW_LANG_EN;
    }
    return QW_LANG_ZH;   // 环境里没有任何线索时保持中文
}

}  // namespace

void qwSetLanguage(int lang) {
    if (lang == QW_LANG_AUTO) lang = detect();
    gLang = (lang == QW_LANG_EN) ? QW_LANG_EN : QW_LANG_ZH;
}

int qwLanguage() { return gLang; }

int qwDetectLanguage() { return detect(); }

const char* T(const char* zh) {
    if (!zh) return "";
    if (gLang == QW_LANG_ZH) return zh;
    for (const Entry& e : kTable) {
        if (strcmp(e.zh, zh) == 0) return e.en;
    }
    return zh;
}
