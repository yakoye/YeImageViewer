#pragma once
#include <windows.h>
#include <opencv2/core.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>

// 抗锯齿圆角块、圆点，以及把它们画进 GDI 的小画布。设置窗口和颜色面板共用这一套，
// 两边的圆角才会是同一个样子。
//
// 为什么不用 cv::circle(LINE_AA) 拼角、也不用 GDI 的 RoundRect：前者实心圆会多出一圈半透明的
// 方角像素，深色按钮上看得出「豁口」；后者根本不抗锯齿。这里按像素算覆盖率（2×2 超采样）再混色。
// 颜色一律 0xAARRGGBB。
namespace SoftShapes {

inline cv::Scalar scalar(uint32_t argb) {
    return cv::Scalar(argb & 0xFF, (argb >> 8) & 0xFF, (argb >> 16) & 0xFF, (argb >> 24) & 0xFF);
}
inline COLORREF colorref(uint32_t argb) { return RGB((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF); }
inline uint32_t argb(COLORREF c) { return 0xFF000000u | (uint32_t(GetRValue(c)) << 16) | (uint32_t(GetGValue(c)) << 8) | GetBValue(c); }

inline void blend(cv::Mat& m, int x, int y, const cv::Scalar& c, double cover) {
    if (cover <= 0 || x < 0 || y < 0 || x >= m.cols || y >= m.rows) return;
    uchar* px = m.ptr<uchar>(y) + x * m.channels();
    for (int ch = 0; ch < std::min(4, m.channels()); ++ch)
        px[ch] = cv::saturate_cast<uchar>(px[ch] + (c[ch] - px[ch]) * std::min(1.0, cover));
}

// 圆心 (cx,cy)、半径 r 的圆对像素 (x,y) 的覆盖率，坐标按像素边缘算。
inline double discCover(int x, int y, double cx, double cy, double r) {
    double cover = 0;
    for (int sy = 0; sy < 2; ++sy) for (int sx = 0; sx < 2; ++sx)
        cover += std::clamp(r - std::hypot(x + 0.25 + 0.5 * sx - cx, y + 0.25 + 0.5 * sy - cy) + 0.5, 0.0, 1.0);
    return cover / 4.0;
}

inline void fillRounded(cv::Mat& m, const cv::Rect& r, uint32_t color, int radius) {
    if (r.width <= 0 || r.height <= 0) return;
    const auto c = scalar(color);
    radius = std::clamp(radius, 0, std::min(r.width, r.height) / 2);
    if (radius <= 1) { cv::rectangle(m, r, c, -1); return; }
    cv::rectangle(m, { r.x + radius, r.y, r.width - radius * 2, r.height }, c, -1);
    cv::rectangle(m, { r.x, r.y + radius, r.width, r.height - radius * 2 }, c, -1);
    const double rr = radius;
    const auto corner = [&](int x0, int y0, double cx, double cy) {
        for (int y = y0; y < y0 + radius; ++y) for (int x = x0; x < x0 + radius; ++x)
            blend(m, x, y, c, discCover(x, y, cx, cy, rr));
    };
    corner(r.x, r.y, r.x + rr, r.y + rr);
    corner(r.x + r.width - radius, r.y, r.x + r.width - rr, r.y + rr);
    corner(r.x, r.y + r.height - radius, r.x + rr, r.y + r.height - rr);
    corner(r.x + r.width - radius, r.y + r.height - radius, r.x + r.width - rr, r.y + r.height - rr);
}

// 带描边的圆角块：先铺描边色，再内缩铺底色。
inline void fillOutlined(cv::Mat& m, const cv::Rect& r, uint32_t fill, uint32_t border, int radius, int width) {
    width = std::max(1, width);
    fillRounded(m, r, border, radius);
    fillRounded(m, { r.x + width, r.y + width, r.width - 2 * width, r.height - 2 * width }, fill, std::max(0, radius - width));
}

inline void fillDisc(cv::Mat& m, double cx, double cy, double radius, uint32_t color) {
    if (radius <= 0) return;
    const auto c = scalar(color);
    const int x0 = std::max(0, int(std::floor(cx - radius - 1))), x1 = std::min(m.cols, int(std::ceil(cx + radius + 1)));
    const int y0 = std::max(0, int(std::floor(cy - radius - 1))), y1 = std::min(m.rows, int(std::ceil(cy + radius + 1)));
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) blend(m, x, y, c, discCover(x, y, cx, cy, radius));
}

// 圆环（描边圆）：外圆减内圆的覆盖率。
inline void strokeDisc(cv::Mat& m, double cx, double cy, double radius, double width, uint32_t color) {
    const auto c = scalar(color);
    const double outer = radius + width / 2, inner = radius - width / 2;
    const int x0 = std::max(0, int(std::floor(cx - outer - 1))), x1 = std::min(m.cols, int(std::ceil(cx + outer + 1)));
    const int y0 = std::max(0, int(std::floor(cy - outer - 1))), y1 = std::min(m.rows, int(std::ceil(cy + outer + 1)));
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x)
        blend(m, x, y, c, discCover(x, y, cx, cy, outer) - (inner > 0 ? discCover(x, y, cx, cy, inner) : 0.0));
}

