#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

// 缩放 / 平移动画（参照 docs/Picasa缩放动画-反汇编分析-20261201.md，自己实现，维护者 2026-12-01 定的参数）：
//
//  1. 「粘性流体」缓动：起步先轻轻一顿，随后指数衰减地落定。0.6 秒的段 200 毫秒就走完九成。
//  2. 可叠加的动画轨道：新动画不打断旧动画，而是追加一段「旧目标 → 新目标」，和没放完的旧段一起求和。
//     动画进行中再滚一格、再点一下，画面不跳、速度也连续——「每帧从当前值重新起一段」做不到这一点。
//  3. 求值时往后多看 20 毫秒，补偿「算好一帧到它上屏」之间的延迟，第一帧就已经动起来。
//  4. 滚轮一格 ×1.15，在对数空间里插值（放大和缩小、大倍率和小倍率手感一致）；
//     0.4 秒内连续滚动时，在「适合窗口」和「100%」两档自动停住，停手再滚才越过去。
//
// 这里只有纯算术，没有 Win32 / OpenCV，单元测试直接测；接线在 main.cpp。
namespace ZoomAnimation {
    constexpr double LOOKAHEAD_SECONDS = 0.020;
    constexpr double WHEEL_SECONDS = 0.6;     // 滚轮（Picasa 1.09 秒，维护者选缩短版）
    constexpr double STEP_SECONDS = 0.4;      // 按钮、快捷键、双击、适合窗口 / 实际大小（Picasa 0.6 秒）
    constexpr double WHEEL_FACTOR = 1.15;     // 一格放大 15%
    constexpr double SNAP_WINDOW_SECONDS = 0.4;

    // 粘性流体曲线，x ∈ [0,1] → [0,1]，两端精确到 0 和 1，单调递增。
    inline double viscousRaw(double x) {
        x *= 8.0;
        if (x < 1.0) return x - (1.0 - std::exp(-x));
        constexpr double start = 0.36787944117144233;   // e^-1
        return start + (1.0 - std::exp(1.0 - x)) * (1.0 - start);
    }
    inline double viscousFluid(double x) {
        if (!(x > 0)) return 0;
        if (x >= 1) return 1;
        static const double norm = 1.0 / viscousRaw(1.0);
        return std::min(1.0, viscousRaw(x) * norm);
    }

    // 一条可叠加的动画轨道。时间单位秒（单调时钟），值可以是倍率的对数、也可以是像素平移。
    class Track {
    public:
        struct Segment { double from, to, start, end; };

        // 终点：所有段放完以后的值
        double target() const { return segments_.empty() ? base_ : segments_.back().to; }
        bool idle() const { return segments_.empty(); }
        // 立即停在某个值上，丢掉所有没放完的段
        void jumpTo(double value) { base_ = value; segments_.clear(); }

        // 追加一段：从当前终点到新目标。不打断正在放的段，两段叠加求和。
        void animateTo(double value, double now, double seconds) {
            if (!(seconds > 0)) { jumpTo(value); return; }
            const double from = target();
            if (value == from) return;
            segments_.push_back({ from, value, now, now + seconds });
        }

        // 此刻的值（已含 20 毫秒前瞻）。纯函数，不改状态。
        double value(double now) const {
            const double t = now + LOOKAHEAD_SECONDS;
            double v = base_;
            for (const auto& s : segments_) {
                const double span = s.end - s.start;
                const double p = span > 0 ? (t - s.start) / span : 1.0;
                v += viscousFluid(p) * (s.to - s.from);
            }
            return v;
        }
        // 所有段都放完了（含前瞻）
        bool finished(double now) const {
            return segments_.empty() || now + LOOKAHEAD_SECONDS >= segments_.back().end;
        }
        // 把放完的段并进基准值，段数不会无限增长
        void prune(double now) {
            const double t = now + LOOKAHEAD_SECONDS;
            while (!segments_.empty() && t >= segments_.front().end) {
                base_ += segments_.front().to - segments_.front().from;
                segments_.erase(segments_.begin());
            }
        }
        std::size_t segmentCount() const { return segments_.size(); }

    private:
        double base_ = 0;
        std::vector<Segment> segments_;
    };

    inline bool nearlyEqual(double a, double b) {
        return std::abs(a - b) <= 1e-9 * std::max(1.0, std::max(std::abs(a), std::abs(b)));
    }

    // 滚轮下一档的倍率。base 是当前目标倍率（动画中继续滚，从目标往上累），notches 为正放大、负缩小，
    // 可以是小数（高精度滚轮一次只报 1/3 格）。rapid：离上一次滚轮缩放不到 0.4 秒。
    //   正停在「适合窗口」或「100%」上、又是连续快滚：这一格吃掉，返回 base；
    //   连续快滚时跨过这两档之一：停在那一档；
    //   结果夹在 [minZoom, maxZoom]。
    inline double nextWheelZoom(double base, double notches, double fit, double oneToOne,
        bool rapid, double minZoom, double maxZoom) {
        if (!(base > 0) || notches == 0) return base;
        if (rapid && (nearlyEqual(base, fit) || nearlyEqual(base, oneToOne))) return base;
        double next = base * std::pow(WHEEL_FACTOR, notches);
        if (rapid) {
            // 往放大方向找第一个被跨过的吸附点，缩小方向同理；两个都跨过时停在离起点近的那个
            const double lo = std::min(base, next), hi = std::max(base, next);
            double snap = 0;
            for (double point : { fit, oneToOne }) {
                if (!(point > lo && point < hi)) continue;
                if (snap == 0 || std::abs(std::log(point / base)) < std::abs(std::log(snap / base))) snap = point;
            }
            if (snap > 0) next = snap;
        }
        return std::clamp(next, minZoom, maxZoom);
    }

    // 以锚点缩放：锚点在图片上的那个像素，缩放到 zoom 时它仍在屏幕上同一个位置。
    // 坐标约定和 main.cpp 一致：图片左上角 = slide + (视口 − 图片显示尺寸) / 2。
    //   anchorX/Y：锚点的屏幕坐标；sourceX/Y：锚点对应的图片像素（以 zoomBase 为 100%）；
    //   返回该缩放下的平移量（未夹取）。
    struct Slide { double x = 0, y = 0; };
    inline Slide anchoredSlide(double anchorX, double anchorY, double sourceX, double sourceY,
        double zoom, double zoomBase, int viewportWidth, int viewportHeight, int imageWidth, int imageHeight) {
        const double scale = zoom / zoomBase;
        const double halfDiffW = (viewportWidth - imageWidth * scale) / 2.0;
        const double halfDiffH = (viewportHeight - imageHeight * scale) / 2.0;
        return { anchorX - halfDiffW - sourceX * scale, anchorY - halfDiffH - sourceY * scale };
    }
}
