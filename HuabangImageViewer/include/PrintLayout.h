#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// 打印路径上的尺寸计算。
//
// 单独拎出来是因为这里曾经出过一个只在极端长宽比下才犯的错：按比例缩放时
// 只算缩放系数、不管算出来的边长，一张 10000x1 的图缩到 800 宽，高就成了
// round(1 * 0.08) = 0，于是「打印」点下去什么都不发生——预览窗口压根建不起来，
// 也没有任何提示。页面排版那边同样的算法会得出一个 0 高的 ROI。
//
// 所以这里的每个函数都保证：输出的边长至少 1 像素，而且绝不超出容器；
// 输入不合法时明确说「不行」，而不是返回一个会让下游崩掉的尺寸。
namespace PrintLayout {

struct FittedSize {
    int width = 0;
    int height = 0;
    bool valid = false;
};

// 预览：按最长边缩进 boxSize x boxSize 的方形画布。
// 极端长宽比下短边会被抬到 1 像素——这时比例已经没法保住了，但「看得见」
// 比「按比例但看不见」有用。
inline FittedSize previewSize(int imageWidth, int imageHeight, int boxSize) {
    if (imageWidth <= 0 || imageHeight <= 0 || boxSize <= 0)
        return {};

    const int longest = std::max(imageWidth, imageHeight);
    const double scale = static_cast<double>(boxSize) / longest;

    FittedSize fitted;
    fitted.width = std::clamp(static_cast<int>(std::lround(imageWidth * scale)), 1, boxSize);
    fitted.height = std::clamp(static_cast<int>(std::lround(imageHeight * scale)), 1, boxSize);
    fitted.valid = true;
    return fitted;
}

struct Placement {
    int width = 0;
    int height = 0;
    int offsetX = 0;
    int offsetY = 0;
    bool valid = false;
};

// 打印页排版：按 fillRatio（0.9 即四周留 5% 白边）等比缩放后居中。
// 返回的矩形保证完整落在页面里，可以直接拿去建 ROI。
inline Placement pagePlacement(int imageWidth, int imageHeight,
    int pageWidth, int pageHeight, double fillRatio) {
    if (imageWidth <= 0 || imageHeight <= 0 || pageWidth <= 0 || pageHeight <= 0)
        return {};
    if (!(fillRatio > 0.0))
        return {};

    const double scale = fillRatio * std::min(
        static_cast<double>(pageWidth) / imageWidth,
        static_cast<double>(pageHeight) / imageHeight);

    Placement placement;
    placement.width = std::clamp(static_cast<int>(std::lround(imageWidth * scale)), 1, pageWidth);
    placement.height = std::clamp(static_cast<int>(std::lround(imageHeight * scale)), 1, pageHeight);
    // +1 让差值为奇数时也居中偏左/上一个像素，而不是漏出一侧
    placement.offsetX = (pageWidth - placement.width + 1) / 2;
    placement.offsetY = (pageHeight - placement.height + 1) / 2;
    placement.valid = true;
    return placement;
}

// 把超大图压到 limit 以内。没超就原样返回，省掉一次没必要的重采样。
inline FittedSize cappedSize(int imageWidth, int imageHeight, int limit) {
    if (imageWidth <= 0 || imageHeight <= 0 || limit <= 0)
        return {};

    if (imageWidth <= limit && imageHeight <= limit)
        return { imageWidth, imageHeight, true };

    const double scale = std::min(
        static_cast<double>(limit) / imageWidth,
        static_cast<double>(limit) / imageHeight);

    FittedSize fitted;
    fitted.width = std::clamp(static_cast<int>(std::lround(imageWidth * scale)), 1, limit);
    fitted.height = std::clamp(static_cast<int>(std::lround(imageHeight * scale)), 1, limit);
    fitted.valid = true;
    return fitted;
}

// ===== 打印选项：旋转、纸张方向、尺寸模式（论坛 121 楼）=====
//
// 打印窗口里的三组选项都在这里算，绘制预览和真正出纸走同一套函数，
// 预览看到的就是纸上会出现的——这类错只有纸出来才看得见。

enum class FitMode : uint32_t { Fit = 0, Fill = 1, Custom = 2, Count = 3 };
enum class Orientation : uint32_t { Auto = 0, Portrait = 1, Landscape = 2, Count = 3 };

inline constexpr int MIN_PERCENT = 10;
inline constexpr int MAX_PERCENT = 200;
inline constexpr int DEFAULT_PERCENT = 100;
inline constexpr double FIT_RATIO = 0.9;   // 「适应页面」四周各留 5%

inline int clampPercent(int percent) {
    return std::clamp(percent, MIN_PERCENT, MAX_PERCENT);
}

// 顺时针转 quarterTurns 个 90° 之后的宽高。负数和超过 3 的值按模 4 处理。
inline void rotatedSize(int width, int height, int quarterTurns, int& outWidth, int& outHeight) {
    const int turns = ((quarterTurns % 4) + 4) % 4;
    outWidth = (turns % 2) ? height : width;
    outHeight = (turns % 2) ? width : height;
}

// 纸张该不该横放。自动：按（旋转后的）图片横竖来定，正方形按纵向。
inline bool landscapePage(Orientation orientation, int imageWidth, int imageHeight) {
    switch (orientation) {
    case Orientation::Portrait: return false;
    case Orientation::Landscape: return true;
    default: return imageWidth > imageHeight;
    }
}

// 一页上的摆放：源图里取哪一块（铺满或放大超页时要裁），放到页面哪里。
struct PageLayout {
    int srcX = 0, srcY = 0, srcWidth = 0, srcHeight = 0;
    int destX = 0, destY = 0, destWidth = 0, destHeight = 0;
    bool valid = false;
};

// 适应：完整放进页面、四周留 5%。
// 铺满：盖满整页，超出的部分居中裁掉。
// 自定义：以「适应」为 100%，10% ~ 200%；超出页面的部分同样居中裁掉。
// 保证：源矩形完整落在图内、目标矩形完整落在页内、所有边长至少 1 像素。
inline PageLayout layoutOnPage(int imageWidth, int imageHeight, int pageWidth, int pageHeight,
    FitMode mode, int percent) {
    if (imageWidth <= 0 || imageHeight <= 0 || pageWidth <= 0 || pageHeight <= 0)
        return {};

    const double widthRatio = static_cast<double>(pageWidth) / imageWidth;
    const double heightRatio = static_cast<double>(pageHeight) / imageHeight;
    double scale = FIT_RATIO * std::min(widthRatio, heightRatio);
    if (mode == FitMode::Fill)
        scale = std::max(widthRatio, heightRatio);
    else if (mode == FitMode::Custom)
        scale *= clampPercent(percent) / 100.0;
    if (!(scale > 0.0))
        return {};

    PageLayout layout;
    const double scaledWidth = imageWidth * scale;
    const double scaledHeight = imageHeight * scale;
    layout.destWidth = std::clamp(static_cast<int>(std::lround(std::min<double>(scaledWidth, pageWidth))), 1, pageWidth);
    layout.destHeight = std::clamp(static_cast<int>(std::lround(std::min<double>(scaledHeight, pageHeight))), 1, pageHeight);
    layout.destX = (pageWidth - layout.destWidth + 1) / 2;
    layout.destY = (pageHeight - layout.destHeight + 1) / 2;

    // 目标只装得下源图的一部分时，按同一比例换算回源图，居中取那一块。
    layout.srcWidth = scaledWidth > pageWidth ?
        std::clamp(static_cast<int>(std::lround(pageWidth / scale)), 1, imageWidth) : imageWidth;
    layout.srcHeight = scaledHeight > pageHeight ?
        std::clamp(static_cast<int>(std::lround(pageHeight / scale)), 1, imageHeight) : imageHeight;
    layout.srcX = (imageWidth - layout.srcWidth) / 2;
    layout.srcY = (imageHeight - layout.srcHeight) / 2;
    layout.valid = true;
    return layout;
}

} // namespace PrintLayout
