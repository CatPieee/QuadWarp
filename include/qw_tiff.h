// QuadWarp -- TIFF, read and written from scratch.
//
// TIFF is what document scanners have produced for thirty years, and a scanner tool that can only
// hand back a PDF is half a tool. The format is also the simplest of the containers to write by
// hand: a header, one IFD per page, and the pixels behind them. No library, no compression, no
// platform back end -- the same bytes on macOS, Windows and Linux, which is the point. The reader
// below matters just as much: without it a .tif we wrote could not be opened again on Windows or
// Linux, where there is no ImageIO to lean on.
#ifndef QW_TIFF_H
#define QW_TIFF_H

#include <string>
#include <vector>

#include "qw_core.h"

// One baseline TIFF holding every page, in order. Gray pages stay gray; colour pages stay RGB
// (an alpha channel is dropped rather than blended, because a document has no transparency).
// dpi is written as the resolution pair; 0 means 72, the TIFF default.
bool qwWriteTiffMulti(const char* pathUtf8, const std::vector<Img>& pages, int dpi, std::string& err);

// One page of a TIFF, read without a library: 8 bits a sample, strips, uncompressed or PackBits,
// white-is-zero flipped so 0 means black like everywhere else here. pageCount (optional) receives
// how many pages the file holds, which is 0 when the file is not a TIFF at all. False on failure.
bool qwReadTiffPage(const char* pathUtf8, int pageIndex, Img& out, int* pageCount);

#endif
