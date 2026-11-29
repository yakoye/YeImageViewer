#pragma once
#include <algorithm>

// 关闭时的淡出与「吞点击」时长。
//
// 为什么要吞点击：原先在关闭键上松开就立刻 WM_CLOSE，窗口瞬间消失。用户习惯性双击、
// 或者手抖多点一下，第二下就落到了背后那个最大化窗口的右上角——正好是它的关闭键，
// 于是把别的软件也关了。窗口用的是 DirectComposition 无重定向表面，命中测试按窗口矩形、
// 不看像素透明度，所以画面淡到全透明之后窗口仍然接得住点击：看不见，但第二下被它吞掉。
// 只有鼠标触发的关闭才需要等满系统双击时间；键盘关闭淡完就走，不让人多等。
namespace CloseFadePolicy {
    // 与 ImmersiveTransition::CLOSE_MS 相同：键盘关闭等动画放完就走，不能比动画短。
    constexpr int FADE_MS = 180;
    // 系统双击时间可以被用户调到很长；最多替他挡 900 毫秒，再长就像程序卡住了。
    constexpr int MAX_LINGER_MS = 900;

    // 交换链会排两三帧才上屏：动画时钟走完那一刻，屏幕上还是几十毫秒前的那一帧。
    // 不留这点余量，键盘关闭时动画会在半截被窗口销毁切掉。
    constexpr int PRESENT_SLACK_MS = 60;

    inline int lingerMs(bool triggeredByMouse, int doubleClickMs) {
        if (!triggeredByMouse) return FADE_MS + PRESENT_SLACK_MS;
        return std::clamp(doubleClickMs, FADE_MS + PRESENT_SLACK_MS, MAX_LINGER_MS);
    }

    // 不透明度 1 → 0，先快后慢（ease-out），到 FADE_MS 正好为 0。
    inline double opacity(double elapsedMs) {
        const double t = std::clamp(elapsedMs / FADE_MS, 0.0, 1.0);
        const double eased = 1.0 - (1.0 - t) * (1.0 - t);
        return 1.0 - eased;
    }

    inline bool shouldDestroy(double elapsedMs, int lingerMs) {
        return elapsedMs >= lingerMs;
    }
}
