#pragma once

#include "ThumbTypes.h"

#include <cstdint>
#include <span>

namespace HuabangThumbnail {
bool decodeThumbnail(std::span<const uint8_t> data, uint32_t maxEdge, ThumbBitmap& out) noexcept;
}
