#pragma once
#include <algorithm>
#include <cmath>

// 沉浸显示打开/关闭动画，照 Picasa 实测（docs/沉浸显示对照Picasa-分析-20261129.md）：
//   打开：图片从自身中心放大出来，宽 38 → 1136 约 0.4 秒，先快后慢，背景同时压暗；
//   关闭：图片向中心缩小（中段最快），背景同时变亮，约 0.19 秒消失。
// 这里只放曲线和矩形算术，不依赖 OpenCV，有单元测试；合成在 main.cpp。
namespace ImmersiveTransition {
    constexpr int OPEN_MS = 320;
    constexpr int CLOSE_MS = 180;
    constexpr double OPEN_START_SCALE = 0.04;   // Picasa 首帧 38/1136 ≈ 0.033
    constexpr double CLOSE_END_SCALE = 0.03;    // Picasa 末帧 26/736 ≈ 0.035

    struct Frame {
        double imageScale = 1;
        double imageOpacity = 1;
        double backdropOpacity = 1;
        bool done = true;
    };

    inline double progress(double elapsedMs, int durationMs) {
        if (!std::isfinite(elapsedMs) || durationMs <= 0) return 1;
        return std::clamp(elapsedMs / durationMs, 0.0, 1.0);
    }
    inline double easeOutCubic(double t) { const double u = 1 - t; return 1 - u * u * u; }
    inline double smoothstep(double t) { return t * t * (3 - 2 * t); }

    inline Frame open(double elapsedMs) {
        const double t = progress(elapsedMs, OPEN_MS);
        const double eased = easeOutCubic(t);
        // 照 Picasa：第一帧就是一张不透明的小图，背景在前 1/4 程（约 80 毫秒）里压暗，之后只是图在长大。
        // 先前让图也从透明淡入，结果前 80 毫秒几乎看不见东西，开场像是卡了一下。
        return { OPEN_START_SCALE + (1 - OPEN_START_SCALE) * eased,
                 1.0, easeOutCubic(std::min(1.0, t * 4)), t >= 1 };
    }

    inline Frame close(double elapsedMs) {
        const double t = progress(elapsedMs, CLOSE_MS);
        const double eased = smoothstep(t);
        // 图片缩到最后 40% 的时间才淡掉，看得清它是「缩回去」的；背景一路变亮。
        return { 1 - (1 - CLOSE_END_SCALE) * eased,
                 1 - std::clamp((t - 0.6) / 0.4, 0.0, 1.0), 1 - eased, t >= 1 };
    }

    struct Rect { int x = 0, y = 0, width = 0, height = 0; };

    // 以矩形中心为锚缩放，边长至少 1 像素。
    inline Rect scaledAboutCenter(const Rect& r, double scale) {
        const double cx = r.x + r.width / 2.0, cy = r.y + r.height / 2.0;
        const int w = std::max(1, static_cast<int>(std::lround(r.width * scale)));
        const int h = std::max(1, static_cast<int>(std::lround(r.height * scale)));
        return { static_cast<int>(std::lround(cx - w / 2.0)), static_cast<int>(std::lround(cy - h / 2.0)), w, h };
    }

    // 只有整张图都在画面里、而且四周至少一边露出背景时才做动画：
    // 背景要从图片旁边取样来补图片腾出的位置；放大到超出画面时没有完整的图可缩。
    inline bool canAnimate(const Rect& r, int canvasWidth, int canvasHeight) {
        if (r.width <= 0 || r.height <= 0 || canvasWidth <= 0 || canvasHeight <= 0) return false;
        if (r.x < 0 || r.y < 0 || r.x + r.width > canvasWidth || r.y + r.height > canvasHeight) return false;
        return r.x > 0 || r.y > 0 || r.x + r.width < canvasWidth || r.y + r.height < canvasHeight;
    }
}
