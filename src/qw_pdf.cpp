#include "qw_pdf.h"

#include <cstdio>
#include <cstring>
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

bool qwWritePdf(const char* path, const std::vector<QwPdfPage>& pages, std::string& err) {
    err.clear();
    if (!path || !*path) { err = "no file name"; return false; }
    if (pages.empty()) { err = "no pages"; return false; }
    for (const auto& p : pages) {
        if (p.jpeg.empty() || p.w <= 0 || p.h <= 0) { err = "a page has no pixels"; return false; }
    }

    std::ofstream f(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
    if (!f) { err = "cannot write file"; return false; }

    // Object plan: 1 catalog, 2 page tree, then five per page (page, image, content).
    const int n = (int)pages.size();
    std::vector<long> offset((size_t)(3 + n * 3 + 1), 0);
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
    for (int i = 0; i < n; ++i) kids += std::to_string(3 + i * 3) + " 0 R ";
    objStart(2);
    body += "<< /Type /Pages /Count " + std::to_string(n) + " /Kids [" + kids + "] >>\nendobj\n";

    for (int i = 0; i < n; ++i) {
        const QwPdfPage& p = pages[(size_t)i];
        const int pageId = 3 + i * 3, imgId = pageId + 1, cntId = pageId + 2;
        const int dpi = p.dpi > 0 ? p.dpi : 300;
        const double wPt = (double)p.w * 72.0 / dpi;
        const double hPt = (double)p.h * 72.0 / dpi;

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

        const std::string content = "q " + fnum(wPt, 2) + " 0 0 " + fnum(hPt, 2) + " 0 0 cm /Im0 Do Q\n";
        objStart(cntId);
        body += "<< /Length " + std::to_string(content.size()) + " >>\nstream\n" + content +
                "endstream\nendobj\n";
    }

    const long xrefAt = (long)body.size();
    const int total = 3 + n * 3;   // highest object id + 1
    body += "xref\n0 " + std::to_string(total) + "\n";
    body += "0000000000 65535 f \n";
    for (int id = 1; id < total; ++id) {
        char line[32];
        std::snprintf(line, sizeof line, "%010ld 00000 n \n", offset[(size_t)id]);
        body += line;
    }
    body += "trailer\n<< /Size " + std::to_string(total) + " /Root 1 0 R >>\nstartxref\n" +
            std::to_string(xrefAt) + "\n%%EOF\n";

    f.write(body.data(), (std::streamsize)body.size());
    f.close();
    if (!f) { err = "write failed"; return false; }
    return true;
}
