// QuadWarp -- minimal i18n: an English -> Chinese table plus the current language state.
//
// The code always writes the English text and passes it through T(). T() looks the
// string up in the table and returns Chinese when Chinese is active. A string that is
// missing from the table is shown as-is (English), so a forgotten entry can never
// break a window -- at worst one label stays untranslated.
#include "qw_i18n.h"
#include "qw_prefs.h"

#include <cstdlib>
#include <cstring>

namespace {

struct Entry { const char* en; const char* zh; };

const Entry kTable[] = {
    // ---- eight handles ----
    {"Edge bent a pixel at a time", "弯边按像素微调"},
    {"Nudged a pixel at a time", "微调了一像素"},
    {"Edges straight again", "四条边都恢复了直线"},
    {"Edge straight again", "这条边已经拉直"},
    {"No bent edges to straighten", "没有弯掉的边可以拉直"},
    {"Put the edges back straight", "把四条边拉直"},
    {"Bend points: drag the small ring on an edge to follow a curve instead of a straight line",
     "边中点：拖边上的小圈，让这条边跟着页面的弯曲走，而不是走直线"},

    // ---- toolbar / common buttons ----
    {"Open", "打开"},
    {"Paste", "粘贴"},
    {"New", "新建"},
    {"Detect", "识别"},
    {"Snap", "吸附"},
    {"Snap: On", "吸附：开"},
    {"Snap: Off", "吸附：关"},
    {"Magnetic corners", "智能吸附顶点"},
    {"Magnetic corners: a dragged point jumps onto the nearest strong corner (⇧⌘S), or hold ⌘ to skip the magnet for one point",
     "智能吸附顶点：拖动时自动吸到最近的强角点（⇧⌘S）；按住 ⌘ 可让这一个点不吸"},
    {"Snap on: corners grab the point (hold Cmd/Ctrl to place one freely)",
     "吸附已开：靠近角点会自动吸上去（按住 Cmd/Ctrl 可自由放置）"},
    {"Snap off: points follow the pointer (hold Cmd/Ctrl to snap one)",
     "吸附已关：点位跟随鼠标（按住 Cmd/Ctrl 可吸附一次）"},
    {"Magnet let go: this point follows the pointer", "磁铁已松开：这个点跟随鼠标"},
    {"Warp", "变正"},
    // ---- document cleanup and export ----
    {"PDF", "PDF"},
    {"Cleanup: %s", "清理：%s"},
    {"Cleanup: ", "清理："},
    {"Original", "原样"},
    {"Grayscale", "灰度"},
    {"Black & white", "黑白"},
    {"Shadow off", "去阴影"},
    {"Cleanup off: the scan is left as it comes out of the warp",
     "清理已关：扫描件保持变正后的原样"},
    {"Nothing to put in a PDF yet", "还没有可放进 PDF 的页面"},
    {"PDF export failed", "PDF 导出失败"},
    {"Saved %s (%d pages, %d dpi)", "已保存 %s（%d 页，%d dpi）"},
    {"Scan resolution: 300 dpi", "扫描分辨率：300 dpi"},
    {"Scan resolution changed", "扫描分辨率已修改"},
    {"_scanned", "_扫描件"},
    // ---- refine (straighten and trim) ----
    {"Refine: %s", "精修：%s"},
    {"Refine: ", "精修："},
    {"Refine: Off", "精修：关"},
    {"Off", "关"},
    {"Straighten", "校直"},
    {"Straighten + trim", "校直+裁边"},
    {"Refine off: the page is left exactly where the four corners put it",
     "精修已关：页面保持四点变正后的位置"},
    {"trimmed", "已裁边"},
    {"Saved %s (%d × %d%s)", "已保存 %s（%d × %d%s）"},
    {", straightened %.1f°, %s", "，校直 %.1f°，%s"},
    {", straightened %.1f°", "，校直 %.1f°"},
    {", %s", "，%s"},
    // ---- PDF sheet ----
    {"Fit the scan", "贴合扫描件"},
    {"PDF page: the size of the scan", "PDF 页面：与扫描件同尺寸"},
    {"PDF page: ", "PDF 页面："},
    {"Saved %s (%d pages, %d dpi, %s)", "已保存 %s（%d 页，%d dpi，%s）"},
    {"Saved %@ (%d pages, %d dpi, %@)", "已保存 %@（%d 页，%d dpi，%@）"},
    // ---- saving preset ----
    {"Quality", "质量"},
    {"Quality: %s", "质量：%s"},
    {"Quality: ", "质量："},
    // ---- pages before the PDF ----
    {"Removed from the PDF (%d pages left)", "已从 PDF 移除（剩 %d 页）"},
    {"Moved to page %d of %d", "已移到第 %d 页（共 %d 页）"},
    {"All %d pages are back", "已恢复 %d 页"},
    {"That row is not in this PDF", "这一行不在本次 PDF 里"},
    {"done · p.%d", "已完成 · 第 %d 页"},
    {"Corners from last time (I detects again)", "沿用上次的四角（按 I 重新识别）"},
    {"Give the file a name", "给文件起个名字"},
    {"That extension is not one I can write (.png .jpg .tif .bmp .pdf)",
     "这个扩展名我写不了（.png .jpg .tif .bmp .pdf）"},
    {"Save As…", "另存为…"},
    {"That page is already first", "这一页已经在最前面"},
    {"That page is already last", "这一页已经在最后面"},
    {"No pages to bring back", "没有可恢复的页"},
    {"Page keys: Alt+↑ / Alt+↓ move the page this row made, Alt+Delete takes it out of the PDF, Alt+Z brings the pages back",
     "页操作键：Alt+↑ / Alt+↓ 移动这一行生成的页，Alt+Delete 把它移出 PDF，Alt+Z 把移出的页放回来"},
    {"Pages", "页"},
    {"Move page up", "这一页上移"},
    {"Move page down", "这一页下移"},
    {"Remove page from the PDF", "从 PDF 移除这一页"},
    {"Put removed pages back", "恢复被移除的页"},
    {"High", "高"},
    {"Balanced", "均衡"},
    {"Small", "小"},
    {"Clear", "清空"},
    {"Fit", "适应"},
    {"Cancel", "取消"},
    {"Up", "上一级"},
    {"Open image", "打开图片"},
    {"Ratio: %s", "比例：%s"},
    {"Auto", "自动"},
    {"A4 portrait", "A4 竖"},
    {"A4 landscape", "A4 横"},

    // ---- menus ----
    {"Language", "语言"},
    {"Magnifier moved; it stays there", "放大镜已移动，位置会记住"},
    {"%lu of %lu done", "%lu / %lu 已完成"},
    {"Copy image", "复制图片"},
    {"Copy & next", "复制并继续"},
    {"Save & next", "保存并继续"},
    {"Save as…", "另存为…"},
    {"Save as", "另存为"},
    {"Took the last save back (same key puts it back)", "已把上一次保存收回（再按一次放回去）"},
    {"Continued the job you left (%d pages)", "接着上次的活儿（%d 页）"},
    {"Continued the job you left (%d pages, %d gone)", "接着上次的活儿（%d 页，%d 页已不在）"},
    {"Nothing is left of the job you started", "上次那批活儿的结果都已经不在了"},
    {"The job belongs to another folder", "上次那批活儿不是这个文件夹的"},
    // "This folder keeps A4 · Balanced · 300 dpi" -- the folder's own habit, said once when it
    // differs from what the app had
    {"This folder keeps %s · %s · %d dpi", "这个文件夹用 %s · %s · %d dpi"},
    {"There is no job to continue", "没有可以接着做的活儿"},
    {"Nothing to put in a TIFF yet", "还没有可以放进 TIFF 的页"},
    {"Saved %s (%d pages, %d dpi, TIFF)", "已保存 %s（%d 页，%d dpi，TIFF）"},
    {"Save the pages as TIFF…", "把这些页存成一个 TIFF…"},
    {"TIFF export failed", "TIFF 导出失败"},
    {"Took the last save back", "已收回上一次保存"},
    {"The last save is back", "上一次保存已放回"},
    {"There is no save to take back", "没有可以收回的保存"},
    {"PNG (*.png)", "PNG（*.png）"},
    {"JPEG (*.jpg)", "JPEG（*.jpg）"},
    {"TIFF (*.tif)", "TIFF（*.tif）"},
    {"BMP (*.bmp)", "BMP（*.bmp）"},
    {"PDF (*.pdf)", "PDF（*.pdf）"},
    {"Skip", "跳过"},
    {"Leave this image for later", "这张先不做，留到以后"},
    {"Undo", "撤销"},
    {"Undone", "已撤销"},
    {"Nothing to undo", "没有可撤销的操作"},
    {"Copied to the clipboard", "已复制到剪贴板"},
    {"Copied the result to the clipboard", "结果已复制到剪贴板"},
    {"Nothing to copy yet: hit Warp first", "还没有可复制的结果，请先点「变正」"},
    {"Could not copy the image", "复制图片失败"},
    {"Could not take the clipboard", "无法获取剪贴板"},
    {"Loupe moved; double-click it to put it back", "放大镜已移动，双击可复位"},
    {"Loupe back in the corner", "放大镜已回到右下角"},
    {"Theme", "主题"},

    // ---- batch list ----
    {"All in folder", "整夹导入"},
    {"No images in that selection", "选中的内容里没有图片"},
    {"That selection has no images", "选中的内容里没有图片"},
    {"That folder has no images", "这个文件夹里没有图片"},
    {"No such image in the list", "清单里没有这一张"},
    {"No images loaded", "还没载入图片"},
    // the two deliberate batch moves, and what they say
    {"Batch", "批处理"},
    {"Skip the finished images", "跳过已经做完的"},
    {"Redo every image…", "全部重做…"},
    {"Redo every image?", "全部重做？"},
    {"The ticks and the page list go away. The saved files stay on disk and are overwritten when you save again.", "勾和页清单会清空；已经保存的文件还在磁盘上，下次保存时覆盖。"},
    {"Cancel", "取消"},
    {"Left alone", "保持原样"},
    {"Skipped %d finished ones", "跳过了 %d 张已经做完的"},
    {"Nothing to skip", "没有需要跳过的"},
    {"No finished rows left below this one", "下面没有已经做完的了"},
    {"Every image is to do again (%d)", "全部 %d 张都要重做"},
    {"This is the first image", "已经是第一张了"},
    {"This is the last image", "已经是最后一张了"},
    {"Image %d of %d: %s", "第 %d/%d 张：%s"},
    {"Done with the last image (%d of %d)", "最后一张处理完了（%d/%d）"},
    {"%d of %d done", "已完成 %d/%d"},
    {"Open folder…", "打开文件夹…"},
    {"Next image", "下一张"},
    {"Previous image", "上一张"},

    // ---- status bar ----
    {"New task: Ctrl+O opens an image, Ctrl+V pastes from the clipboard",
     "新任务：Ctrl+O 打开图片，Ctrl+V 粘贴剪贴板图片"},
    {"New task: Cmd+V pastes from the clipboard, Cmd+O opens a file, or just drop an image in",
     "新任务：⌘V 粘贴剪贴板图片 / ⌘O 打开文件 / 也可以直接把图拖进来"},
    {"Load an image first, then detect", "先弄一张图进来再识别"},
    {"No confident quadrilateral found (the image may be a jumble of objects). Click the four corners manually.",
     "没找到足够可信的四边形（可能是一堆散的物体），请手动点四个角"},
    {"Detected automatically (%.0f%% confidence). Drag a corner if something is off.",
     "自动识别完成（把握 %.0f%%）；不准就拖动点位微调"},
    {"Auto-detect is unsure (%.0f%%). Please check and nudge these four points.",
     "自动识别把握不大（%.0f%%），请核对后微调这四个点"},
    {"Loaded %d×%d, detecting the four corners…", "已载入 %d×%d，正在识别四个角…"},
    {"%d/4 corners set, any order", "已点 %d/4 个角，顺序随意"},
    {"Four corners ready, output %d × %d. Press Enter or click Warp.",
     "四点已就位，输出 %d × %d，按回车或点「变正」"},
    {"Four corners placed: drag to fine-tune, Delete removes the selected point, R starts over",
     "四个点已就位：拖动可微调，Delete 删掉选中点，R 全部重来"},
    {"Saved %s (%d × %d)", "已保存 %s（%d × %d）"},
    {"Zoom %.0f%%", "缩放 %.0f%%"},
    {"Fitted to window", "已适应窗口"},
    {"That file is gone; the list has been refreshed", "这个文件已经不在了，列表已刷新"},
    {"No images in this folder", "这个目录里没有图片"},

    // ---- canvas hints ----
    {"Click Open (Ctrl+O) in the top-left corner to pick an image",
     "点左上角「打开」（Ctrl+O）选一张图片"},
    {"You can also pass an image path as a launch argument", "也可以把图片路径作为启动参数传进来"},
    {"Drop an image here, or press Cmd+O\n\nThen click the four corners you want squared up",
     "把图片拖到这里，或用 ⌘O 打开\n\n然后在需要摆正的四个角上依次点击"},
    {"Copy an image first (a screenshot or any picture works), then press Cmd+V.",
     "先复制一张图片（截图、网页上的图都行），再按 ⌘V。"},
    {"Open an image first.", "请先打开一张图片。"},
    {"Open an image first", "先打开图片"},

    // ---- preview panel ----
    {"Preview", "预览"},
    {"Live preview", "实时预览"},
    {"Live preview off", "已关闭实时预览"},
    {"Preview appears once four corners are set", "四个角点齐了就出预览"},
    {"No image yet", "还没有图片"},
    {"Output %d × %d", "输出 %d × %d"},
    {"Output size", "输出比例"},
    {"Width", "宽"},
    {"Height", "高"},
    {"Custom", "自由（自己填宽高）"},
    {"A3 portrait", "A3 竖 297×420"},
    {"Business card", "名片 90×54"},
    {"%d × %d px", "%d × %d 像素"},
    {"Detecting…", "正在识别…"},
    {"Not enough corners", "还差几个点"},
    {"Cmd+O to open an image, then click the four corners in any order",
     "⌘O 打开图片，然后在需要摆正的四个角上依次点击（顺序随意）"},
    {"Cmd+V: paste an image from the clipboard (screenshots work)",
     "⌘V：读入剪贴板里的图片（截图也行）"},
    {"Cmd+N: clear the image and the four points, start the next one",
     "⌘N：清空当前图片和四个点，开始下一张"},
    {"Cmd+I: find the quadrilateral that looks most like a sheet or screen",
     "⌘I：自动找图中最像一整张纸/屏幕的四边形"},
    {"Loaded %d×%d", "已载入 %d×%d"},
    {"clipboard_%@", "剪贴板_%@"},

    // ---- errors ----
    {"Cannot read this image (unsupported format or damaged file)", "读不了这张图（格式不支持或文件损坏）"},
    {"Click the four corners first", "先在四个角上点四下"},
    {"Warp failed", "变换失败"},
    {"Cannot write file: ", "写文件失败："},
    {"Four corners needed, got %ld.", "需要四个角，现在有 %ld 个。"},
    {"The perspective transform did not finish. Try another image or adjust the four points.",
     "透视变换没能完成，换个图片或调整四个点再试。"},
    {"Size too small", "尺寸太小"},
    {"Cannot open", "打不开"},
    {"Processing failed", "处理失败"},
    {"Cannot read image\n", "读图失败\n"},
    {"Output width and height must be at least 2 pixels.", "输出的宽高至少要是 2 像素。"},

    // ---- export & naming ----
    {"Result", "校正结果"},
    {"_rectified", "_校正"},
    {"image", "图片"},
    {"Saved", "已保存"},
    {"Save failed", "保存失败"},
    {"Saved to:\n%@", "已保存到：\n%@"},
    {"Cannot write to this location:\n%@", "写不进这个位置：\n%@"},
    {"Cannot read this file:\n%@", "无法读取这个文件：\n%@"},
    {"Save…", "保存…"},
    {"Close", "关闭"},

    // ---- macOS menu ----
    {"File", "文件"},
    {"Edit", "编辑"},
    {"View", "视图"},
    {"Process", "处理"},
    {"About QuadWarp", "关于 四点校正"},
    {"Quit QuadWarp", "退出 四点校正"},
    {"Open Image…", "打开图片…"},
    {"Close Window", "关闭窗口"},
    {"Paste from Clipboard", "从剪贴板粘贴"},
    {"New Task", "新建任务"},
    {"Auto-detect on load", "载入时自动识别"},
    {"Click the four corners", "手动点出四个角"},
    {"Smart detect", "智能识别"},
    {"Clear points", "清除点"},
    {"Warp ▶", "变正 ▶"},
    {"Fit to window", "适应窗口"},
    {"Choose Image", "选择图片"},
    {"File to open", "要打开的文件"},
    {"Clipboard", "剪贴板"},

    // ---- platform front ends ----
    {"QuadWarp", "四点校正"},
    {"Ctrl+O to open an image (or pass a path on the command line), then click the four corners",
     "Ctrl+O 打开图片（或把图片路径作为启动参数），然后在四个角上依次点击"},
    {"Clipboard paste is not available on Linux yet; please use Ctrl+O",
     "Linux 版暂不支持从剪贴板读图，请用 Ctrl+O 打开文件"},
    {"Ctrl+O to open an image, drag one into the window, or Ctrl+V to paste from the clipboard",
     "Ctrl+O 打开图片，也可以把图片直接拖进窗口，或 Ctrl+V 粘贴剪贴板图片"},
    {"No image in the clipboard (copy one with a screenshot tool first)",
     "剪贴板里没有图片（先用截图工具复制一张）"},
    {"No image in the clipboard", "剪贴板里没有图片"},
    {"clipboard_%02d%02d%02d", "剪贴板_%02d%02d%02d"},
    {"Image (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.webp)",
     "图片 (*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.webp)"},
    {"All files (*.*)", "所有文件 (*.*)"},
    {"Warning: no usable font found, UI text will be missing\n", "警告：没找到可用字体，界面文字会缺失\n"},

    // ---- language and theme toggles ----
    {"Interface language: English", "界面语言：英文"},
    {"Interface language: Chinese", "界面语言：中文"},
    {"Light", "浅色"},
    {"Dark", "深色"},
    {"Light theme", "浅色主题"},
    {"Dark theme", "深色主题"},
    {"Theme follows the system", "主题跟随系统"},
    {"Theme", "主题"},
    {"Theme: Auto", "主题：跟随系统"},
    {"Theme: Light", "主题：浅色"},
    {"Theme: Dark", "主题：深色"},

    // ---- self-test ----
    {"%ld/4 corners set, any order; right-click to remove a point",
     "已点 %ld/4 个角，顺序随意，点多了可以右键删掉"},
    {"Enter opens the result window", "回车弹出结果窗口"},
    {"The click that activates the window does not place a point", "激活窗口那一下不落点"},
    {"New task clears the image and all points", "新建后图片和点都清空"},
    {"Automatic size estimate is sane", "自动尺寸估算有合理值"},
    {"The output file can be read back", "输出文件能读回来"},
    {"First click after activation is swallowed", "窗口刚激活时的第一下点击被吞掉"},
    {"Preview panel appears once the four points are set", "四个点就位后预览面板出现"},
    {"Four simulated clicks give exactly four points", "模拟点击四次后正好四个点"},
    {"Self-test passed", "自检全部通过"},
    {"Self-test failed", "自检有失败"},
};

int gLang = QW_LANG_ZH;
bool gAuto = false;

int detect() {
    const char* v = getenv("LC_ALL");
    if (!v || !*v) v = getenv("LC_MESSAGES");
    if (!v || !*v) v = getenv("LANG");
    if (v && *v) {
        if (strstr(v, "zh") || strstr(v, "ZH")) return QW_LANG_ZH;
        return QW_LANG_EN;   // C / POSIX / any other locale
    }
    return QW_LANG_ZH;       // no hint at all in the environment
}

}  // namespace

