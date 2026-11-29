#pragma once

// 工具栏悬停提示的出现/消失规则，照 Windows 系统提示（TTDT_INITIAL / RESHOW / AUTOPOP）：
//   悬停 0.5 秒才出现；刚有提示显示过、紧接着移到旁边按钮时 0.1 秒就出现；
//   显示 5 秒自动消失；按下鼠标立即消失，直到离开这个按钮再回来才重新计时。
// 原先只要光标停在按钮上就一直画，不会自己消失，点完按钮也还挂着挡住画面（维护者反馈）。
namespace TooltipPolicy {
    constexpr int SHOW_DELAY_MS = 500;
    constexpr int RESHOW_DELAY_MS = 100;
    constexpr int RESHOW_WINDOW_MS = 600;   // 上一个提示消失后多久之内算「紧接着」
    constexpr int AUTO_HIDE_MS = 5000;
    // 提示文字字号（96 DPI 下的像素），与系统提示的 9 磅 Segoe UI 相同。
    // 原先沿用工具栏缩放倍率那行字的 16 像素再乘工具栏缩放，提示字比按钮还抢眼。
    constexpr int TEXT_SIZE = 12;

    // quickReshow：开始悬停这个按钮时，距上一个提示还显示着不超过 RESHOW_WINDOW_MS。
    inline int delayMs(bool quickReshow) { return quickReshow ? RESHOW_DELAY_MS : SHOW_DELAY_MS; }

    inline bool visible(double hoverMs, bool suppressedByClick, bool quickReshow) {
        if (suppressedByClick || !(hoverMs >= 0)) return false;
        const int delay = delayMs(quickReshow);
        return hoverMs >= delay && hoverMs < delay + AUTO_HIDE_MS;
    }

    inline bool quickReshow(double sinceLastVisibleMs, bool anyShownBefore) {
        return anyShownBefore && sinceLastVisibleMs >= 0 && sinceLastVisibleMs <= RESHOW_WINDOW_MS;
    }
}
