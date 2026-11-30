#pragma once

#include <cstddef>
#include <array>
#include <algorithm>

namespace SlideshowPolicy {

inline constexpr int INTERVAL_MS = 3000;
inline constexpr std::array<int,10> INTERVAL_SECONDS{1,2,3,5,10,15,30,60,120,300};
constexpr int intervalMs(int seconds){return std::clamp(seconds,1,300)*1000;}

constexpr bool canPlay(std::size_t imageCount) {
    return imageCount > 1;
}

constexpr bool shouldAdvance(bool playing, std::size_t imageCount, bool intervalElapsed) {
    return playing && canPlay(imageCount) && intervalElapsed;
}

}
