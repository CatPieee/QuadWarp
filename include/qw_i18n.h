// QuadWarp -- minimal i18n.
//
// The code writes English text and passes it through T(); T() looks the string up
// in the table and returns Chinese when Chinese is active:
//
//   T("Open")            -> "Open" (English UI) / "打开" (Chinese UI)
//   snprintf(buf, n, T("Saved %s (%d x %d)"), path, w, h);
//
// One table beats three sets of string constants (macOS, Windows, Linux) because
// nothing can be forgotten per platform: a missing entry simply stays English.
//
// Language source: call qwSetLanguage(QW_LANG_AUTO) at startup to follow the system
// environment, or pass QW_LANG_ZH / QW_LANG_EN explicitly (`--lang` on the command line).
#pragma once

enum {
    QW_LANG_AUTO = -1,   // follow the system environment
    QW_LANG_ZH  = 0,
    QW_LANG_EN  = 1
};

void qwSetLanguage(int lang);    // QW_LANG_AUTO detects first
int qwLanguage();                // active language (QW_LANG_ZH / QW_LANG_EN)
bool qwLanguageIsAuto();         // true when it was set to follow the system
void qwLanguageLoadSaved();      // apply the remembered choice (call before --lang)
void qwSetDetectedLanguage(int lang);   // resolve "follow the system" without remembering it
int qwDetectLanguage();          // environment only: LANG / LC_ALL / LC_MESSAGES

// English text -> active language (returns the input unchanged when not translated).
const char* T(const char* en);

// Label for the language toggle button: the language you can switch to.
const char* qwOtherLanguageLabel();   // "EN" while Chinese is active, "中文" while English is
