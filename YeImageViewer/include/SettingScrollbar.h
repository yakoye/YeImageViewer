#pragma once
#include "SettingLayout.h"

namespace SettingScrollbar {
// 记录按下时的偏移，拖动零距离不应因滑块像素舍入而跳动。
struct Gesture {
    bool held = false;
    bool dragging = false;
    int tab = -1, startY = 0, startOffset = 0, contentHeight = 0;

    int begin(int page, int height, int offset, int y) {
        contentHeight = height;
        startOffset = SettingLayout::clampScrollOffset(height, offset);
        held = SettingLayout::maxScrollOffset(height) > 0;
        tab = page;
        startY = y;
        const int top = SettingLayout::scrollbarThumbY(height, startOffset);
        dragging = held && y >= top && y < top + SettingLayout::scrollbarThumbHeight(height);
        if (!held || dragging) return startOffset;
        const int step = SettingLayout::CONTENT_VIEW_HEIGHT - 24;
        return SettingLayout::clampScrollOffset(height, startOffset + (y < top ? -step : step));
    }

    int move(int y) const {
        const int travel = SettingLayout::CONTENT_VIEW_HEIGHT - 12 -
            SettingLayout::scrollbarThumbHeight(contentHeight);
        if (!dragging || travel <= 0) return startOffset;
        const auto delta = static_cast<long long>(y - startY) *
            SettingLayout::maxScrollOffset(contentHeight) / travel;
        return static_cast<int>(std::clamp(static_cast<long long>(startOffset) + delta,
            0LL, static_cast<long long>(SettingLayout::maxScrollOffset(contentHeight))));
    }
    void cancel() { dragging = false; } // 仍吞掉该手势的松键，避免误点下方设置。
    void release() { held = dragging = false; }
};
}
