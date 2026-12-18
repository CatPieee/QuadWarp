// 自检：命令行验证算法（不属于 App，只用于回归测试）
#include "qw_core.h"
#include "qw_io.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <chrono>
#include <string>
#include <filesystem>

static void drawLine(Img& im, float x0, float y0, float x1, float y1,
                     unsigned char r, unsigned char g, unsigned char b, int thick) {
    float dx = x1 - x0, dy = y1 - y0;
    int n = (int)(std::max(fabsf(dx), fabsf(dy))) + 1;
    for (int i = 0; i <= n; i++) {
        float t = n ? (float)i / n : 0;
        int cx = (int)lroundf(x0 + dx * t), cy = (int)lroundf(y0 + dy * t);
        for (int oy = -thick; oy <= thick; oy++)
            for (int ox = -thick; ox <= thick; ox++) {
                int px = cx + ox, py = cy + oy;
                if (px < 0 || py < 0 || px >= im.w || py >= im.h) continue;
                unsigned char* p = im.at(px, py);
                p[0] = r; p[1] = g; p[2] = b;
            }
    }
}

static int fails = 0;
static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) fails++;
}

static Img makeTestImage() {
    Img im(800, 600, 3);
    for (int y = 0; y < 600; y++)
        for (int x = 0; x < 800; x++) {
            unsigned char* p = im.at(x, y);
            p[0] = 40; p[1] = 40; p[2] = 46;
        }
    // 画一个"纸"：斜四边形，四象限不同颜色
    float q[8] = {180, 120, 640, 90, 680, 500, 160, 520};
    for (int y = 0; y < 600; y++)
        for (int x = 0; x < 800; x++) {
            // 简单点内测试
            int inside = 1, sign = 0;
            for (int i = 0; i < 4; i++) {
                float x1 = q[i * 2], y1 = q[i * 2 + 1];
                float x2 = q[((i + 1) % 4) * 2], y2 = q[((i + 1) % 4) * 2 + 1];
                float cr = (x2 - x1) * (y - y1) - (y2 - y1) * (x - x1);
                int s = cr > 0 ? 1 : -1;
                if (sign == 0) sign = s;
                else if (s != sign) { inside = 0; break; }
            }
            if (!inside) continue;
            unsigned char* p = im.at(x, y);
            bool left = x < 410, top = y < 300;
            if (top && left) { p[0] = 240; p[1] = 60; p[2] = 60; }
            else if (top) { p[0] = 60; p[1] = 200; p[2] = 90; }
            else if (left) { p[0] = 70; p[1] = 110; p[2] = 240; }
            else { p[0] = 230; p[1] = 220; p[2] = 60; }
        }
    return im;
}

