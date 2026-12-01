#pragma once

#include <array>
#include <cstdint>

namespace HomeScreenLayout {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

// 内容区的设计坐标（下面各矩形都在这 500×350 里）。
inline constexpr int WIDTH = 500;
inline constexpr int HEIGHT = 372;   // 2026-12-01 底部加了版本号一行
inline constexpr int BASE_DPI = 96;

// 整张首页（= 无图启动时的窗口客户区）和设置窗口差不多大（维护者 2026-12-01）：
// 原来窗口正好 500×350，底部浮动工具栏压住了「设置」按钮，点不到。
// 内容放大 1.3 倍、水平居中，竖直方向在「去掉底部工具栏那一截」的空间里居中。
inline constexpr int CANVAS_WIDTH = 900;
inline constexpr int CANVAS_HEIGHT = 640;
inline constexpr int CONTENT_SCALE_NUM = 13, CONTENT_SCALE_DEN = 10;
inline constexpr int TOOLBAR_RESERVE = 84;   // 工具栏 50 + 底边距 20 + 悬停显现区 12，再留一点
inline constexpr int CONTENT_WIDTH = WIDTH * CONTENT_SCALE_NUM / CONTENT_SCALE_DEN;    // 650
inline constexpr int CONTENT_HEIGHT = HEIGHT * CONTENT_SCALE_NUM / CONTENT_SCALE_DEN;  // 455
inline constexpr int CONTENT_X = (CANVAS_WIDTH - CONTENT_WIDTH) / 2;
inline constexpr int CONTENT_Y = (CANVAS_HEIGHT - TOOLBAR_RESERVE - CONTENT_HEIGHT) / 2;
inline constexpr Rect TITLE{ 40, 18, 420, 36 };
inline constexpr Rect SUBTITLE{ 40, 54, 420, 24 };
inline constexpr Rect OPEN_BUTTON{ 36, 92, 428, 66 };
inline constexpr std::array<Rect, 3> GUIDE_CARDS{
    Rect{ 36, 174, 136, 108 },
    Rect{ 182, 174, 136, 108 },
    Rect{ 328, 174, 136, 108 },
};
// 底部原来是一行「设置 → 快捷键：…」的指引文字，改成能直接点的按钮（维护者 2026-12-01）：
// 「文件关联」直接打开设置的文件关联一节，「设置」打开设置首页；两个按钮并排居中。
inline constexpr Rect ASSOCIATION_BUTTON{ 130, 298, 116, 32 };
inline constexpr Rect SETTINGS_BUTTON{ 254, 298, 116, 32 };
// 最下面一行小字：版本号 · 提交号 · 编译时间（和设置 › 关于里的一样），反馈问题时一眼对上是哪次构建
inline constexpr Rect VERSION_LINE{ 36, 340, 428, 22 };

constexpr int scaleForDpi(int value, int dpi) {
    return dpi > 0 ? (value * dpi + BASE_DPI / 2) / BASE_DPI : value;
}

// 整张首页在该 DPI 下的像素尺寸（窗口客户区按它定）
constexpr Rect nativeCanvas(int dpi) {
    return { 0, 0, scaleForDpi(CANVAS_WIDTH, dpi), scaleForDpi(CANVAS_HEIGHT, dpi) };
}
// 内容区按放大后的 DPI 画，文字和圆角都是原生清晰度，不是位图放大
constexpr int contentDpi(int dpi) {
    return (dpi > 0 ? dpi : BASE_DPI) * CONTENT_SCALE_NUM / CONTENT_SCALE_DEN;
}
// 内容区在整张首页里的位置（像素）
constexpr Rect contentPlacement(int dpi) {
    return { scaleForDpi(CONTENT_X, dpi), scaleForDpi(CONTENT_Y, dpi),
             scaleForDpi(WIDTH, contentDpi(dpi)), scaleForDpi(HEIGHT, contentDpi(dpi)) };
}

constexpr bool isInside(const Rect& rect) {
    return rect.x >= 0 && rect.y >= 0 && rect.width > 0 && rect.height > 0 &&
        rect.x + rect.width <= WIDTH && rect.y + rect.height <= HEIGHT;
}

constexpr bool overlaps(const Rect& left, const Rect& right) {
    return left.x < right.x + right.width && right.x < left.x + left.width &&
        left.y < right.y + right.height && right.y < left.y + left.height;
}

constexpr bool contains(const Rect& rect, int x, int y) {
    return rect.x <= x && x < rect.x + rect.width &&
        rect.y <= y && y < rect.y + rect.height;
}

// Map a client-area click through the rendered home-screen rectangle. This
// keeps the primary action functional when Windows DPI or window fitting scales
// the 500 x 350 canvas.
// 客户区一点 → 内容区设计坐标：先按整张首页实际画出来的矩形折回 900×640，再去掉内容区偏移、除以放大倍数。
constexpr bool hitContentRect(const Rect& target, const Rect& renderedHome, int clientX, int clientY) {
    if (renderedHome.width <= 0 || renderedHome.height <= 0 ||
        !contains(renderedHome, clientX, clientY))
        return false;
    const int64_t canvasX = static_cast<int64_t>(clientX - renderedHome.x) * CANVAS_WIDTH * 1000 / renderedHome.width;
    const int64_t canvasY = static_cast<int64_t>(clientY - renderedHome.y) * CANVAS_HEIGHT * 1000 / renderedHome.height;
    const int sourceX = static_cast<int>((canvasX - CONTENT_X * 1000LL) * CONTENT_SCALE_DEN / CONTENT_SCALE_NUM / 1000);
    const int sourceY = static_cast<int>((canvasY - CONTENT_Y * 1000LL) * CONTENT_SCALE_DEN / CONTENT_SCALE_NUM / 1000);
    return contains(target, sourceX, sourceY);
}
constexpr bool hitOpenButton(const Rect& renderedHome, int clientX, int clientY) {
    return hitContentRect(OPEN_BUTTON, renderedHome, clientX, clientY);
}
constexpr bool hitSettingsButton(const Rect& renderedHome, int clientX, int clientY) {
    return hitContentRect(SETTINGS_BUTTON, renderedHome, clientX, clientY);
}
constexpr bool hitAssociationButton(const Rect& renderedHome, int clientX, int clientY) {
    return hitContentRect(ASSOCIATION_BUTTON, renderedHome, clientX, clientY);
}

constexpr bool hasSeparatedGuideCards() {
    for (std::size_t index = 0; index < GUIDE_CARDS.size(); ++index) {
        if (!isInside(GUIDE_CARDS[index]))
            return false;
        for (std::size_t other = index + 1; other < GUIDE_CARDS.size(); ++other) {
            if (overlaps(GUIDE_CARDS[index], GUIDE_CARDS[other]))
                return false;
        }
    }
    return true;
}

inline constexpr bool USES_LEGACY_JARKVIEWER_DIAGRAM = false;
inline constexpr bool USES_RASTER_HERO_IMAGE = false;

static_assert(isInside(TITLE) && isInside(SUBTITLE));
static_assert(isInside(OPEN_BUTTON) && isInside(SETTINGS_BUTTON) && isInside(ASSOCIATION_BUTTON) && isInside(VERSION_LINE));
static_assert(!overlaps(ASSOCIATION_BUTTON, SETTINGS_BUTTON) && !overlaps(SETTINGS_BUTTON, VERSION_LINE));
static_assert(hasSeparatedGuideCards());
static_assert(CONTENT_X >= 0 && CONTENT_Y >= 0 && CONTENT_X + CONTENT_WIDTH <= CANVAS_WIDTH &&
    CONTENT_Y + CONTENT_HEIGHT <= CANVAS_HEIGHT - TOOLBAR_RESERVE);

}
