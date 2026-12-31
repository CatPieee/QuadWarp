// QuadWarp -- the scan job: which results are in this PDF, in which order, and what is not.
//
// The page list lives in memory for a session, so closing the window threw away an order that
// took an hour to arrange. This writes it next to the ledger (a few hundred bytes) and reads it
// back when the same folder is opened again.
#ifndef QW_JOB_H
#define QW_JOB_H

#include <string>
#include <utility>
#include <vector>

struct QwJob {
    std::string dir;                              // the folder the job belongs to
    std::vector<std::string> pages;               // result paths, in PDF order
    std::vector<std::pair<int, std::string>> removed;   // page that was taken out, and its place
    int sheet = 1;                                // QwPdfSize
    int quality = 2;                              // QwQuality
    int dpi = 300;                                // the resolution the pages were scanned at
    bool valid = false;                           // false: nothing to continue
};

// Where it lives, in the folder that already holds the ledger and the settings.
std::string qwJobPath();

// Write (or, with an empty job, delete) the job file.
bool qwJobSave(const QwJob& job);
void qwJobClear();

// Read it back. False when there is no job or it cannot be parsed.
bool qwJobLoad(QwJob* out);

// ---- the folder's habits ----
// Paper, quality and resolution are a property of the folder, not of the app: a folder of A4
// minutes should come back as A4 every time it is opened, without a trip to the menu. One small
// `habits.txt` holds a line per folder, so many folders each keep their own.
struct QwHabit {
    int sheet = -1;      // QwPdfSize, -1 when the folder has never said
    int quality = -1;    // QwQuality
    int dpi = 0;         // 0 when unset
    bool valid = false;
};

std::string qwHabitPath();

// Read (false when the folder has no line yet) and write the habit for one folder.
bool qwHabitLoad(const std::string& dirUtf8, QwHabit* out);
bool qwHabitSave(const std::string& dirUtf8, int sheet, int quality, int dpi);

#endif
