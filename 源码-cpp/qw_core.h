// QuadWarp 原生版 —— 算法核心（纯 C++，不依赖任何第三方库）
#pragma once
#include <vector>
#include <cstdint>
#include <string>

// 8 位 RGB 图像。c=1 时表示灰度。
struct Img {
    int w = 0, h = 0, c = 3;
    std::vector<unsigned char> px;

    Img() {}
    Img(int W, int H, int C = 3) : w(W), h(H), c(C), px((size_t)W * H * C, 0) {}
    bool ok() const { return w > 0 && h > 0 && px.size() >= (size_t)w * h * c; }
    unsigned char* row(int y) { return px.data() + (size_t)y * w * c; }
    const unsigned char* row(int y) const { return px.data() + (size_t)y * w * c; }
    unsigned char* at(int x, int y) { return row(y) + (size_t)x * c; }
    const unsigned char* at(int x, int y) const { return row(y) + (size_t)x * c; }
};

// 把任意顺序的四个点整理成 [左上, 右上, 右下, 左下]
void orderPoints(const float in[8], float out[8]);

// 按四边形边长估算输出宽高
void autoSize(const float quad[8], int& outW, int& outH);

// 透视变换：quad 是图像坐标里的四个角，输出摆正后的 outW x outH。
// 缩小时先超采样再按面积平均降采样，避免摩尔纹（网点纹）。
Img warpByQuad(const Img& src, const float quad[8], int outW, int outH);

Img resizeArea(const Img& src, int W, int H);
Img toGray(const Img& src);

// 智能识别：找最像"一整张纸/屏幕"的四边形。返回是否找到，score 为 0~1 把握
bool detectQuad(const Img& rgb, float out[8], float& score, int work = 1000);
