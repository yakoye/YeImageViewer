#pragma once
#include <cstdint>
#include "SettingsTheme.h"

// 图层与通道侧栏（以及取色放大镜的信息条）的配色。
// 原来单独对齐 Photocraft theme.rs 的 Pro / ProLight 灰阶，和设置窗口、颜色面板、信息面板是两套颜色；
// 统一界面（docs/规范/统一界面设计.md 第二批）后一律取 SettingsTheme 的令牌，只保留这层名字给调用方用。
namespace PsdDockStyle {
constexpr uint32_t background(bool dark){return SettingsTheme::get(dark).card;}   // 卡片底：悬停浅底在上面才看得出
constexpr uint32_t foreground(bool dark){return SettingsTheme::get(dark).text;}
constexpr uint32_t muted(bool dark){return SettingsTheme::get(dark).textMuted;}
constexpr uint32_t accent(bool dark){return SettingsTheme::get(dark).accent;}
constexpr uint32_t separator(bool dark){return SettingsTheme::get(dark).divider;}
constexpr uint32_t field(bool dark){return SettingsTheme::get(dark).control;}
constexpr uint32_t fieldBorder(bool dark){return SettingsTheme::get(dark).controlBorder;}
constexpr uint32_t selected(bool dark){return SettingsTheme::get(dark).navActive;}
constexpr uint32_t hovered(bool dark){return SettingsTheme::get(dark).hover;}
constexpr uint32_t tabStrip(bool dark){return SettingsTheme::get(dark).sidebar;}
}
