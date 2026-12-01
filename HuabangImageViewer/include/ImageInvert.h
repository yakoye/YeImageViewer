#pragma once
#include <cstdint>

// 「反色显示」（右键菜单 › 观看方式，论坛 126）：只改屏幕上画出来的那块图，不改文件、
// 不影响复制/保存/打印。画布是预乘 alpha 的 BGRA，反色写成 c' = a − c：
// 不透明像素就是 255 − c；半透明像素的颜色分量仍不超过 alpha，预乘关系不被破坏，
// 沉浸显示透出去的部分也不会变成别的颜色。完全透明的像素（a = 0）保持全 0。
namespace ImageInvert {
    inline void invertPremultipliedBgra(uint8_t* pixels, int count) {
        for (int i = 0; i < count; ++i, pixels += 4) {
            const uint8_t alpha = pixels[3];
            pixels[0] = static_cast<uint8_t>(alpha - (pixels[0] < alpha ? pixels[0] : alpha));
            pixels[1] = static_cast<uint8_t>(alpha - (pixels[1] < alpha ? pixels[1] : alpha));
            pixels[2] = static_cast<uint8_t>(alpha - (pixels[2] < alpha ? pixels[2] : alpha));
        }
    }
}
