#pragma once
#include <cstdint>

// 设置窗口的设计令牌（docs/设置界面重构设计.md 第 4 节）。整个窗口只从这里取颜色、字号、间距、圆角，
// 不在绘制代码里写字面量颜色——「所有图标、控件、背景、文字一致」靠的就是只有一个来源。
// 颜色是 0xAARRGGBB（和 jarkUtils::to_cv_scalar 的约定一致）。对比度由单元测试按 WCAG 公式核对。
namespace SettingsTheme {
    struct Colors {
        uint32_t page;          // 右侧内容页底色
        uint32_t sidebar;       // 左栏底色
        uint32_t card;          // 卡片底色
        uint32_t cardBorder;    // 卡片 1px 描边
        uint32_t divider;       // 卡片内行间分隔线、底栏上沿
        uint32_t text;          // 主文字
        uint32_t textMuted;     // 次要文字（说明、计数、占位）
        uint32_t accent;        // 强调色：选中段、开关开、主按钮、聚焦描边、导航指示条
        uint32_t onAccent;      // 强调色上的文字/图形
        uint32_t control;       // 控件底（分段组底、输入框底、键帽底、次按钮底）
        uint32_t controlBorder; // 控件描边（输入框、次按钮、关态开关）
        uint32_t hover;         // 悬停浅底（行、导航、按钮）
        uint32_t pressed;       // 按下加深
        uint32_t navActive;     // 当前分类的底
        uint32_t scrollThumb, scrollHover, scrollPressed;
        uint32_t danger;        // 删除类图标悬停
        uint32_t highlight;     // 搜索跳转后的行高亮底
        uint32_t segmentOn;     // 分段控件选中段的底（浮起的一块，不用强调色大色块）
    };

    inline constexpr Colors Light{
        0xFFF3F3F3, 0xFFEBEBEB, 0xFFFFFFFF, 0xFFE3E3E3, 0xFFEBEBEB,
        0xFF1B1B1B, 0xFF5C5C5C, 0xFF0067C0, 0xFFFFFFFF,
        0xFFF3F3F3, 0xFFC7C7C7, 0xFFF0F0F0, 0xFFE4E4E4, 0xFFDCDCDC,
        0xFF8A8A8A, 0xFF6E6E6E, 0xFF555555,
        0xFFC42B1C, 0xFFDCEBF8,
        0xFFFFFFFF,
    };
    inline constexpr Colors Dark{
        0xFF202020, 0xFF1A1A1A, 0xFF2B2B2B, 0xFF353535, 0xFF383838,
        0xFFF2F2F2, 0xFFAAAAAA, 0xFF4CC2FF, 0xFF000000,
        0xFF333333, 0xFF5A5A5A, 0xFF323232, 0xFF3A3A3A, 0xFF2F2F2F,
        0xFF7A7A7A, 0xFF959595, 0xFFB0B0B0,
        0xFFFF99A4, 0xFF1F3A4D,
        0xFF505050,
    };

    inline constexpr const Colors& get(bool dark) { return dark ? Dark : Light; }

    // 字号（逻辑像素）
    inline constexpr int FONT_TITLE = 20;    // 分类标题（半粗）
    inline constexpr int FONT_BODY = 14;     // 行标签、左栏、按钮、控件文字
    inline constexpr int FONT_SMALL = 12;    // 说明、计数、次要信息
    inline constexpr int FONT_HERO = 22;     // 关于页产品名

    // 圆角
    inline constexpr int RADIUS_CARD = 8;
    inline constexpr int RADIUS_CONTROL = 6;

    // 图标
    inline constexpr int ICON_NAV = 18;
    inline constexpr int ICON_INLINE = 16;
}

// 图上浮层（工具栏、翻页钮、帧控制条、阅读条、悬停提示、Toast、图层按钮 / 提示、实况标记、全屏信息条）的令牌。
// 压在照片上，任何照片上都要看得清：统一 92% 不透明的深色底 + 一圈淡淡的浅描边 + 浅色字
// （docs/规范/统一界面设计.md 第 2 节、第三批）。原来各处各写各的：60%~94% 不等的近黑色、蓝灰描边，
// 实况标记和信息条只有 55%，亮图上字发虚。对比度由单元测试按 WCAG 公式核对（压在纯白图上也 ≥ 4.5:1）。
namespace OverlayTheme {
    inline constexpr uint32_t SURFACE = 0xEB1F1F1Fu;        // 浮层底
    inline constexpr uint32_t SURFACE_HOVER = 0xEF2F4566u;  // 可点浮层悬停（图层按钮、图层提示）
    inline constexpr uint32_t BORDER = 0x33FFFFFFu;         // 1px 浅描边，深色照片上也分得出边
    inline constexpr uint32_t TEXT = 0xFFF2F2F2u;
    inline constexpr uint32_t ACCENT = 0xFF60A5FAu;
    inline constexpr uint32_t SUCCESS = 0xEB103A1Fu;        // 成功类 Toast 的底（绿）
    inline constexpr uint32_t SUCCESS_BORDER = 0x3F4ADE80u;
}
