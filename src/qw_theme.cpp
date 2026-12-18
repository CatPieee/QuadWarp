// QuadWarp -- light/dark palette and theme mode. See qw_theme.h.
#include "qw_theme.h"
#include "qw_prefs.h"

namespace {

const QwColors kLight = {
    /*appBg      */ 0xFFF2F2F4,
    /*hair       */ 0xFFD6D6DA,
    /*btnBg      */ 0xFFFFFFFF,
    /*btnHover   */ 0xFFE8E8EC,
    /*btnBorder  */ 0xFFC9C9CE,
    /*btnText    */ 0xFF1D1D1F,
    /*btnTextOff */ 0xFFB0B0B6,
    /*muted      */ 0xFF6E6E73,
    /*panelBg    */ 0xFF232326,
    /*panelEdge  */ 0xFF141416,
    /*panelText  */ 0xFFDDDDDD,
    /*panelSub   */ 0xFF8A8A8E,
    /*accent     */ 0xFFFF7A00,
    /*ring       */ 0xFFFFFFFF,
    /*loupeBg    */ 0xFF141416,
    /*crosshair  */ 0xFF00BEFF,
    /*hintText   */ 0xFF00C878,
    /*pointLabel */ 0xFFFFFFFF,
    /*chooserBg  */ 0xFFF2F2F4,
    /*chooserRow */ 0xFFDDE7F5,
    /*chooserText*/ 0xFF1D1D1F,
    /*sideRowHover*/ 0xFFE9E9EE,
    /*sideRowSel */ 0xFFDCDCE4,
    /*sideThumbBg*/ 0xFFF7F7F9,
    /*sideOk     */ 0xFF34C759,
    /*sideBg     */ 0xFFF2F2F4,
    /*sideText   */ 0xFF1D1D1F,
    /*sideSub    */ 0xFF6E6E73,
};

const QwColors kDark = {
    /*appBg      */ 0xFF1E1E20,
    /*hair       */ 0xFF3A3A3F,
    /*btnBg      */ 0xFF2C2C30,
    /*btnHover   */ 0xFF3C3C41,
    /*btnBorder  */ 0xFF4A4A50,
    /*btnText    */ 0xFFECECEE,
    /*btnTextOff */ 0xFF6C6C72,
    /*muted      */ 0xFF9A9AA0,
    /*panelBg    */ 0xFF141416,
    /*panelEdge  */ 0xFF0A0A0C,
    /*panelText  */ 0xFFDDDDDD,
    /*panelSub   */ 0xFF8A8A90,
    /*accent     */ 0xFFFF8A1F,
    /*ring       */ 0xFFFFFFFF,
    /*loupeBg    */ 0xFF0A0A0C,
    /*crosshair  */ 0xFF00BEFF,
    /*hintText   */ 0xFF32D583,
    /*pointLabel */ 0xFFFFFFFF,
    /*chooserBg  */ 0xFF1E1E20,
    /*chooserRow */ 0xFF2F4462,
    /*chooserText*/ 0xFFECECEE,
    /*sideRowHover*/ 0xFF232327,
    /*sideRowSel */ 0xFF33333B,
    /*sideThumbBg*/ 0xFF2A2A2F,
    /*sideOk     */ 0xFF30D158,
    /*sideBg     */ 0xFF232326,
    /*sideText   */ 0xFFDDDDDD,
    /*sideSub    */ 0xFF8A8A8E,
};

int gMode = QW_THEME_AUTO;
bool gSystemDark = false;

bool dark() { return gMode == QW_THEME_AUTO ? gSystemDark : gMode == QW_THEME_DARK; }

}  // namespace

void qwSetTheme(int mode) {
    gMode = (mode == QW_THEME_LIGHT || mode == QW_THEME_DARK) ? mode : QW_THEME_AUTO;
    qwPrefSet("theme", gMode == QW_THEME_DARK ? "dark" : gMode == QW_THEME_LIGHT ? "light" : "auto");
    qwPrefFlush();
}

void qwThemeLoadSaved() {
    const std::string v = qwPrefGet("theme", "auto");
    qwSetTheme(v == "dark" ? QW_THEME_DARK : v == "light" ? QW_THEME_LIGHT : QW_THEME_AUTO);
}

int qwThemeMode() { return gMode; }

int qwTheme() {
    if (gMode == QW_THEME_AUTO) return gSystemDark ? QW_THEME_DARK : QW_THEME_LIGHT;
    return gMode;
}

void qwCycleTheme() {
    const int m = gMode;
    qwSetTheme(m == QW_THEME_AUTO ? QW_THEME_LIGHT
               : m == QW_THEME_LIGHT ? QW_THEME_DARK : QW_THEME_AUTO);
}

const QwColors& qwColors() { return dark() ? kDark : kLight; }

void qwSetSystemDark(bool d) { gSystemDark = d; }

bool qwSystemIsDark() { return gSystemDark; }

const char* qwThemeModeName() {
    if (gMode == QW_THEME_AUTO) return "Auto";
    return gMode == QW_THEME_DARK ? "Dark" : "Light";
}
