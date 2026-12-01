#pragma once

#include <algorithm>

// 打开带图层的文件（PSD/PSB 等）时右上角那条淡淡的「含 N 个图层 · 点击查看」提示。
// 放右上角：点了以后图层与通道面板就从右边出来，提示和结果在同一侧（维护者 2026-11-30）。
// 这里只管时序和位置（有配套单元测试），怎么画、点了做什么在 main.cpp。
//
// 维护者 2026-11-30 定的：提示要「淡」——不抢画面、几秒后自己消失、同一个文件本次运行只提示一次；
// 点一下就等于右键「图层与通道」。鼠标停在上面时不消失，免得伸手去点的路上它没了。
namespace LayerHint {

inline constexpr int FADE_IN_MS = 200;
inline constexpr int HOLD_MS = 4000;
inline constexpr int FADE_OUT_MS = 600;
inline constexpr int TOTAL_MS = FADE_IN_MS + HOLD_MS + FADE_OUT_MS;

// 「淡」靠这两个上限：底色最多 55% 不透明，文字也不是纯白。
inline constexpr unsigned SURFACE_ARGB = 0x8C000000u;   // 维护者定的「淡」：不跟浮层统一的 92% 底
inline constexpr unsigned SURFACE_HOVER_ARGB = 0xD9000000u;
inline constexpr unsigned TEXT_ARGB = 0xFFE6E9EFu;

inline constexpr int LOGICAL_MARGIN = 12;
inline constexpr int LOGICAL_HEIGHT = 30;
inline constexpr int LOGICAL_PADDING = 12;
inline constexpr int LOGICAL_ICON = 14;
inline constexpr int LOGICAL_ICON_GAP = 8;

struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
    constexpr bool empty() const { return width <= 0 || height <= 0; }
    constexpr bool contains(int px, int py) const {
        return !empty() && px >= x && py >= y && px < x + width && py < y + height;
    }
};

constexpr int scaled(int logical, int dpi) { return (logical * dpi + 48) / 96; }

// 0~255 的整体不透明度。elapsed < 0 视为还没开始；超过 TOTAL_MS 为 0（结束）。
constexpr int opacity(long long elapsedMs) {
    if (elapsedMs < 0 || elapsedMs >= TOTAL_MS) return 0;
    if (elapsedMs < FADE_IN_MS) return static_cast<int>(elapsedMs * 255 / FADE_IN_MS);
    if (elapsedMs < FADE_IN_MS + HOLD_MS) return 255;
    return static_cast<int>((TOTAL_MS - elapsedMs) * 255 / FADE_OUT_MS);
}

constexpr bool finished(long long elapsedMs) { return elapsedMs >= TOTAL_MS; }

// 悬停时把时钟拨回「刚完全显示」，移开后重新完整停留一次再淡出。
constexpr long long hoverElapsed() { return FADE_IN_MS; }

constexpr bool intersects(Rect a, Rect b) {
    return !a.empty() && !b.empty() && a.x < b.x + b.width && b.x < a.x + a.width &&
        a.y < b.y + b.height && b.y < a.y + a.height;
}

// 右上角；topOffset 是沉浸显示信息条要让开的高度，avoid 是同在右上角的按钮（沉浸显示的关闭钮），
// 撞上了就挪到它左边。放不下（窗口太小）就返回空，不画也不能点。
constexpr Rect place(int canvasWidth, int canvasHeight, int dpi, int textWidth, int topOffset = 0, Rect avoid = {}) {
    const int margin = scaled(LOGICAL_MARGIN, dpi);
    const int height = scaled(LOGICAL_HEIGHT, dpi);
    const int width = scaled(LOGICAL_PADDING * 2 + LOGICAL_ICON + LOGICAL_ICON_GAP, dpi) + std::max(0, textWidth);
    Rect r{ canvasWidth - margin - width, margin + std::max(0, topOffset), width, height };
    if (intersects(r, avoid)) r.x = avoid.x - scaled(6, dpi) - width;
    if (r.x < margin || r.y + r.height > canvasHeight - margin) return {};
    return r;
}

}
