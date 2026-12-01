#pragma once
#include <algorithm>
#include <cstdint>
#include <climits>
#include <cstring>
#include <span>
#include <vector>
#include <ppl.h>
#include "lcms2.h"

namespace CmykColor {
inline bool adobe(std::span<const uint8_t> bytes) {
    size_t offset = 2;
    while (offset + 1 < bytes.size()) {
        if (bytes[offset++] != 255) return false;
        while (offset < bytes.size() && bytes[offset] == 255) ++offset;
        if (offset == bytes.size()) return false;
        const auto marker = bytes[offset++];
        if (marker == 218 || marker == 217) return false;
        if (marker == 1 || (marker >= 208 && marker <= 215)) continue;
        if (bytes.size() - offset < 2) return false;
        const size_t length = bytes[offset] * 256 + bytes[offset + 1];
        if (length < 2 || length > bytes.size() - offset) return false;
        if (marker == 238 && length >= 14 && std::memcmp(bytes.data() + offset + 2, "Adobe", 5) == 0) return true;
        offset += length;
    }
    return false;
}
inline bool jpeg(std::span<const uint8_t> bytes) {
    if (bytes.size() < 4 || bytes[0] != 255 || bytes[1] != 216) return false;
    size_t offset = 2;
    while (offset + 1 < bytes.size()) {
        if (bytes[offset++] != 255) return false;
        while (offset < bytes.size() && bytes[offset] == 255) ++offset;
        if (offset == bytes.size()) return false;
        const uint8_t marker = bytes[offset++];
        if (marker == 218 || marker == 217) return false;
        if (marker == 1 || (marker >= 208 && marker <= 215)) continue;
        if (bytes.size() - offset < 2) return false;
        const size_t length = bytes[offset] * 256 + bytes[offset + 1];
        if (length < 2 || length > bytes.size() - offset) return false;
        if (marker >= 192 && marker <= 207 && marker != 196 && marker != 200 && marker != 204)
            return length >= 8 && bytes[offset + 7] == 4;
        offset += length;
    }
    return false;
}
// 8 位 CMYK → sRGB 的快路径：先用 lcms 在 33⁴ 个格点上算好（23 个格点时与 lcms 差到 6 级，33 个格点在 2 级内），
// 之后每个像素在 C/M/Y 上做四面体插值、在 K 上做线性插值——和 lcms 内部 Eval4Inputs 的做法一样，
// 只是省掉了它逐像素的格式打包/解包和 16 位中转。
// 42.jpg（14173×9448 CMYK JPEG）上 lcms 逐像素要 1.0 秒（16 线程），换成查表后见 CHANGELOG 里的实测；
// 与 lcms 直接转换的差异由单元测试钉住（每通道最多差 2 级）。
class FastTransform {
public:
    static constexpr int N = 33;
    bool build(cmsHPROFILE source, cmsHPROFILE target) {
        cmsHTRANSFORM t16 = cmsCreateTransform(source, TYPE_CMYK_16, target, TYPE_BGR_16, INTENT_PERCEPTUAL, cmsFLAGS_NOCACHE);
        if (!t16) return false;
        const size_t points = size_t(N) * N * N * N;
        std::vector<uint16_t> grid(points * 4);
        // 格点顺序 K、C、M、Y（Y 最内层），和 lut 的下标一致
        size_t i = 0;
        for (int k = 0; k < N; ++k) for (int c = 0; c < N; ++c) for (int m = 0; m < N; ++m) for (int y = 0; y < N; ++y) {
            const auto v = [](int g) { return uint16_t((g * 65535 + (N - 1) / 2) / (N - 1)); };
            grid[i++] = v(c); grid[i++] = v(m); grid[i++] = v(y); grid[i++] = v(k);
        }
        lut.assign(points * 3, 0);
        // 33⁴ 个格点单线程要两三百毫秒，分块并行（NOCACHE 的变换可多线程共用）
        const size_t chunk = 16384, chunks = (points + chunk - 1) / chunk;
        concurrency::parallel_for(size_t(0), chunks, [&](size_t part) {
            const size_t first = part * chunk, count = std::min(chunk, points - first);
            cmsDoTransform(t16, grid.data() + first * 4, lut.data() + first * 3, static_cast<cmsUInt32Number>(count));
        });
        cmsDeleteTransform(t16);
        for (int value = 0; value < 256; ++value) {
            int pos = (value * (N - 1) * 256 + 127) / 255;
            int index = pos >> 8, fraction = pos & 255;
            if (index >= N - 1) { index = N - 2; fraction = 256; }
            idx[value] = index; frac[value] = fraction;
        }
        return true;
    }
    // in：width 个 CMYK8（0=无墨）；out：width 个 BGRA8，alpha 置 255
    void row(const uint8_t* in, uint8_t* out, size_t width) const {
        constexpr int SY = 3, SM = N * 3, SC = N * N * 3, SK = N * N * N * 3;
        const uint16_t* base = lut.data();
        for (size_t x = 0; x < width; ++x, in += 4, out += 4) {
            const int ci = idx[in[0]], mi = idx[in[1]], yi = idx[in[2]], ki = idx[in[3]];
            const int rx = frac[in[0]], ry = frac[in[1]], rz = frac[in[2]], rk = frac[in[3]];
            const uint16_t* p0 = base + ki * SK + ci * SC + mi * SM + yi * SY;
            int result[3];
            for (int layer = 0; layer < 2; ++layer) {
                const uint16_t* p = p0 + layer * SK;
                // 四面体插值（rx 对 C、ry 对 M、rz 对 Y），六种情形
                int o1, o2, o3; // 三步走过的格点偏移
                int f1, f2, f3; // 对应的权重
                if (rx >= ry) {
                    if (ry >= rz)      { o1 = SC; o2 = SC + SM; o3 = SC + SM + SY; f1 = rx; f2 = ry; f3 = rz; }
                    else if (rx >= rz) { o1 = SC; o2 = SC + SY; o3 = SC + SM + SY; f1 = rx; f2 = rz; f3 = ry; }
                    else               { o1 = SY; o2 = SC + SY; o3 = SC + SM + SY; f1 = rz; f2 = rx; f3 = ry; }
                } else {
                    if (rx >= rz)      { o1 = SM; o2 = SC + SM; o3 = SC + SM + SY; f1 = ry; f2 = rx; f3 = rz; }
                    else if (ry >= rz) { o1 = SM; o2 = SM + SY; o3 = SC + SM + SY; f1 = ry; f2 = rz; f3 = rx; }
                    else               { o1 = SY; o2 = SM + SY; o3 = SC + SM + SY; f1 = rz; f2 = ry; f3 = rx; }
                }
                for (int ch = 0; ch < 3; ++ch) {
                    const int c0 = p[ch], c1 = p[o1 + ch], c2 = p[o2 + ch], c3 = p[o3 + ch];
                    // c0 + (c1-c0)·f1 + (c2-c1)·f2 + (c3-c2)·f3，权重是 0..256
                    const int v = (c0 * 256 + (c1 - c0) * f1 + (c2 - c1) * f2 + (c3 - c2) * f3 + 128) >> 8;
                    if (layer == 0) result[ch] = v;
                    else result[ch] = (result[ch] * (256 - rk) + v * rk + 128) >> 8;
                }
                if (rk == 0) break;
            }
            for (int ch = 0; ch < 3; ++ch) out[ch] = uint8_t((std::clamp(result[ch], 0, 65535) * 255 + 32767) / 65535);
            out[3] = 255;
        }
    }
private:
    std::vector<uint16_t> lut;
    int idx[256]{}, frac[256]{};
};

// 输入是已由解码器统一为「0=无墨」的 CMYK；输出 sRGB/BGRA，不丢 K 通道。
// 准备一次（打开 ICC、建变换或查找表），之后可以按行段多次调用——解码器边解边转时用得上。
// exact=true 时强制逐像素走 lcms（只给单元测试对照用）。
class Converter {
public:
    Converter(std::span<const uint8_t> profile, unsigned bits, size_t width, size_t pixelCount, bool exact = false) : bits_(bits), width_(width) {
        source_ = profile.empty() || profile.size() > 16 * 1024 * 1024 ? nullptr :
            cmsOpenProfileFromMem(profile.data(), static_cast<cmsUInt32Number>(profile.size()));
        target_ = cmsCreate_sRGBProfile();
        const bool cmykSource = source_ && target_ && cmsGetColorSpace(source_) == cmsSigCmykData;
        useFast_ = cmykSource && bits == 8 && !exact && pixelCount >= 1024 * 1024 && fast_.build(source_, target_);
        transform_ = cmykSource && !useFast_ ?
            cmsCreateTransform(source_, bits == 16 ? TYPE_CMYK_16 : TYPE_CMYK_8, target_, TYPE_BGRA_8, INTENT_PERCEPTUAL, cmsFLAGS_NOCACHE) : nullptr;
    }
    ~Converter() { if (transform_) cmsDeleteTransform(transform_); if (source_) cmsCloseProfile(source_); if (target_) cmsCloseProfile(target_); }
    Converter(const Converter&) = delete; Converter& operator=(const Converter&) = delete;
    bool valid() const { return (bits_ == 8 || bits_ == 16) && width_ > 0 && width_ <= UINT32_MAX; }
    // in 指向这一段的第一行（每行 width*4*(bits/8) 字节，紧密排列），out 指向输出的第一行
    void rows(const uint8_t* in, uint8_t* out, size_t outStride, int count) const {
        const size_t inStride = width_ * 4 * (bits_ / 8);
        const auto row = [&](int y) {
            const auto* line = in + static_cast<size_t>(y) * inStride;
            auto* target = out + static_cast<size_t>(y) * outStride;
            if (useFast_) { fast_.row(line, target, width_); return; }
            if (transform_) cmsDoTransform(transform_, line, target, static_cast<cmsUInt32Number>(width_));
            for (size_t x = 0; x < width_; ++x) {
                if (!transform_) {
                    const auto sample = [&](size_t c) {
                        if (bits_ == 8) return int(line[x * 4 + c]);
                        uint16_t value = 0;
                        std::memcpy(&value, line + (x * 4 + c) * 2, 2);
                        return (int(value) + 128) / 257;
                    };
                    target[x * 4] = static_cast<uint8_t>(((255 - sample(2)) * (255 - sample(3)) + 127) / 255);
                    target[x * 4 + 1] = static_cast<uint8_t>(((255 - sample(1)) * (255 - sample(3)) + 127) / 255);
                    target[x * 4 + 2] = static_cast<uint8_t>(((255 - sample(0)) * (255 - sample(3)) + 127) / 255);
                }
                target[x * 4 + 3] = 255;
            }
        };
        if (width_ * static_cast<size_t>(count) > 2 * 1024 * 1024) concurrency::parallel_for(0, count, row);
        else for (int y = 0; y < count; ++y) row(y);
    }
private:
    unsigned bits_; size_t width_;
    cmsHPROFILE source_ = nullptr, target_ = nullptr; cmsHTRANSFORM transform_ = nullptr;
    FastTransform fast_; bool useFast_ = false;
};

inline bool convertInto(std::span<const uint8_t> input, size_t width, size_t height,
    std::span<const uint8_t> profile, unsigned bits, uint8_t* out, size_t outStride, bool exact = false) {
    if ((bits != 8 && bits != 16) || !width || !height || width > SIZE_MAX / height / 4 / (bits / 8) || input.size() != width * height * 4 * (bits / 8) ||
        width > UINT32_MAX || height > INT_MAX || !out || outStride < width * 4) return false;
    Converter converter(profile, bits, width, width * height, exact);
    converter.rows(input.data(), out, outStride, static_cast<int>(height));
    return true;
}

inline std::vector<uint8_t> convert(std::span<const uint8_t> input, size_t width, size_t height,
    std::span<const uint8_t> profile, unsigned bits = 8, bool exact = false) {
    if (!width || !height || width > SIZE_MAX / height / 4) return {};
    std::vector<uint8_t> output(width * height * 4);
    if (!convertInto(input, width, height, profile, bits, output.data(), width * 4, exact)) return {};
    return output;
}
}
