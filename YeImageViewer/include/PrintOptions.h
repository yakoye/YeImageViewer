#pragma once

#include "PrintLayout.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>

// 打印窗口的尺寸模式、自定义比例和纸张方向。独立占用 reserve[376..383]，
// 紧跟在 BackgroundOptions（368..371）之后，不移动 4096 字节 DB 中的任何成员。
// 旋转不存：那是针对这一张图这一次打印的，下次打开打印窗口从 0° 开始。
namespace PrintOptions {
inline constexpr std::size_t BASE = 376, SLOTS = 8;
inline constexpr uint32_t MAGIC = 0x50524E54u, VERSION = 1;
inline constexpr std::size_t FIT_MODE = BASE + 2;
inline constexpr std::size_t PERCENT = BASE + 3;
inline constexpr std::size_t ORIENTATION = BASE + 4;

inline void initialize(uint32_t* storage, std::size_t count) {
    if (!storage || count < BASE + SLOTS) return;
    if (storage[BASE] != MAGIC || storage[BASE + 1] != VERSION) {
        std::fill_n(storage + BASE, SLOTS, 0u);
        storage[BASE] = MAGIC;
        storage[BASE + 1] = VERSION;
        storage[FIT_MODE] = static_cast<uint32_t>(PrintLayout::FitMode::Fit);
        storage[PERCENT] = PrintLayout::DEFAULT_PERCENT;
        storage[ORIENTATION] = static_cast<uint32_t>(PrintLayout::Orientation::Auto);
    }
    if (storage[FIT_MODE] >= static_cast<uint32_t>(PrintLayout::FitMode::Count))
        storage[FIT_MODE] = static_cast<uint32_t>(PrintLayout::FitMode::Fit);
    if (storage[ORIENTATION] >= static_cast<uint32_t>(PrintLayout::Orientation::Count))
        storage[ORIENTATION] = static_cast<uint32_t>(PrintLayout::Orientation::Auto);
    storage[PERCENT] = static_cast<uint32_t>(PrintLayout::clampPercent(
        static_cast<int>(std::min<uint32_t>(storage[PERCENT], 100000u))));
}
}