// 把一张不透明的 BGRA 图按圆角裁进 m：角外保留 m 原来的像素，边缘按覆盖率过渡。
// radius = 短边一半时就是圆（取色盘）或胶囊（滑杆）。
inline void blitRounded(cv::Mat& m, const cv::Mat& image, int x, int y, int radius) {
    const int w = image.cols, h = image.rows;
    radius = std::clamp(radius, 0, std::min(w, h) / 2);
    for (int row = 0; row < h; ++row) {
        const int ty = y + row;
        if (ty < 0 || ty >= m.rows) continue;
        for (int col = 0; col < w; ++col) {
            const int tx = x + col;
            if (tx < 0 || tx >= m.cols) continue;
            double cover = 1.0;
            const bool left = col < radius, right = col >= w - radius, top = row < radius, bottom = row >= h - radius;
            if ((left || right) && (top || bottom))
                cover = discCover(col, row, left ? radius : w - radius, top ? radius : h - radius, radius);
            const auto& p = image.at<cv::Vec4b>(row, col);
            blend(m, tx, ty, cv::Scalar(p[0], p[1], p[2], 255), cover);
        }
    }
}

// GDI 用的离屏小画布：32 位 DIB，既能当 HDC 写字，也能当 cv::Mat 画抗锯齿形状，最后一次贴回去。
// 交替使用两边之前要 GdiFlush()（flush() 已经做了）。
class Canvas {
    HDC dc_ = nullptr; HBITMAP bitmap_ = nullptr, previous_ = nullptr; void* bits_ = nullptr; int w_ = 0, h_ = 0;
public:
    cv::Mat mat;
    Canvas(int width, int height) : w_(std::max(1, width)), h_(std::max(1, height)) {
        BITMAPINFO info{}; info.bmiHeader = { sizeof(BITMAPINFOHEADER), w_, -h_, 1, 32, BI_RGB };
        dc_ = CreateCompatibleDC(nullptr);
        bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &bits_, nullptr, 0);
        if (bitmap_ && bits_) { previous_ = static_cast<HBITMAP>(SelectObject(dc_, bitmap_)); mat = cv::Mat(h_, w_, CV_8UC4, bits_); }
    }
    ~Canvas() { if (previous_) SelectObject(dc_, previous_); if (bitmap_) DeleteObject(bitmap_); if (dc_) DeleteDC(dc_); }
    Canvas(const Canvas&) = delete; Canvas& operator=(const Canvas&) = delete;
    bool valid() const { return !mat.empty(); }
    HDC dc() const { return dc_; }
    int width() const { return w_; }
    int height() const { return h_; }
    void flush() const { GdiFlush(); }
    void clear(uint32_t color) { if (valid()) mat.setTo(scalar(color | 0xFF000000u)); }
    void blit(HDC target, int x, int y) const { GdiFlush(); BitBlt(target, x, y, w_, h_, dc_, 0, 0, SRCCOPY); }
};

}
