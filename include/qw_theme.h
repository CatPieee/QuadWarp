// QuadWarp -- light/dark palette and theme mode.
//
// The window is drawn by the app itself, so it carries its own colours instead of
// asking the system. Two palettes are enough; the mode decides which one is active:
//
//   QW_THEME_AUTO   follow the system (default)
//   QW_THEME_LIGHT  always light
//   QW_THEME_DARK   always dark
//
// Each front end tells the module whether the system prefers dark (macOS KVO on the
// window appearance, Windows registry + WM_SETTINGCHANGE, Linux the GTK_THEME hint).
#pragma once
#include <cstdint>

enum {
    QW_THEME_AUTO  = -1,   // follow the system
    QW_THEME_LIGHT = 0,
    QW_THEME_DARK  = 1
};

// One palette. Colours are 0xAARRGGBB, same as the draw commands.
struct QwColors {
    uint32_t appBg;        // window, toolbar and status bar background
    uint32_t hair;         // separator lines
    uint32_t btnBg;        // toolbar button fill
    uint32_t btnHover;     // toolbar button fill under the cursor
    uint32_t btnBorder;    // toolbar button border
    uint32_t btnText;      // toolbar button label
    uint32_t btnTextOff;   // toolbar button label while disabled
    uint32_t muted;        // status bar text
    uint32_t panelBg;      // canvas and preview panel background
    uint32_t panelEdge;    // 1 px edge between canvas and panel
    uint32_t panelText;    // preview caption
    uint32_t panelSub;     // preview sub text
    uint32_t accent;       // quad outline and handles
    uint32_t ring;         // handle ring, read against the photo
    uint32_t loupeBg;      // loupe background
    uint32_t crosshair;    // loupe crosshair
    uint32_t hintText;     // output size hint over the photo
    uint32_t pointLabel;   // small point number
    uint32_t chooserBg;    // built-in file picker background
    uint32_t chooserRow;   // built-in file picker selected row
    uint32_t chooserText;  // built-in file picker text
    uint32_t sideRowHover; // batch list row under the cursor
    uint32_t sideRowSel;   // batch list row being edited
    uint32_t sideThumbBg;  // placeholder behind a thumbnail that is still loading
    uint32_t sideOk;       // "done" tick in the batch list
    uint32_t sideBg;       // batch list background; follows the app, not the canvas
    uint32_t sideText;     // batch list file name
    uint32_t sideSub;      // batch list sub line
};

// Mode setters/getters. QW_THEME_AUTO resolves through the system hint below.
void qwSetTheme(int mode);         // also remembers the choice
void qwThemeLoadSaved();           // apply what was remembered (call before parsing --theme)
int  qwThemeMode();          // mode as chosen (QW_THEME_AUTO / LIGHT / DARK)
int  qwTheme();              // palette in effect (QW_THEME_LIGHT / QW_THEME_DARK)
void qwCycleTheme();         // Auto -> Light -> Dark -> Auto
const QwColors& qwColors();  // palette for the active mode

// Called by the front end when the system preference is known or changes.
void qwSetSystemDark(bool dark);
bool qwSystemIsDark();

// Label for the theme button: "Auto" / "Light" / "Dark" (the mode, not the palette).
const char* qwThemeModeName();
