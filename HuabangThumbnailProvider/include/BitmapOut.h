#pragma once

#include "ThumbTypes.h"

#include <thumbcache.h>
#include <windows.h>

namespace HuabangThumbnail {
HRESULT createThumbnailBitmap(const ThumbBitmap& source, UINT maxEdge, HBITMAP* bitmap, WTS_ALPHATYPE* alphaType) noexcept;
}
