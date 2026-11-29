#pragma once
#include <cstdint>

// 设置页独立使用中性底色，不改变看图背景、信息面板或颜色助手的配色。
namespace SettingPalette {
struct Colors {
    uint32_t FG, FG_DEEP, BG, BG_DEEP, BG_TAG, CHECK, accentText;
    uint32_t scrollTrack, scrollThumb, scrollHover, scrollPressed;
};
inline constexpr Colors Light{
    0xFF505050, 0xFF202020, 0xFFF7F7F7, 0xFFEDEDED, 0xFFD6D6D6,
    0xFF0067C0, 0xFF005A9E, 0xFFE0E0E0, 0xFF777777, 0xFF555555, 0xFF333333
};
inline constexpr Colors Dark{
    0xFFCCCCCC, 0xFFF2F2F2, 0xFF242424, 0xFF1C1C1C, 0xFF424242,
    0xFF0067C0, 0xFF83BEFF, 0xFF343434, 0xFF999999, 0xFFBBBBBB, 0xFFDDDDDD
};
constexpr Colors get(bool dark) { return dark ? Dark : Light; }
}
