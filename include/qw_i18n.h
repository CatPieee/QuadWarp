// QuadWarp —— 极简多语言支持
//
// 做法：代码里照旧写中文原文，显示时过一遍 T()，T 去查表换成当前语言的文案。
// 好处是不用在三个前端里维护三套字符串常量，也不会漏掉某一句——
// 漏了最多是这一句仍显示中文，不会崩。
//
//   T("打开")            -> "Open"（英文界面时）
//   snprintf(buf, n, T("已保存 %s（%d × %d）"), path, w, h);
//
// 语言来源：启动时调 qwSetLanguage(QW_LANG_AUTO) 让程序按系统环境猜，
// 也可以显式传 QW_LANG_ZH / QW_LANG_EN（命令行 --lang 用得上）。
#pragma once

enum {
    QW_LANG_AUTO = -1,   // 按系统环境自动判断
    QW_LANG_ZH  = 0,
    QW_LANG_EN  = 1
};

void qwSetLanguage(int lang);    // 传 QW_LANG_AUTO 时内部先猜一次
int qwLanguage();                // 当前生效的语言（QW_LANG_ZH / QW_LANG_EN）
int qwDetectLanguage();          // 只看环境变量：LANG / LC_ALL / LC_MESSAGES

const char* T(const char* zh);   // 中文原文 -> 当前语言文案（查不到就原样返回）