void qwSetLanguage(int lang) {
    gAuto = (lang == QW_LANG_AUTO);
    qwPrefSet("language", gAuto ? "auto" : lang == QW_LANG_EN ? "en" : "zh");
    qwPrefFlush();
    if (lang == QW_LANG_AUTO) lang = detect();
    gLang = (lang == QW_LANG_EN) ? QW_LANG_EN : QW_LANG_ZH;
}

int qwLanguage() { return gLang; }

bool qwLanguageIsAuto() { return gAuto; }

void qwSetDetectedLanguage(int lang) {
    gLang = (lang == QW_LANG_EN) ? QW_LANG_EN : QW_LANG_ZH;
}

void qwLanguageLoadSaved() {
    const std::string v = qwPrefGet("language", "auto");
    if (v == "en") gLang = QW_LANG_EN, gAuto = false;
    else if (v == "zh") gLang = QW_LANG_ZH, gAuto = false;
    else { gAuto = true; gLang = detect(); }
}

int qwDetectLanguage() { return detect(); }

const char* T(const char* en) {
    if (!en) return "";
    if (gLang == QW_LANG_EN) return en;
    for (const Entry& e : kTable) {
        if (strcmp(e.en, en) == 0) return e.zh;
    }
    return en;               // not translated: show the English text
}

const char* qwOtherLanguageLabel() { return gLang == QW_LANG_EN ? "中文" : "EN"; }
