// QuadWarp -- a tiny settings file shared by all three front ends.
//
// One flat "key=value" text file per user, in the place each systems expects:
//
//   macOS    ~/Library/Application Support/QuadWarp/settings.conf
//   Windows  %APPDATA%\QuadWarp\settings.conf
//   Linux    $XDG_CONFIG_HOME/quadwarp/settings.conf  (or ~/.config/quadwarp)
//
// It exists so that the things a user changes once -- theme, language, output ratio,
// last folder, where the magnifier sits -- survive a restart. Nothing else is stored,
// and a missing or unreadable file simply means "first run, use the defaults".
#pragma once
#include <string>

// Reads the file once, on first use.
std::string qwPrefGet(const char* key, const char* fallback = "");
int qwPrefGetInt(const char* key, int fallback);
void qwPrefSet(const char* key, const std::string& value);
void qwPrefSetInt(const char* key, int value);
void qwPrefRemove(const char* key);
void qwPrefFlush();                    // writes back only when something changed
std::string qwPrefFilePath();          // for --help and troubleshooting
std::string qwConfigDir();             // the folder both settings and batch progress live in
