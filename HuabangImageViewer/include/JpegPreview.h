#pragma once

#include <windows.h>
#include <wincodec.h>
#include <propvarutil.h>
#include <opencv2/core.hpp>
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>
#include "CmykColor.h"

#pragma comment(lib, "windowscodecs.lib")

// 大 JPEG 的「缩小解码」预览（docs/预览缓存设计.md 第一期）。
//
// 为什么需要：Windows 给 JPEG 的缩略图常常只是文件里自带的 EXIF 小图——
// 「支持不好的图片文件\42.jpg」（14173×9448 CMYK）要 1024、2560 都只给 160×107，
// 真图解码的 1 秒多里画面是一张拉糊的小图。JPEG 能在 DCT 阶段直接按 1/2、1/4、1/8 解，
// 省掉大部分反变换和全部的全尺寸转色，几百毫秒就有一张清楚的屏幕级预览。
//
// 只解一帧小图，不改真图那条路；真图照常在后台解完再换上。
namespace JpegPreview {

inline bool isJpegPath(const std::wstring& path) {
    auto ext = std::filesystem::path(path).extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    return ext == L".jpg" || ext == L".jpeg" || ext == L".jpe" || ext == L".jfif";
}

// 只有「系统预览明显不够用、而图又大」时才值得自己解：
// 预览拿不到，或者最长边不到目标的一半；且原图至少 1200 万像素（小图真图本来就快）。
constexpr bool wanted(int thumbLongEdge, long long sourcePixels, int targetEdge) {
    return sourcePixels >= 12'000'000LL && thumbLongEdge * 2 < targetEdge;
}

// 选 1/2、1/4、1/8 里最省的一档：缩完的长边至少有目标的 60%（再小就看得出糊），
// 一档都不够就用 1/2。返回分母（2、4、8）。
constexpr int chooseDenominator(int sourceLongEdge, int targetEdge) {
    for (int d : { 8, 4, 2 })
        if (sourceLongEdge / d * 10 >= targetEdge * 6) return d;
    return 2;
}

struct Result {
    cv::Mat image;          // BGRA，已按 EXIF 方向转正之前的样子（方向交给调用方用 orientation 转）
    int orientation = 1;    // EXIF 方向 1~8
    int sourceWidth = 0;    // 原图存储尺寸（未转方向）
    int sourceHeight = 0;
};

// 调用线程须已初始化 COM。失败返回空 image。
inline Result decode(const std::wstring& path, int targetEdge) {
    Result result;
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) || !factory)
        return result;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICBitmapSourceTransform* transform = nullptr;
    const auto cleanup = [&] {
        if (transform) transform->Release();
        if (frame) frame->Release();
        if (decoder) decoder->Release();
        factory->Release();
    };
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame))) { cleanup(); return result; }

    UINT width = 0, height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height) { cleanup(); return result; }
    result.sourceWidth = static_cast<int>(width);
    result.sourceHeight = static_cast<int>(height);

    // EXIF 方向（tag 274）；读不到按 1
    IWICMetadataQueryReader* reader = nullptr;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&reader)) && reader) {
        PROPVARIANT value; PropVariantInit(&value);
        if (SUCCEEDED(reader->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value)) && value.vt == VT_UI2 &&
            value.uiVal >= 1 && value.uiVal <= 8)
            result.orientation = value.uiVal;
        PropVariantClear(&value);
        reader->Release();
    }

    if (FAILED(frame->QueryInterface(IID_PPV_ARGS(&transform))) || !transform) { cleanup(); return result; }
    const int denominator = chooseDenominator(static_cast<int>(std::max(width, height)), targetEdge);
    UINT w = std::max<UINT>(1, (width + denominator - 1) / denominator), h = std::max<UINT>(1, (height + denominator - 1) / denominator);
    if (FAILED(transform->GetClosestSize(&w, &h)) || !w || !h || w > width || h > height) { cleanup(); return result; }

    WICPixelFormatGUID native{};
    if (FAILED(frame->GetPixelFormat(&native))) { cleanup(); return result; }
    const bool cmyk = IsEqualGUID(native, GUID_WICPixelFormat32bppCMYK) != FALSE;
    WICPixelFormatGUID format = cmyk ? GUID_WICPixelFormat32bppCMYK : GUID_WICPixelFormat32bppBGRA;
    if (FAILED(transform->GetClosestPixelFormat(&format))) { cleanup(); return result; }
    const bool gotCmyk = IsEqualGUID(format, GUID_WICPixelFormat32bppCMYK) != FALSE;
    const bool gotBgra = IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA) != FALSE;
    const bool gotBgr = IsEqualGUID(format, GUID_WICPixelFormat24bppBGR) != FALSE;
    const bool gotGray = IsEqualGUID(format, GUID_WICPixelFormat8bppGray) != FALSE;
    if (!gotCmyk && !gotBgra && !gotBgr && !gotGray) { cleanup(); return result; }
    const UINT channels = gotGray ? 1 : gotBgr ? 3 : 4;
    const UINT stride = w * channels;
    std::vector<uint8_t> pixels(static_cast<size_t>(stride) * h);
    if (FAILED(transform->CopyPixels(nullptr, w, h, &format, WICBitmapTransformRotate0, stride,
        static_cast<UINT>(pixels.size()), pixels.data()))) { cleanup(); return result; }

    cv::Mat image(static_cast<int>(h), static_cast<int>(w), CV_8UC4);
    if (gotCmyk) {
        // CMYK 照真图那条路转色（同一个嵌入 ICC），预览和真图颜色一致
        std::vector<uint8_t> profile;
        IWICColorContext* context = nullptr;
        UINT contexts = 0;
        if (SUCCEEDED(frame->GetColorContexts(0, nullptr, &contexts)) && contexts > 0 &&
            SUCCEEDED(factory->CreateColorContext(&context)) && context) {
            UINT returned = 0, bytes = 0;
            if (SUCCEEDED(frame->GetColorContexts(1, &context, &returned)) && returned > 0 &&
                SUCCEEDED(context->GetProfileBytes(0, nullptr, &bytes)) && bytes > 0 && bytes <= 16 * 1024 * 1024) {
                profile.resize(bytes);
                if (FAILED(context->GetProfileBytes(bytes, profile.data(), &bytes))) profile.clear();
            }
            context->Release();
        }
        if (!CmykColor::convertInto(pixels, w, h, profile, 8, image.data, image.step[0])) { cleanup(); return result; }
    } else {
        for (UINT y = 0; y < h; ++y) {
            const uint8_t* in = pixels.data() + static_cast<size_t>(y) * stride;
            uint8_t* out = image.ptr<uint8_t>(static_cast<int>(y));
            for (UINT x = 0; x < w; ++x, out += 4) {
                if (gotGray) { out[0] = out[1] = out[2] = in[x]; }
                else { out[0] = in[x * channels]; out[1] = in[x * channels + 1]; out[2] = in[x * channels + 2]; }
                out[3] = 255;   // JPEG 没有透明
            }
        }
    }
    cleanup();
    result.image = std::move(image);
    return result;
}

}
