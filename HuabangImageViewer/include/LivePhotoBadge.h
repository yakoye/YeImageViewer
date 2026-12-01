#pragma once

#include <algorithm>
#include <string_view>

// 实况照片左上角的「实况」标记，交互对齐 macOS「照片」：打开时自动播放一遍
// （按设置，默认静音），鼠标悬停在标记上则连同声音从头播放。
// 这里只管几何，纯函数，可脱离 Win32 单独测试。
namespace LivePhotoBadge {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    constexpr bool empty() const {
        return width <= 0 || height <= 0;
    }

    constexpr bool contains(int px, int py) const {
        return !empty() && px >= x && py >= y && px < x + width && py < y + height;
    }
};

inline constexpr int LOGICAL_HEIGHT = 24;
inline constexpr int LOGICAL_MARGIN = 12;
inline constexpr int LOGICAL_PADDING_LEFT = 7;
inline constexpr int LOGICAL_ICON_SIZE = 16;
inline constexpr int LOGICAL_GAP = 5;
inline constexpr int LOGICAL_PADDING_RIGHT = 10;

constexpr int scaled(int value, int dpi) {
    return (value * dpi + 48) / 96;
}

// 与顶部加载提示同一套估算：非 Latin-1 字符（中文）按 14 逻辑像素，其余按 7。
constexpr int logicalTextWidth(std::wstring_view text) {
    int width = 0;
    for (const wchar_t character : text)
        width += character > 0xFF ? 14 : 7;
    return width;
}

constexpr int logicalWidth(int textWidth) {
    return LOGICAL_PADDING_LEFT + LOGICAL_ICON_SIZE + LOGICAL_GAP + textWidth + LOGICAL_PADDING_RIGHT;
}

// 标记贴在图片可见部分的左上角；图片放大到超出窗口时就贴在窗口左上角。
// 窗口太小放不下时返回空矩形，不画也不参与命中。
constexpr Rect place(Rect image, int canvasWidth, int canvasHeight, int dpi, int textWidth) {
    const int width = scaled(logicalWidth(textWidth), dpi);
    const int height = scaled(LOGICAL_HEIGHT, dpi);
    const int margin = scaled(LOGICAL_MARGIN, dpi);
    if (canvasWidth < width + margin * 2 || canvasHeight < height + margin * 2)
        return {};
    const int visibleLeft = std::clamp(image.x, 0, canvasWidth);
    const int visibleTop = std::clamp(image.y, 0, canvasHeight);
    return {
        std::clamp(visibleLeft + margin, margin, canvasWidth - width - margin),
        std::clamp(visibleTop + margin, margin, canvasHeight - height - margin),
        width,
        height,
    };
}


// 实况照片只画一个圆形图标（同心圆，大家都认识），不再写「LIVE / 实况」字样（维护者 2026-11-30：
// 标记压在照片上不好看）。优先放在图片外面：图片上方有地方就贴在图片左上角正上方，
// 否则左侧有地方就贴在左侧；图片铺满窗口时才退到窗口左上角。不和全屏信息条（avoid）重叠。
inline constexpr int LOGICAL_ICON_BADGE = 28;
inline constexpr int LOGICAL_OUTSIDE_GAP = 8;

constexpr bool intersects(Rect a, Rect b) {
    return !a.empty() && !b.empty() && a.x < b.x + b.width && b.x < a.x + a.width &&
        a.y < b.y + b.height && b.y < a.y + a.height;
}

constexpr Rect placeIcon(Rect image, int canvasWidth, int canvasHeight, int dpi, Rect avoid = {}) {
    const int size = scaled(LOGICAL_ICON_BADGE, dpi);
    const int margin = scaled(LOGICAL_MARGIN, dpi);
    const int gap = scaled(LOGICAL_OUTSIDE_GAP, dpi);
    if (canvasWidth < size + margin * 2 || canvasHeight < size + margin * 2)
        return {};
    const auto fits = [&](Rect r) {
        return r.x >= margin && r.y >= margin && r.x + r.width <= canvasWidth - margin &&
            r.y + r.height <= canvasHeight - margin && !intersects(r, avoid);
    };
    const Rect above{ image.x, image.y - gap - size, size, size };
    if (fits(above)) return above;
    const Rect left{ image.x - gap - size, image.y, size, size };
    if (fits(left)) return left;
    Rect corner{ margin, margin, size, size };
    if (intersects(corner, avoid)) corner.y = avoid.y + avoid.height + gap;
    return corner.y + size <= canvasHeight - margin ? corner : Rect{};
}
}
