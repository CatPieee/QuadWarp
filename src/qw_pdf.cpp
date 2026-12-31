#include "qw_pdf.h"

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

std::string fnum(double v, int decimals) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

}  // namespace

const char* qwPdfSizeLabel(int size) {
    switch (size) {
        case QW_PDF_A4: return "A4";
        case QW_PDF_LETTER: return "Letter";
        default: return "Fit the scan";
    }
}

void qwPdfSheet(int size, int imgW, int imgH, double& wPt, double& hPt) {
    if (size == QW_PDF_A4) { wPt = 595.276; hPt = 841.890; }
    else if (size == QW_PDF_LETTER) { wPt = 612.0; hPt = 792.0; }
    else { wPt = 0; hPt = 0; return; }
    if (imgW > imgH && wPt < hPt) std::swap(wPt, hPt);   // landscape scan, landscape sheet
}

std::string qwPdfTextString(const std::string& utf8) {
    bool plain = !utf8.empty();
    for (unsigned char c : utf8)
        if (c < 32 || c > 126) { plain = false; break; }

    char buf[16];
    if (plain) {
        std::string out = "(";
        for (unsigned char c : utf8) {
            if (c == '(' || c == ')' || c == '\\') out += '\\';
            out += (char)c;
        }
        return out + ")";
    }

    // Decode UTF-8 to code points, then write UTF-16BE as hex. A byte that does not decode
    // becomes U+FFFD rather than being dropped: a mangled name should look mangled once, not
    // collapse into a different name.
    std::string out = "<FEFF";
    size_t i = 0;
    while (i < utf8.size()) {
        const unsigned char b = (unsigned char)utf8[i];
        unsigned cp = 0xFFFD;
        size_t len = 1;
        if (b < 0x80) {
            cp = b;
        } else if ((b & 0xE0) == 0xC0) {
            len = 2;
            cp = b & 0x1Fu;
        } else if ((b & 0xF0) == 0xE0) {
            len = 3;
            cp = b & 0x0Fu;
        } else if ((b & 0xF8) == 0xF0) {
            len = 4;
            cp = b & 0x07u;
        }
        if (len > 1) {
            bool seq = i + len <= utf8.size();
            for (size_t k = 1; seq && k < len; k++) {
                const unsigned char k2 = (unsigned char)utf8[i + k];
                if ((k2 & 0xC0) != 0x80) seq = false;
                else cp = (cp << 6) | (k2 & 0x3Fu);
            }
            if (!seq || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                cp = 0xFFFD;
                len = 1;
            }
        }
        if (cp <= 0xFFFFu) {
            std::snprintf(buf, sizeof buf, "%04X", cp);
        } else {
            const unsigned v = cp - 0x10000u;
            std::snprintf(buf, sizeof buf, "%04X%04X", 0xD800u + (v >> 10), 0xDC00u + (v & 0x3FFu));
        }
        out += buf;
        i += len;
    }
    return out + ">";
}

