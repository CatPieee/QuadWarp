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

// Drop the result mark for a source, keeping any other record (the corners) intact. Used when a
// save is taken back, so the file shows up as still to do.
void qwProgressForget(const std::string& srcPath);

// Where the record lives, for --help and troubleshooting.
std::string qwProgressFilePath();

// The corners a file was left with, so the same page does not have to be placed twice. The
// record also carries the size of the image and its modification time: when either has changed
// the corners belong to a different picture and are ignored.
struct QwCropRecord {
    int imgW = 0, imgH = 0;
    long long mtime = 0;                      // seconds since the epoch, 0 when unknown
    float pts[8] = {0, 0, 0, 0, 0, 0, 0, 0};  // four corners, image pixels, x y pairs
    float mids[8] = {0, 0, 0, 0, 0, 0, 0, 0}; // four edge bends, offsets from the midpoint
};

// Read the corners remembered for this source. False when there is no record.
bool qwProgressCrop(const std::string& srcPath, QwCropRecord* out);

// Remember (or forget, with an empty record) the corners for this source. The rest of the
// record for the file is left alone: this only rewrites the crop fields.
void qwProgressCropSave(const std::string& srcPath, const QwCropRecord& rec);

// Modification time of a file in seconds, 0 when it cannot be read. Used to tell "the same
// picture" from "a different picture with the same name".
long long qwFileStamp(const std::string& pathUtf8);
