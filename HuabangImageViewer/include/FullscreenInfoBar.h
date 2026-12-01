#pragma once

#include <algorithm>
#include <string>

// 全屏和沉浸预览没有标题栏，那一行「第几张 / 名称 / 尺寸 / 缩放」就没地方看了。
// 这里给它在画面左上角安排一条信息条，内容和标题栏完全一致，由同一个
// WindowTitlePresentation::build 生成，不另起一套格式。
//
// 和「实况」标记同在左上角，会打架：信息条占最上面一行，实况标记让到它下面，
// 由 badgeTopOffset 给出要让开的高度。
namespace FullscreenInfoBar {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    constexpr bool empty() const { return width <= 0 || height <= 0; }
};

inline constexpr int LOGICAL_MARGIN = 12;
inline constexpr int LOGICAL_HEIGHT = 26;
inline constexpr int LOGICAL_PADDING_X = 10;
inline constexpr int LOGICAL_GAP_BELOW = 6;

constexpr int scaled(int logical, int dpi) {
    return logical * dpi / 96;
}
// 测量和布局都使用物理像素；不能再次除以 DPI。
constexpr int measuredTextWidth(int physicalWidth,int dpi){return physicalWidth+scaled(2,dpi);}

// 信息条贴在画布左上角，宽度由文字宽度决定，最宽不超过画布的四分之三。
// 原来是一半，文件名一长就把末尾的「尺寸 / 倍率」挤成「100...」（维护者 2026-12-01）；
// 现在放宽，仍放不下时由绘制方把文件名中间省略（shortenFileName），序号、尺寸、倍率始终完整。
inline constexpr int MAX_WIDTH_NUM = 3, MAX_WIDTH_DEN = 4;
constexpr int maxTextWidth(int canvasWidth, int dpi) {
    return canvasWidth * MAX_WIDTH_NUM / MAX_WIDTH_DEN - scaled(LOGICAL_PADDING_X, dpi) * 2;
}
constexpr Rect place(int canvasWidth, int canvasHeight, int dpi, int textWidth) {
    const int margin = scaled(LOGICAL_MARGIN, dpi);
    const int height = scaled(LOGICAL_HEIGHT, dpi);
    const int padding = scaled(LOGICAL_PADDING_X, dpi);
    const int maxWidth = canvasWidth * MAX_WIDTH_NUM / MAX_WIDTH_DEN;
    const int width = std::clamp(textWidth + padding * 2, scaled(60, dpi), maxWidth);
    if (canvasWidth < width + margin * 2 || canvasHeight < height + margin * 2)
        return {};
    return { margin, margin, width, height };
}

// 标题里的文件名只保留 keep 个字符：开头一段 + 「…」 + 末尾一段（含扩展名），其余原样不动。
// keep 不小于名字长度时原样返回；标题里找不到这个名字也原样返回。
inline std::wstring shortenFileName(const std::wstring& title, const std::wstring& name, std::size_t keep) {
    const auto at = name.empty() ? std::wstring::npos : title.find(name);
    if (at == std::wstring::npos || keep >= name.size()) return title;
    const auto dot = name.rfind(L'.');
    const std::size_t extension = dot == std::wstring::npos ? 0 : std::min<std::size_t>(name.size() - dot, 8);
    const std::size_t tail = std::min(name.size(), std::max<std::size_t>(extension + 2, keep / 3));
    const std::size_t head = keep > tail ? keep - tail : 1;
    std::wstring shortName = name.substr(0, std::min(head, name.size())) + L"\u2026" + name.substr(name.size() - std::min(tail, name.size()));
    return title.substr(0, at) + shortName + title.substr(at + name.size());
}

// 显示信息条时，「实况」标记要让开的高度（含间距）。不显示时返回 0。
constexpr int badgeTopOffset(bool infoBarVisible, int dpi) {
    return infoBarVisible ? scaled(LOGICAL_HEIGHT + LOGICAL_GAP_BELOW, dpi) : 0;
}

}
