// QuadWarp —— 平台无关的界面模型
//
// 目标：把「窗口里有什么、点了以后干什么」这些逻辑从系统 API 里抽出来，
// 让每个平台的前端只做两件事：把事件喂进来、把绘制指令画出来。
//
//   macOS  -> src/qw_ui.mm          （AppKit，原生）
//   Windows-> src/ui_win32.cpp      （Win32 + GDI，零依赖）
//   Linux  -> src/ui_linux.cpp      （X11 + FreeType，零依赖）
//
// 坐标系：窗口客户区，左上角原点，y 向下。所有尺寸单位为像素。
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "qw_core.h"

// ---- 绘制指令 ----
enum QwDrawKind {
    QW_RECT = 0,    // 填充矩形
    QW_FRAME,       // 描边矩形（不带填充）
    QW_LINE,        // 线段 (x,y)->(x2,y2)，r 为线宽
    QW_DISC,        // 实心圆
    QW_RING,        // 圆环，r 为半径，x2 为线宽
    QW_IMAGE,       // 位图缩放到 (x,y,w,h)
    QW_TEXT         // 文本，align: 0 左 1 中 2 右
};

struct QwCmd {
    int kind = QW_RECT;
    float x = 0, y = 0, w = 0, h = 0;
    float x2 = 0, y2 = 0;
    float r = 1;
    uint32_t color = 0xFF000000;   // 0xAARRGGBB
    const Img* img = nullptr;
    int align = 0;
    float size = 12;
    std::string text;
};

// ---- 与平台无关的按键 ----
enum QwKey {
    QW_KEY_NONE = 0,
    QW_KEY_ENTER, QW_KEY_ESC, QW_KEY_BACKSPACE, QW_KEY_DELETE,
    QW_KEY_R, QW_KEY_F, QW_KEY_N, QW_KEY_O, QW_KEY_V, QW_KEY_I
};

// ---- 需要后端代劳的请求 ----
enum QwRequest {
    QW_REQ_NONE = 0,
    QW_REQ_OPEN = 1,    // 弹打开文件对话框
    QW_REQ_PASTE = 2    // 从剪贴板取图
};

struct QwPt { float x = 0, y = 0; };
struct QwRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool has(float px, float py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

class QwUi {
public:
    // 后端提供的文字宽度测量（UTF-8 文本，字号 size）
    typedef float (*MeasureFn)(void* ctx, const char* utf8, float size);
    void setMeasure(MeasureFn fn, void* ctx) { _measure = fn; _mctx = ctx; }

    void resize(int w, int h);
    void tick();                              // 定时器里调用，跑延迟的预览计算
    void build(std::vector<QwCmd>& out);      // 产出本帧的绘制指令
    bool redrawPending() { bool r = _dirty; _dirty = false; return r; }

    // -- 数据
    bool loadFile(const char* pathUtf8, std::string& err);
    void setImage(Img&& img, const std::string& outBase, const std::string& fromPath);
    void newTask();
    bool hasImage() const { return _src.ok(); }
    int pointCount() const { return (int)_pts.size(); }

    // -- 事件
    void mouseMove(float x, float y);
    void mouseDown(float x, float y, bool right, bool alt);
    void mouseDrag(float x, float y);
    void mouseUp(float x, float y);
    void wheel(float dy, float x, float y);
    void key(int code, bool ctrl);
    void suppressNextClick() { _suppressClick = true; }

    void note(const std::string& s) { setStatus(s); }
    // 内置文件选择器（Linux 没有系统对话框时用；Windows 走原生对话框不用它）
    void chooserOpen();
    void chooserClose();
    void chooserRefresh();
    void chooserAccept();
    void chooserDraw(std::vector<QwCmd>& out);
    bool chooserActive() const { return _chOpen; }

    int takeRequest();
    bool applyWarp(std::string& savedPath, std::string& err);
    const char* status() const { return _status.c_str(); }
    int windowW() const { return _w; }
    int windowH() const { return _h; }

private:
    void layout();
    void fitParams(float& scale, float& ox, float& oy) const;
    void imgToScreen(float ix, float iy, float& sx, float& sy) const;
    void screenToImg(float sx, float sy, float& ix, float& iy) const;
    int hitPoint(float sx, float sy) const;
    void addPoint(float sx, float sy);
    void clampPoint(QwPt& p) const;
    void detect();
    void outSize(int& ow, int& oh) const;
    void pointsChanged();
    void schedulePreview();
    void refreshPreview();
    float textW(const char* utf8, float size) const;


    void setStatus(std::string s);
    bool quad(float q[8]) const;

    Img _src;              // 原图
    Img _prevSrc;          // 预览用的缩略图
    Img _prev;             // 预览结果
    std::string _path;     // 原图路径（可为空：剪贴板来的）
    std::string _outBase;  // 导出基名，不带后缀
    std::string _status;

    std::vector<QwPt> _pts;
    int _sel = -1, _drag = -1;      // -1 无，-2 平移画面
    float _dragX = 0, _dragY = 0;

    float _zoom = 1.0f, _panX = 0, _panY = 0;

    QwRect _rOpen, _rPaste, _rNew, _rDetect, _rWarp, _rClear, _rFit, _rRatio, _rLang, _rCanvas, _rPanel;
    int _hoverBtn = -1, _pressBtn = -1;

    int _w = 1240, _h = 840;
    int _ratioIdx = 0;
    bool _hasPrev = false;
    bool _dirty = true;
    bool _suppressClick = false;
    bool _previewDirty = false;
    bool _previewOn = true;
    double _previewAt = 0;
    int _req = QW_REQ_NONE;

    bool _chOpen = false;
    std::string _chDir;
    std::vector<std::string> _chName;
    std::vector<bool> _chDirFlag;
    int _chSel = -1;
    float _chScroll = 0;
    QwRect _chPanel, _chList, _chUp, _chOpenBtn, _chCancel;

    MeasureFn _measure = nullptr;
    void* _mctx = nullptr;
};