bool qwWritePdfWith(const char* path, const std::vector<QwPdfPage>& pages, const QwPdfLayout& layout,
                    const char* title, std::string& err) {
    err.clear();
    if (!path || !*path) { err = "no file name"; return false; }
    if (pages.empty()) { err = "no pages"; return false; }
    for (const auto& p : pages) {
        if (p.jpeg.empty() || p.w <= 0 || p.h <= 0) { err = "a page has no pixels"; return false; }
    }

    std::ofstream f(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
    if (!f) { err = "cannot write file"; return false; }

    // 1 catalog, 2 page tree, 3 info, then five per page (page, image, content).
    const int n = (int)pages.size();
    const int firstPage = 4;
    std::vector<long> offset((size_t)(firstPage + n * 3 + 2), 0);
    std::string body;
    body.reserve(1 << 16);

    body += "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";   // the binary comment tells tools this is not text

    auto objStart = [&](int id) {
        offset[(size_t)id] = (long)body.size();
        body += std::to_string(id) + " 0 obj\n";
    };

    objStart(1);
    body += "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";

    std::string kids;
    for (int i = 0; i < n; ++i) kids += std::to_string(firstPage + i * 3) + " 0 R ";
    objStart(2);
    body += "<< /Type /Pages /Count " + std::to_string(n) + " /Kids [" + kids + "] >>\nendobj\n";

    // Document info: a reader shows the title, and "who made this" is worth being honest about.
    {
        time_t now = time(nullptr);
        struct tm tmv;
#ifdef _WIN32
        localtime_s(&tmv, &now);
#else
        localtime_r(&now, &tmv);
#endif
        char date[32];
        std::snprintf(date, sizeof date, "D:%04d%02d%02d%02d%02d%02d",
                      tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min,
                      tmv.tm_sec);
        objStart(3);
        body += "<< /Title " + qwPdfTextString(title && *title ? title : "QuadWarp scan") +
                " /Producer (QuadWarp) /Creator (QuadWarp) /CreationDate (" + date + ") >>\nendobj\n";
    }

    for (int i = 0; i < n; ++i) {
        const QwPdfPage& p = pages[(size_t)i];
        const int pageId = firstPage + i * 3, imgId = pageId + 1, cntId = pageId + 2;
        const int dpi = p.dpi > 0 ? p.dpi : 300;
        double wPt = (double)p.w * 72.0 / dpi;
        double hPt = (double)p.h * 72.0 / dpi;
        double imgW = wPt, imgH = hPt, imgX = 0, imgY = 0;

        if (layout.size == QW_PDF_A4 || layout.size == QW_PDF_LETTER) {
            double sheetW, sheetH;
            qwPdfSheet(layout.size, p.w, p.h, sheetW, sheetH);
            const double m = layout.marginPt > 0 ? layout.marginPt : 0;
            const double availW = std::max(1.0, sheetW - 2 * m), availH = std::max(1.0, sheetH - 2 * m);
            const double k = std::min(availW / wPt, availH / hPt);   // fill the sheet, keep the ratio
            imgW = wPt * k;
            imgH = hPt * k;
            imgX = (sheetW - imgW) * 0.5;
            imgY = (sheetH - imgH) * 0.5;
            wPt = sheetW;
            hPt = sheetH;
        }

        objStart(pageId);
        body += "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + fnum(wPt, 2) + " " + fnum(hPt, 2) +
                "] /Resources << /XObject << /Im0 " + std::to_string(imgId) +
                " 0 R >> >> /Contents " + std::to_string(cntId) + " 0 R >>\nendobj\n";

        objStart(imgId);
        body += "<< /Type /XObject /Subtype /Image /Width " + std::to_string(p.w) + " /Height " +
                std::to_string(p.h) +
                " /ColorSpace " + std::string(p.c == 1 ? "/DeviceGray" : "/DeviceRGB") +
                " /BitsPerComponent 8 /Filter /DCTDecode /Length " +
                std::to_string(p.jpeg.size()) + " >>\nstream\n";
        body.append((const char*)p.jpeg.data(), p.jpeg.size());
        body += "\nendstream\nendobj\n";

        const std::string content = "q " + fnum(imgW, 2) + " 0 0 " + fnum(imgH, 2) + " " +
                                    fnum(imgX, 2) + " " + fnum(imgY, 2) + " cm /Im0 Do Q\n";
        objStart(cntId);
        body += "<< /Length " + std::to_string(content.size()) + " >>\nstream\n" + content +
                "endstream\nendobj\n";
    }

    const long xrefAt = (long)body.size();
    const int total = firstPage + n * 3;   // highest object id + 1
    body += "xref\n0 " + std::to_string(total) + "\n";
    body += "0000000000 65535 f \n";
    for (int id = 1; id < total; ++id) {
        char line[32];
        std::snprintf(line, sizeof line, "%010ld 00000 n \n", offset[(size_t)id]);
        body += line;
    }
    body += "trailer\n<< /Size " + std::to_string(total) + " /Root 1 0 R /Info 3 0 R >>\nstartxref\n" +
            std::to_string(xrefAt) + "\n%%EOF\n";

    f.write(body.data(), (std::streamsize)body.size());
    f.close();
    if (!f) { err = "write failed"; return false; }
    return true;
}

bool qwWritePdf(const char* path, const std::vector<QwPdfPage>& pages, std::string& err) {
    QwPdfLayout fit;   // the historical behaviour: the page is the scan
    return qwWritePdfWith(path, pages, fit, "", err);
}