int main(int argc, char** argv) {
    // 跨平台的临时目录
    std::error_code ec;
    std::filesystem::path tmp = std::filesystem::temp_directory_path(ec);
    if (ec) tmp = ".";
    std::string warpOut = (tmp / "qw_detect_warp.png").string();
    std::string ovlOut = (tmp / "qw_overlay.png").string();

    // 1. 点排序
    {
        float in[8] = {680, 500, 180, 120, 160, 520, 640, 90};   // 打乱
        float out[8];
        orderPoints(in, out);
        bool ok = fabsf(out[0] - 180) < 1 && fabsf(out[1] - 120) < 1 &&
                  fabsf(out[2] - 640) < 1 && fabsf(out[3] - 90) < 1 &&
                  fabsf(out[4] - 680) < 1 && fabsf(out[5] - 500) < 1 &&
                  fabsf(out[6] - 160) < 1 && fabsf(out[7] - 520) < 1;
        printf("点排序结果: (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f)\n",
               out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
        check(ok, "orderPoints 归位到 左上/右上/右下/左下");
    }

    // 2. 尺寸估算
    {
        float q[8] = {180, 120, 640, 90, 680, 500, 160, 520};
        int w, h;
        autoSize(q, w, h);
        printf("自动尺寸: %d x %d\n", w, h);
        check(w > 480 && w < 560 && h > 370 && h < 450, "autoSize 估算量级合理");
    }

    // 3. 透视变换：四象限颜色应回到对应角
    Img test = makeTestImage();
    {
        float q[8] = {180, 120, 640, 90, 680, 500, 160, 520};
        Img out = warpByQuad(test, q, 400, 320);
        check(out.w == 400 && out.h == 320, "warp 输出尺寸正确");
        unsigned char tl[3], tr[3], br[3], bl[3];
        memcpy(tl, out.at(12, 12), 3);
        memcpy(tr, out.at(388, 12), 3);
        memcpy(br, out.at(388, 308), 3);
        memcpy(bl, out.at(12, 308), 3);
        printf("四角取色 TL(%d,%d,%d) TR(%d,%d,%d) BR(%d,%d,%d) BL(%d,%d,%d)\n",
               tl[0], tl[1], tl[2], tr[0], tr[1], tr[2], br[0], br[1], br[2], bl[0], bl[1], bl[2]);
        check(tl[0] > 200 && tl[1] < 120, "左上为红色象限");
        check(tr[1] > 150 && tr[0] < 120, "右上为绿色象限");
        check(bl[2] > 200 && bl[0] < 120, "左下为蓝色象限");
        check(br[0] > 190 && br[1] > 180 && br[2] < 120, "右下为黄色象限");
    }

    // 4. 四点顺序打乱，结果应一致
    {
        float a[8] = {180, 120, 640, 90, 680, 500, 160, 520};
        float b[8] = {680, 500, 160, 520, 640, 90, 180, 120};
        Img o1 = warpByQuad(test, a, 200, 160);
        Img o2 = warpByQuad(test, b, 200, 160);
        int diff = 0;
        for (size_t i = 0; i < o1.px.size(); i += 97)
            diff += abs((int)o1.px[i] - (int)o2.px[i]);
        check(diff == 0, "点顺序不影响结果");
    }

    // 5. 缩小时抗锯齿（网点图不应出现摩尔纹）
    {
        Img ht(1200, 1700, 3);
        for (int y = 0; y < ht.h; y++)
            for (int x = 0; x < ht.w; x++) {
                int v = ((x % 4 == 0) || (y % 4 == 0)) ? 120 : 240;
                unsigned char* p = ht.at(x, y);
                p[0] = p[1] = p[2] = (unsigned char)v;
            }
        float q[8] = {0, 0, 1199, 0, 1199, 1699, 0, 1699};
        Img small = warpByQuad(ht, q, 300, 425);
        double sum = 0, sq = 0;
        int n = 0;
        for (int y = 100; y < small.h - 100; y++)
            for (int x = 100; x < small.w - 100; x++) {
                double v = small.at(x, y)[0];
                sum += v; sq += v * v; n++;
            }
        double mean = sum / n, var = sq / n - mean * mean;
        printf("缩小后灰度均值 %.1f 标准差 %.2f\n", mean, sqrt(var));
        check(sqrt(var) < 3.0, "超采样缩小后纹理均匀（无摩尔纹）");
    }

    // 6. 智能识别（真实样本）
    if (argc > 1) {
        Img im = loadImageFile(argv[1]);
        if (!im.ok()) { printf("读图失败: %s\n", argv[1]); fails++; }
        else {
            auto t0 = std::chrono::steady_clock::now();
            float q[8], sc = 0;
            bool ok = detectQuad(im, q, sc);
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            printf("识别 %dx%d -> %s 把握 %.2f\n", im.w, im.h, ok ? "" : "(无)", sc);
            if (ok) {
                printf("四角: (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) 用时 %.0f ms\n",
                       q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], ms);
                Img out = warpByQuad(im, q, 800, 600);
                saveImageFile(out, warpOut.c_str(), false);
                Img ov = im;
                for (int i = 0; i < 4; i++)
                    drawLine(ov, q[i * 2], q[i * 2 + 1],
                             q[((i + 1) % 4) * 2], q[((i + 1) % 4) * 2 + 1], 255, 60, 0, 4);
                for (int i = 0; i < 4; i++) {
                    int cx = (int)q[i * 2], cy = (int)q[i * 2 + 1];
                    for (int oy = -12; oy <= 12; oy++)
                        for (int ox = -12; ox <= 12; ox++) {
                            if (ox * ox + oy * oy > 144) continue;
                            int px = cx + ox, py = cy + oy;
                            if (px < 0 || py < 0 || px >= ov.w || py >= ov.h) continue;
                            unsigned char* p = ov.at(px, py);
                            p[0] = 0; p[1] = 220; p[2] = 255;
                        }
                }
                saveImageFile(ov, ovlOut.c_str(), false);
            }
            check(ok && sc > 0.4f, "detectQuad 找到可信四边形");
        }
    }
    printf("\n%s（失败 %d 项）\n", fails ? "有失败" : "全部通过", fails);
    return fails ? 1 : 0;
}
