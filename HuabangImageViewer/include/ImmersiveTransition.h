#pragma once
#include <algorithm>
#include <cmath>
#include "ZoomAnimation.h"

// 沉浸显示打开/关闭动画（Picasa 实测见 docs/沉浸显示对照Picasa-分析-20261129.md）：
//   打开（1.40.0 起）：图片从 85% 轻轻放大到原位，图和压暗背景一起淡入，0.2 秒。
//     原先照 Picasa 从 4% 放大、背景从 0 压暗，在 30~50Hz 屏幕上第一帧是一个没压暗背景的
//     小方块、下一帧就已经很大，维护者看到的是「闪了一帧小图」（录屏证据见反馈跟踪 1.40.0）。
//   关闭：图片向中心缩小（中段最快），背景同时变亮，约 0.19 秒消失。
// 这里只放曲线和矩形算术，不依赖 OpenCV，有单元测试；合成在 main.cpp。
namespace ImmersiveTransition {
    constexpr int OPEN_MS = 200;
    constexpr int CLOSE_MS = 180;
    constexpr double OPEN_START_SCALE = 0.85;   // 不能小到看起来像另一张图：首帧要一眼认出是同一张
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
    // 开场动画每上屏一帧最多推进这么多毫秒（约 30 Hz 一帧）。慢帧只会让动画放得久一点，
    // 不会跳过开头：按墙钟走时，开头几帧一慢，用户只看得到首帧和末帧。
    constexpr double MAX_FRAME_ADVANCE_MS = 34;
    inline double frameAdvance(double wallFrameMs) {
        if (!(wallFrameMs > 0)) return 0;
        return wallFrameMs < MAX_FRAME_ADVANCE_MS ? wallFrameMs : MAX_FRAME_ADVANCE_MS;
    }

    inline double easeOutCubic(double t) { const double u = 1 - t; return 1 - u * u * u; }
    inline double smoothstep(double t) { return t * t * (3 - 2 * t); }

    inline Frame open(double elapsedMs) {
        const double t = progress(elapsedMs, OPEN_MS);
        // 2026-12-01 维护者：时长和 85% 起点不变，曲线换成和缩放同一条「粘性流体」，起步更利落
        const double eased = ZoomAnimation::viscousFluid(t);
        // 图和背景用同一条曲线淡入：任何一帧都不会出现「图已经在、背景还没压暗」的样子。
        return { OPEN_START_SCALE + (1 - OPEN_START_SCALE) * eased, eased, eased, t >= 1 };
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
