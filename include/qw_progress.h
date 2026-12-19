// QuadWarp -- batch progress: which source images are already done.
//
// Working through a folder of pages means leaving and coming back: close the app, open the
// same folder tomorrow, and the ticks have to still be there. This keeps one small text
// file next to the settings, "<source>\t<result>", and treats an image as done when its
// result file is still on disk. If no record exists but a file that looks like the
// exporter's output sits next to the source ("page_rectified.png", "page_校正.png"), that
// counts too -- which is what someone who ran the previous version expects to see.
#pragma once
#include <string>

// Is this source image already rectified? When it is, `outPath` (optional) receives the
// path of the result file, or an empty string if that image was only copied.
bool qwProgressDone(const std::string& srcPath, std::string* outPath = nullptr);

// Remember that `srcPath` produced `outPath` (pass "" when the result was only copied).
void qwProgressMark(const std::string& srcPath, const std::string& outPath);

// Where the record lives, for --help and troubleshooting.
std::string qwProgressFilePath();
