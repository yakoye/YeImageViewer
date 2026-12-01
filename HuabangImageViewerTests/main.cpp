#include "LRU.h"
#include "CmykColor.h"
#include "PsdCompositeDecoder.h"
#include "RawDecodePolicy.h"
#include "PrintAdjustments.h"
#include "RationalText.h"
#include "PrintLayout.h"
#include "SVGPreprocessor.h"
#include "HuabangThumbnailProviderGuids.h"
#include "FileAssociationNaming.h"
#include "MotionPhotoUtils.h"
#include "MonitorPlacement.h"
#include "BackgroundRenderer.h"
#include "BackgroundPolicy.h"
#include "BackgroundOptions.h"
#include "PrintOptions.h"
#include "EscapeBehavior.h"
#include "ConfigFile.h"
#include "ExternalEditorConfig.h"
#include "FramePacingPolicy.h"
#include "HomeScreenLayout.h"
#include "ImageInterpolation.h"
#include "InitialWindowLayout.h"
#include "ImageInfoPresentation.h"
#include "ExifValueFormat.h"
#include "MetadataTextPolicy.h"
#include "ContrastRatio.h"
#include "WindowTitlePresentation.h"
#include "PresentationLayout.h"
#include "OverlayLayout.h"
#include "LoadingBadge.h"
#include "LivePhotoBadge.h"
#include "FullscreenInfoBar.h"
#include "InfoPanelWindow.h"
#include "PsdDockStyle.h"
#include "FileTargetConfig.h"
#include "OperationToast.h"
#include "MotionTiming.h"
#include "AudioClip.h"
#include "JpegQuality.h"
#include "ColorSpaceName.h"
#include "ImageHistogram.h"
#include "DecodeEstimate.h"
#include "ImageViewTransform.h"
#include "RightDragZoom.h"
#include "RotationStore.h"
#include "RenamePolicy.h"
#include "SettingsPage.h"
#include "SettingsTheme.h"
#include "KeyboardPanMotion.h"
#include "UiLanguage.h"
#include "ShortcutConfig.h"
#include "ViewerOptions.h"
#include "ViewingOptions.h"
#include "PanPolicy.h"
#include "KineticPan.h"
#include <limits>
#include "LongImagePolicy.h"
#include "ReadingPolicy.h"
#include "ReadingConfig.h"
#include "ContinuousZoom.h"
#include "ZoomAnimation.h"
#include "ClipboardFile.h"
#include "AnimationControls.h"
#include "ImageResampling.h"
#include "ReadingLayout.h"
#include "TextRenderingPolicy.h"
#include "HintLayout.h"
#include "ImageExport.h"
#include "ColorValue.h"
#include "PsdLayers.h"
#include "CurrentColor.h"
#include "ColorPanelModel.h"
#include "ImageColorPoint.h"
#include "PsdCapability.h"
#include "PsdTreeLayout.h"
#include "ToolbarCommand.h"
#include "WheelInput.h"
#include "SlideshowPolicy.h"
#include "ZoomPolicy.h"
#include "CloseFadePolicy.h"
#include "ImmersiveTransition.h"
#include "ImageInvert.h"
#include "LayerHint.h"
#include "LegacyRegistration.h"
#include "JpegPreview.h"
#include "TooltipPolicy.h"
#include "ZoomEditPolicy.h"
#include "StbImageDecoder.h"
#include "SvgRenderer.h"
#include "SystemFont.h"

#include <windows.h>
#include <dwmapi.h>
#include "NativeWindowTest.h"
#include <objbase.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <thumbcache.h>
#include <psapi.h>
#include "FileAssociationManager.h"

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "psapi.lib")

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <map>
#include <regex>

#include <unordered_set>
namespace {

int failedTests = 0;
int passedTests = 0;

std::vector<uint8_t> readFile(std::string_view path) {
    std::ifstream file(std::string(path), std::ios::binary | std::ios::ate);
    if (!file) {
        return {};
    }

    const auto fileSize = file.tellg();
    if (fileSize <= 0) {
        return {};
    }

    std::vector<uint8_t> buffer(static_cast<size_t>(fileSize));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), fileSize)) {
        return {};
    }
    return buffer;
}

void passOrFail(std::string_view name, bool passed) {
    if (passed) {
        ++passedTests;
        std::cout << "PASS " << name << '\n';
    }
    else {
        ++failedTests;
        std::cerr << "FAIL " << name << '\n';
    }
}

#include "PsdCompositeTests.h"
#include "ImageToolsTests.h"
#include "PsdRecomposeTests.h"
#include "CornerCloseTests.h"
#include "BackgroundWindowTests.h"
#include "PickerCoreTests.h"
#include "ColorLibraryTests.h"
#include "ColorFlowTests.h"
#include "PickerWindowTests.h"
#include "GdiLifecycleProbe.h"

void expectVideoSize(std::string_view name, std::string_view metadata, size_t expected) {
    const size_t actual = MotionPhotoUtils::getVideoSize(metadata);
    if (actual == expected) {
        ++passedTests;
        std::cout << "PASS " << name << '\n';
        return;
    }

    ++failedTests;
    std::cerr << "FAIL " << name << ": expected " << expected << ", got " << actual << '\n';
}

void expectHdrChannelOrder() {
    const std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 2\n";
    std::vector<uint8_t> hdr(header.begin(), header.end());
    hdr.insert(hdr.end(), {
        255, 0, 0, 128, // Red in Radiance RGBE order.
        0, 0, 255, 128  // Blue in Radiance RGBE order.
    });

    const auto image = StbImageDecoder::decode(hdr);
    const std::vector<uint8_t> expected{
        0, 0, 255, 255, // Red in the viewer's BGRA order.
        255, 0, 0, 255  // Blue in the viewer's BGRA order.
    };

    if (image.width == 2 && image.height == 1 && image.bgra == expected) {
        ++passedTests;
        std::cout << "PASS Radiance HDR RGB to BGRA channel order\n";
        return;
    }

    ++failedTests;
    std::cerr << "FAIL Radiance HDR RGB to BGRA channel order\n";
}

void expectRealHdrChannelOrder(std::string_view path) {
    std::ifstream file(std::string(path), std::ios::binary | std::ios::ate);
    if (!file) {
        ++failedTests;
        std::cerr << "FAIL real HDR fixture could not be opened\n";
        return;
    }

    const std::streamsize fileSize = file.tellg();
    if (fileSize <= 0) {
        ++failedTests;
        std::cerr << "FAIL real HDR fixture is empty\n";
        return;
    }

    std::vector<uint8_t> buffer(static_cast<size_t>(fileSize));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), fileSize)) {
        ++failedTests;
        std::cerr << "FAIL real HDR fixture could not be read\n";
        return;
    }

    const auto image = StbImageDecoder::decode(buffer);
    if (image.width != 2560 || image.height != 1600 || image.bgra.size() != 2560ULL * 1600ULL * 4ULL) {
        ++failedTests;
        std::cerr << "FAIL real HDR fixture dimensions or decoded buffer size\n";
        return;
    }

    uint64_t blueSum = 0;
    uint64_t redSum = 0;
    for (size_t i = 0; i < image.bgra.size(); i += 4) {
        blueSum += image.bgra[i];
        redSum += image.bgra[i + 2];
    }

    const uint64_t pixelCount = static_cast<uint64_t>(image.width) * image.height;
    if (redSum > blueSum + pixelCount * 10) {
        ++passedTests;
        std::cout << "PASS real HDR fixture preserves red and blue channels\n";
        return;
    }

    ++failedTests;
    std::cerr << "FAIL real HDR fixture red and blue channels are swapped\n";
}

void expectSvgRerendersAtDisplayResolution(std::string_view path) {
    const auto source = readFile(path);
    const auto renderer = SvgRenderer::create(source);
    if (!renderer) {
        passOrFail("SVG fixture loads for viewport rendering", false);
        return;
    }

    const int nativeWidth = (int)std::lround(renderer->width());
    const int nativeHeight = (int)std::lround(renderer->height());
    const int scale = 4;
    const auto native = renderer->renderToBitmap(nativeWidth, nativeHeight);
    const auto enlarged = renderer->renderToBitmap(nativeWidth * scale, nativeHeight * scale);
    const auto viewport = renderer->renderViewport(
        nativeWidth * scale, nativeHeight * scale,
        { (float)scale, 0.0f, 0.0f, (float)scale, 0.0f, 0.0f });

    bool valid = nativeWidth == 280 && nativeHeight == 288 &&
        !native.empty() && !enlarged.empty() && !viewport.empty() &&
        enlarged.bgra.size() == viewport.bgra.size();
    if (!valid) {
        passOrFail("SVG fixture renders at the requested viewport resolution", false);
        return;
    }

    size_t viewportDifference = 0;
    size_t nearestDifference = 0;
    for (int y = 0; y < enlarged.height; ++y) {
        for (int x = 0; x < enlarged.width; ++x) {
            const size_t highOffset = (static_cast<size_t>(y) * enlarged.width + x) * 4;
            const size_t lowOffset = (static_cast<size_t>(y / scale) * native.width + x / scale) * 4;
            for (int channel = 0; channel < 4; ++channel) {
                viewportDifference += enlarged.bgra[highOffset + channel] != viewport.bgra[highOffset + channel];
                nearestDifference += enlarged.bgra[highOffset + channel] != native.bgra[lowOffset + channel];
            }
        }
    }

    passOrFail("SVG viewport is rerendered instead of enlarging cached pixels",
        viewportDifference < enlarged.bgra.size() / 100 &&
        nearestDifference > enlarged.bgra.size() / 100);
}

void expectBilinearEnlargement() {
    const uint8_t blackAndWhite[]{ 0, 0, 0, 255, 255, 255 };
    const uint32_t gray = ImageInterpolation::sampleBilinearBgra(
        blackAndWhite, 2, 1, 6, 3, 0.5f, 0.0f);
    passOrFail("enlarged raster edges use bilinear gray transitions",
        (gray & 0x00FFFFFFu) == 0x00808080u && (gray >> 24) == 255);

    const uint8_t transparentBlueAndOpaqueRed[]{
        255, 0, 0, 0,
        0, 0, 255, 255
    };
    const uint32_t alphaEdge = ImageInterpolation::sampleBilinearBgra(
        transparentBlueAndOpaqueRed, 2, 1, 8, 4, 0.5f, 0.0f);
    passOrFail("transparent bilinear edges avoid dark or colored fringes",
        (alphaEdge & 0xFFu) == 0 &&
        ((alphaEdge >> 8) & 0xFFu) == 0 &&
        ((alphaEdge >> 16) & 0xFFu) == 255 &&
        ((alphaEdge >> 24) & 0xFFu) == 128);
}

void expectBackgroundRendering() {
    constexpr uint32_t theme = 0xFF202020u;

    passOrFail("transparent canvas leaves actual zero-alpha holes rather than a checkerboard",
        BackgroundRenderer::canvasPixel(BackgroundMode::Transparent, false, 0, 0, theme) == 0 &&
        BackgroundRenderer::canvasPixel(BackgroundMode::Transparent, false, 12, 0, theme) == 0);
    passOrFail("transparent image pixels keep premultiplied alpha for desktop composition",
        BackgroundRenderer::compositeBgra(0x80804020u, BackgroundMode::Transparent,
            false, 0, 0, theme) == 0x80402010u);

    passOrFail("invalid background setting falls back to real transparency",
        BackgroundRenderer::normalizeMode(99) == BackgroundMode::Transparent);
    passOrFail("light checkerboard alternates cells independently from transparency",
        BackgroundRenderer::canvasPixel(BackgroundMode::Checkerboard, false, 0, 0,
            theme, CheckerboardTone::Light) == BackgroundRenderer::GRID_LIGHT &&
        BackgroundRenderer::canvasPixel(BackgroundMode::Checkerboard, false, 12, 0,
            theme, CheckerboardTone::Light) == BackgroundRenderer::GRID_DARK &&
        BackgroundRenderer::GRID_WIDTH == 12 &&
        BackgroundRenderer::GRID_DARK == 0xFFEBEBEBu &&
        BackgroundRenderer::GRID_LIGHT == 0xFFF5F5F5u);
    passOrFail("white and black backgrounds use exact opaque colors",
        BackgroundRenderer::canvasPixel(BackgroundMode::White, false, 0, 0,
            theme) == 0xFFFFFFFFu &&
        BackgroundRenderer::canvasPixel(BackgroundMode::Black, false, 0, 0,
            theme) == 0xFF000000u);
    passOrFail("frosted glass exposes the DWM backdrop when active",
        BackgroundRenderer::canvasPixel(BackgroundMode::FrostedGlass, true, 0, 0,
            theme) == 0x00000000u &&
        BackgroundRenderer::canvasPixel(BackgroundMode::FrostedGlass, false, 0, 0,
            theme) == theme);

    constexpr uint32_t halfTransparentColor = 0x80804020u;
    passOrFail("frosted-glass image pixels are premultiplied for DWM",
        BackgroundRenderer::compositeBgra(halfTransparentColor,
            BackgroundMode::FrostedGlass, true, 0, 0,
            theme) == 0x80402010u);
    passOrFail("semi-transparent pixels blend correctly over white and black",
        BackgroundRenderer::compositeBgra(halfTransparentColor,
            BackgroundMode::White, false, 0, 0,
            theme) == 0xFFBF9F8Fu &&
        BackgroundRenderer::compositeBgra(halfTransparentColor,
            BackgroundMode::Black, false, 0, 0,
            theme) == 0xFF402010u);
    passOrFail("presentation canvas uses the layered alpha surface",
        BackgroundPolicy::usesPerPixelAlphaSurface());
    passOrFail("configured background only changes the image area during presentation",
        BackgroundPolicy::imageAreaMode(BackgroundMode::White) == BackgroundMode::White &&
        BackgroundPolicy::imageAreaMode(BackgroundMode::Black) == BackgroundMode::Black);
    passOrFail("沉浸模式图片外保持透明灰，不随图片白色/透明背景变化",
        BackgroundPolicy::windowCanvasPixel(BackgroundMode::White, true, true, false, 0, 0,
            theme) == 0x99000000u &&
        BackgroundPolicy::windowCanvasPixel(BackgroundMode::Transparent, true, true, false, 0, 0,
            theme) == 0x99000000u);
    passOrFail("immersive canvas falls back to the opaque theme without alpha composition",
        BackgroundPolicy::windowCanvasPixel(BackgroundMode::Transparent, true, false, false, 0, 0,
            theme) == theme);
    passOrFail("窗口模式图片外同样保持透明灰，不随图片白色/黑色背景变化",
        BackgroundPolicy::windowCanvasPixel(BackgroundMode::White, false, true, false, 0, 0,
            theme) == 0x99000000u &&
        BackgroundPolicy::windowCanvasPixel(BackgroundMode::Black, false, true, false, 0, 0,
            theme) == 0x99000000u);
    passOrFail("图片毛玻璃不清除图片外透明灰遮罩",
        BackgroundPolicy::windowCanvasPixel(BackgroundMode::FrostedGlass, false, true, true, 0, 0,
            theme) == 0x99000000u &&
        BackgroundPolicy::windowCanvasPixel(BackgroundMode::FrostedGlass, false, true, false, 0, 0,
            theme) == 0x99000000u);
    passOrFail("frosted-glass choice requests blur in framed and immersive modes",
        BackgroundPolicy::requestsFrostedGlass(false, BackgroundMode::FrostedGlass) &&
        BackgroundPolicy::requestsFrostedGlass(true, BackgroundMode::FrostedGlass) &&
        !BackgroundPolicy::requestsFrostedGlass(false, BackgroundMode::White) &&
        !BackgroundPolicy::requestsFrostedGlass(false, BackgroundMode::Transparent));
    passOrFail("远程会话或兼容探针优先实时模糊，普通桌面保留系统材质",BackgroundPolicy::preferCompatibilityBlur(true,false)&&BackgroundPolicy::preferCompatibilityBlur(false,true)&&BackgroundPolicy::preferCompatibilityBlur(true,true)&&!BackgroundPolicy::preferCompatibilityBlur(false,false));
    passOrFail("checkerboard automatically follows light and dark theme backgrounds",
        BackgroundRenderer::canvasPixel(BackgroundMode::Checkerboard, false, 0, 0,
            0xFFFFFFFF) == BackgroundRenderer::GRID_LIGHT &&
        BackgroundRenderer::canvasPixel(BackgroundMode::Checkerboard, false,
            BackgroundRenderer::GRID_WIDTH, 0, theme) == BackgroundRenderer::DARK_GRID_DARK);
    passOrFail("图片外留白不再逐像素计算棋盘格",
        BackgroundPolicy::usesUniformWindowCanvas(BackgroundMode::White, false) &&
        BackgroundPolicy::usesUniformWindowCanvas(BackgroundMode::Transparent, true) &&
        BackgroundPolicy::usesUniformWindowCanvas(BackgroundMode::Checkerboard, false) &&
        BackgroundPolicy::usesUniformWindowCanvas(BackgroundMode::Checkerboard, true));
    for(uint32_t value=0;value<5;++value)for(bool immersive:{false,true})for(bool blur:{false,true}){
        const auto mode=static_cast<BackgroundMode>(value);
        passOrFail("五种图片背景与图片外留白隔离（两种窗口、两种材质状态）",BackgroundPolicy::imageAreaMode(mode)==mode&&
            BackgroundPolicy::windowCanvasPixel(mode,immersive,true,blur,37,51,theme)==0x99000000u&&
            BackgroundPolicy::windowCanvasPixel(mode,immersive,false,blur,37,51,theme)==theme);
    }
    passOrFail("manual checkerboard tone overrides the active theme",
        BackgroundRenderer::canvasPixel(BackgroundMode::Checkerboard, false, 0, 0, 0xFFFFFFFF,
            CheckerboardTone::Dark) == BackgroundRenderer::DARK_GRID_LIGHT &&
        BackgroundRenderer::canvasPixel(BackgroundMode::Checkerboard, false, 0, 0, theme,
            CheckerboardTone::Light) == BackgroundRenderer::GRID_LIGHT);
    passOrFail("background mode numbers retain old settings compatibility",
        static_cast<int>(BackgroundMode::Transparent) == 0 && static_cast<int>(BackgroundMode::White) == 1 &&
        static_cast<int>(BackgroundMode::Black) == 2 && static_cast<int>(BackgroundMode::FrostedGlass) == 3 &&
        BackgroundRenderer::normalizeMode(4) == BackgroundMode::Checkerboard);
    uint32_t storage[777]{}; storage[367] = 123; storage[372] = 456;
    passOrFail("background settings fit reserved ABI space without overlapping motion options",
        BackgroundOptions::BASE >= KineticOptions::BASE + KineticOptions::SLOTS &&
        BackgroundOptions::BASE + BackgroundOptions::SLOTS <= std::size(storage));
    BackgroundOptions::initialize(storage, std::size(storage));
    passOrFail("old settings initialize automatic checkerboard without touching neighbors",
        BackgroundOptions::tone(storage) == CheckerboardTone::Automatic && storage[367] == 123 && storage[372] == 456);
    storage[BackgroundOptions::TONE] = 2;
    BackgroundOptions::initialize(storage, std::size(storage));
    passOrFail("manual checkerboard tone survives settings reload validation",
        BackgroundOptions::tone(storage) == CheckerboardTone::Dark);
    storage[BackgroundOptions::TONE] = 99;
    BackgroundOptions::initialize(storage, std::size(storage));
    passOrFail("invalid checkerboard tone is normalized to automatic",
        BackgroundOptions::tone(storage) == CheckerboardTone::Automatic);
    for (int alpha = 0; alpha <= 255; ++alpha) {
        const auto color = (uint32_t(alpha) << 24) | 0x804020;
        passOrFail("all alpha levels preserve transparent image edges in premultiplied form",
            BackgroundRenderer::compositeBgra(color, BackgroundMode::Transparent, false, 0, 0, theme) ==
            BackgroundRenderer::premultiplyBgra(color));
    }
}

void expectOverlayLayout() {
    constexpr int width = 800;
    constexpr int height = 600;
    constexpr auto toolbarPrevious = OverlayLayout::toolbarPreviousRect(width, height);
    constexpr auto toolbarPlayPause = OverlayLayout::toolbarPlayPauseRect(width, height);
    constexpr auto toolbarNext = OverlayLayout::toolbarNextRect(width, height);
    constexpr auto toolbar = OverlayLayout::toolbarRect(width, height);
    constexpr auto close = OverlayLayout::presentationCloseRect(width, height);
    constexpr auto zoomIndicator = OverlayLayout::zoomIndicatorRect(width, height);

    const auto hitCenter = [&](OverlayLayout::Rect rect) {
        return OverlayLayout::hitTest(width, height,
            rect.x + rect.width / 2, rect.y + rect.height / 2);
    };
    passOrFail("viewer toolbar is centered with the reference proportions",
        toolbar.width == OverlayLayout::BASE_TOOLBAR_WIDTH &&
        toolbar.height == OverlayLayout::BASE_TOOLBAR_HEIGHT &&
        toolbar.x == (width - toolbar.width) / 2 &&
        toolbar.y + toolbar.height == height - OverlayLayout::BASE_TOOLBAR_BOTTOM_MARGIN &&
        toolbarPrevious.width == OverlayLayout::BASE_BUTTON_SIZE &&
        toolbarNext.width == OverlayLayout::BASE_BUTTON_SIZE);
    // 播放键在工具栏里大致居中即可，不再要求严格对齐窗口中心：右侧比左侧多一个
    // 按钮，想严格居中就得在左边留一块空白，那比偏十几像素难看得多。
    constexpr int playCenterOffset = 265 + OverlayLayout::PAN_INSERT_WIDTH + OverlayLayout::NAV_INSERT_WIDTH + OverlayLayout::BASE_BUTTON_SIZE / 2 +
        OverlayLayout::BASE_TOOLBAR_PADDING;
    passOrFail("previous, slideshow, and next form the centered primary toolbar group",
        std::abs(playCenterOffset - OverlayLayout::BASE_TOOLBAR_WIDTH / 2) <= 24 &&
        toolbarPlayPause.x + toolbarPlayPause.width / 2 > toolbar.x + toolbar.width / 3 &&
        toolbarPlayPause.x + toolbarPlayPause.width / 2 < toolbar.x + toolbar.width * 2 / 3 &&
        toolbarPrevious.x < toolbarPlayPause.x && toolbarPlayPause.x < toolbarNext.x);
    // 新按钮插在「适应窗口」和「实际大小」中间，三者依次排开且不重叠
    constexpr auto fitWindowButton = OverlayLayout::zoomFitRect(width, height);
    constexpr auto fitImageButton = OverlayLayout::fitImageRect(width, height);
    constexpr auto actualSizeButton = OverlayLayout::zoomActualRect(width, height);
    passOrFail("the fit-window, fit-image, and actual-size buttons sit side by side",
        fitWindowButton.x + fitWindowButton.width <= fitImageButton.x &&
        fitImageButton.x + fitImageButton.width <= actualSizeButton.x);

    // 进程是 PerMonitorHighDPIAware，Windows 不做拉伸，所以浮动控件必须自己按 DPI
    // 放大才能保持同样的观感尺寸。此前 scale 只看窗口宽度且封顶 100%。
    constexpr int highDpi = 192;
    constexpr auto toolbarHighDpi = OverlayLayout::toolbarRect(width * 2, height * 2, highDpi);
    constexpr auto closeHighDpi = OverlayLayout::presentationCloseRect(width * 2, height * 2, highDpi);
    constexpr auto zoomIndicatorHighDpi = OverlayLayout::zoomIndicatorRect(width * 2, height * 2, highDpi);
    constexpr auto buttonHighDpi = OverlayLayout::toolbarPreviousRect(width * 2, height * 2, highDpi);
    passOrFail("toolbar, close button, and zoom indicator double their geometry at 192 DPI",
        toolbarHighDpi.width == OverlayLayout::BASE_TOOLBAR_WIDTH * 2 &&
        toolbarHighDpi.height == OverlayLayout::BASE_TOOLBAR_HEIGHT * 2 &&
        buttonHighDpi.width == OverlayLayout::BASE_BUTTON_SIZE * 2 &&
        closeHighDpi.width == OverlayLayout::PRESENTATION_CLOSE_SIZE * 2 &&
        zoomIndicatorHighDpi.height == OverlayLayout::ZOOM_INDICATOR_HEIGHT * 2);
    passOrFail("a narrow high-DPI window still shrinks the toolbar to fit",
        OverlayLayout::toolbarRect(600, 400, highDpi).width <= 600 &&
        OverlayLayout::toolbarRect(600, 400, highDpi).width <
            OverlayLayout::BASE_TOOLBAR_WIDTH * 2);
    passOrFail("the default DPI keeps the existing ninety-six DPI layout untouched",
        OverlayLayout::toolbarRect(width, height, OverlayLayout::BASE_DPI).width == toolbar.width &&
        OverlayLayout::toolbarRect(width, height).width == OverlayLayout::BASE_TOOLBAR_WIDTH &&
        OverlayLayout::presentationCloseRect(width, height).width ==
            OverlayLayout::PRESENTATION_CLOSE_SIZE);
    passOrFail("high-DPI hit testing follows the scaled toolbar geometry",
        OverlayLayout::hitTest(width * 2, height * 2,
            buttonHighDpi.x + buttonHighDpi.width / 2,
            buttonHighDpi.y + buttonHighDpi.height / 2,
            highDpi) == OverlayLayout::Hit::ToolbarPreviousImage);

    // 两侧翻页按钮默认关闭：关着的时候那片区域必须照旧落回原来的命中结果。
    constexpr auto edgePrevious = OverlayLayout::edgePreviousRect(width, height);
    constexpr auto edgeNext = OverlayLayout::edgeNextRect(width, height);
    const auto edgeHit = [&](OverlayLayout::Rect rect, bool enabled) {
        return OverlayLayout::hitTest(width, height,
            rect.x + rect.width / 2, rect.y + rect.height / 2,
            OverlayLayout::BASE_DPI, enabled);
    };
    passOrFail("edge paging buttons are upright rectangles centred on both sides",
        edgePrevious.width == OverlayLayout::BASE_EDGE_ARROW_WIDTH &&
        edgePrevious.height == OverlayLayout::BASE_EDGE_ARROW_HEIGHT &&
        edgePrevious.height > edgePrevious.width &&
        edgePrevious.x == OverlayLayout::BASE_EDGE_ARROW_MARGIN &&
        edgePrevious.y + edgePrevious.height / 2 == height / 2 &&
        edgeNext.x + edgeNext.width == width - OverlayLayout::BASE_EDGE_ARROW_MARGIN &&
        OverlayLayout::edgePreviousRect(width * 2, height * 2, highDpi).width ==
            OverlayLayout::BASE_EDGE_ARROW_WIDTH * 2);

    // 热区比按钮本身大，而且贴着窗口边缘，鼠标扫到边上就能命中。
    constexpr auto edgePreviousHit = OverlayLayout::edgePreviousHitRect(width, height);
    constexpr auto edgeNextHit = OverlayLayout::edgeNextHitRect(width, height);
    passOrFail("edge paging hit areas reach the window edge and exceed the drawn button",
        edgePreviousHit.x == 0 &&
        edgeNextHit.x + edgeNextHit.width == width &&
        edgePreviousHit.width > edgePrevious.width &&
        edgePreviousHit.height > edgePrevious.height &&
        edgePreviousHit.y + edgePreviousHit.height / 2 == height / 2);
    passOrFail("edge paging responds only while the option is enabled",
        edgeHit(edgePrevious, true) == OverlayLayout::Hit::EdgePreviousImage &&
        edgeHit(edgeNext, true) == OverlayLayout::Hit::EdgeNextImage &&
        edgeHit(edgePrevious, false) != OverlayLayout::Hit::EdgePreviousImage &&
        edgeHit(edgeNext, false) != OverlayLayout::Hit::EdgeNextImage);
    passOrFail("viewer toolbar uses a flat rounded surface without square-corner borders",
        OverlayLayout::TOOLBAR_BORDER == 0x00000000u);
    passOrFail("toolbar keeps one clean visual weight for icons and zoom percentage",
        OverlayLayout::BASE_ICON_SIZE == 20 &&
        OverlayLayout::TOOLBAR_TEXT_SIZE == 16 &&
        OverlayLayout::TOOLBAR_TEXT_BOLD_OFFSET == 0 &&
        OverlayLayout::ICON_STROKE_EXPANSION == 0);
    passOrFail("compact plus and minus retain the same 20 pixel visual size as other icons",
        OverlayLayout::toolbarIconSize(width,
            OverlayLayout::settingsRect(width, height)) == OverlayLayout::BASE_ICON_SIZE &&
        OverlayLayout::toolbarIconSize(width,
            OverlayLayout::zoomOutRect(width, height), true) == OverlayLayout::BASE_ICON_SIZE &&
        OverlayLayout::toolbarIconSize(width,
            OverlayLayout::zoomInRect(width, height), true) == OverlayLayout::BASE_ICON_SIZE);
    passOrFail("toolbar hit testing maps every reference action",
        hitCenter(OverlayLayout::toolbarPreviousRect(width, height)) == OverlayLayout::Hit::ToolbarPreviousImage &&
        hitCenter(OverlayLayout::toolbarPlayPauseRect(width, height)) == OverlayLayout::Hit::ToolbarPlayPause &&
        hitCenter(OverlayLayout::toolbarNextRect(width, height)) == OverlayLayout::Hit::ToolbarNextImage &&
        hitCenter(OverlayLayout::rotateLeftRect(width, height)) == OverlayLayout::Hit::RotateLeft &&
        hitCenter(OverlayLayout::rotateRightRect(width, height)) == OverlayLayout::Hit::RotateRight &&
        hitCenter(OverlayLayout::flipHorizontalRect(width, height)) == OverlayLayout::Hit::FlipHorizontal &&
        hitCenter(OverlayLayout::flipVerticalRect(width, height)) == OverlayLayout::Hit::FlipVertical &&
        hitCenter(OverlayLayout::zoomFitRect(width, height)) == OverlayLayout::Hit::ZoomFit &&
        hitCenter(OverlayLayout::fitImageRect(width, height)) == OverlayLayout::Hit::FitImage &&
        hitCenter(OverlayLayout::zoomActualRect(width, height)) == OverlayLayout::Hit::ZoomActual &&
        hitCenter(OverlayLayout::fullscreenRect(width, height)) == OverlayLayout::Hit::Fullscreen &&
        hitCenter(OverlayLayout::settingsRect(width, height)) == OverlayLayout::Hit::Settings &&
        hitCenter(OverlayLayout::zoomOutRect(width, height)) == OverlayLayout::Hit::ZoomOut &&
        hitCenter(OverlayLayout::zoomTextRect(width, height)) == OverlayLayout::Hit::ZoomText &&
        hitCenter(OverlayLayout::zoomInRect(width, height)) == OverlayLayout::Hit::ZoomIn);
    passOrFail("every visible toolbar button routes to its production command",
        ToolbarCommand::resolve(OverlayLayout::Hit::ToolbarPreviousImage) == ToolbarCommand::Command::PreviousImage &&
        ToolbarCommand::resolve(OverlayLayout::Hit::ToolbarPlayPause) == ToolbarCommand::Command::PlayPause &&
        ToolbarCommand::resolve(OverlayLayout::Hit::ToolbarNextImage) == ToolbarCommand::Command::NextImage &&
        ToolbarCommand::resolve(OverlayLayout::Hit::RotateLeft) == ToolbarCommand::Command::RotateLeft &&
        ToolbarCommand::resolve(OverlayLayout::Hit::RotateRight) == ToolbarCommand::Command::RotateRight &&
        ToolbarCommand::resolve(OverlayLayout::Hit::FlipHorizontal) == ToolbarCommand::Command::FlipHorizontal &&
        ToolbarCommand::resolve(OverlayLayout::Hit::FlipVertical) == ToolbarCommand::Command::FlipVertical &&
        ToolbarCommand::resolve(OverlayLayout::Hit::ZoomFit) == ToolbarCommand::Command::ZoomFit &&
        ToolbarCommand::resolve(OverlayLayout::Hit::FitImage) == ToolbarCommand::Command::FitImage &&
        ToolbarCommand::resolve(OverlayLayout::Hit::ZoomActual) == ToolbarCommand::Command::ZoomActual &&
        ToolbarCommand::resolve(OverlayLayout::Hit::Fullscreen) == ToolbarCommand::Command::Fullscreen &&
        ToolbarCommand::resolve(OverlayLayout::Hit::Settings) == ToolbarCommand::Command::Settings &&
        ToolbarCommand::resolve(OverlayLayout::Hit::ZoomOut) == ToolbarCommand::Command::ZoomOut &&
        ToolbarCommand::resolve(OverlayLayout::Hit::ZoomText) == ToolbarCommand::Command::EditZoom &&
        ToolbarCommand::resolve(OverlayLayout::Hit::ZoomIn) == ToolbarCommand::Command::ZoomIn);
    passOrFail("editable zoom percentage has a practical click and text area",
        OverlayLayout::zoomTextRect(width, height).width == 50 &&
        OverlayLayout::zoomTextRect(width, height).x >
            OverlayLayout::zoomOutRect(width, height).x +
            OverlayLayout::zoomOutRect(width, height).width &&
        OverlayLayout::zoomTextRect(width, height).x +
            OverlayLayout::zoomTextRect(width, height).width <
            OverlayLayout::zoomInRect(width, height).x);
    passOrFail("redundant favorite, copy, and delete actions stay out of the primary toolbar",
        !OverlayLayout::showsRedundantFileActions());
    const auto toolbarReveal = OverlayLayout::toolbarRevealRect(width, height);
    passOrFail("toolbar reveal region includes the padded lower strip",
        toolbarReveal.x == std::max(0, toolbar.x - OverlayLayout::BASE_TOOLBAR_REVEAL_SIDE_PADDING) &&
        toolbarReveal.width == std::min(width, toolbar.width + OverlayLayout::BASE_TOOLBAR_REVEAL_SIDE_PADDING * 2) &&
        toolbarReveal.y == toolbar.y - OverlayLayout::BASE_TOOLBAR_REVEAL_TOP_PADDING &&
        toolbarReveal.y + toolbarReveal.height == height &&
        OverlayLayout::hitTest(width, height, toolbarReveal.x + 2,
            toolbarReveal.y + 2) == OverlayLayout::Hit::Toolbar &&
        OverlayLayout::hitTest(width, height, width / 2, height - 2) == OverlayLayout::Hit::Toolbar &&
        OverlayLayout::hitTest(width, height, 5, toolbarReveal.y - 2) == OverlayLayout::Hit::None &&
        OverlayLayout::hitTest(width, height, 40, 250) == OverlayLayout::Hit::None &&
        OverlayLayout::hitTest(width, height, 20, height / 2) == OverlayLayout::Hit::None &&
        OverlayLayout::hitTest(width, height, width - 20, height / 2) == OverlayLayout::Hit::None);
    constexpr auto narrowToolbar = OverlayLayout::toolbarRect(300, 600);
    passOrFail("toolbar scales down without leaving narrow windows",
        narrowToolbar.width <= 284 && narrowToolbar.x >= 0 &&
        narrowToolbar.x + narrowToolbar.width <= 300);
    passOrFail("presentation close button stays in the upper-right corner",
        close.x == 758 && close.y == 0 && close.width == 42 && close.height == 42 &&
        OverlayLayout::hitTest(width, height, 767, 33) == OverlayLayout::Hit::PresentationClose);
    passOrFail("presentation close button does not depend on the optional SVG resource",
        OverlayLayout::shouldDrawPresentationClose(true, false, true) &&
        OverlayLayout::shouldDrawPresentationClose(true, false, false) &&
        OverlayLayout::shouldDrawPresentationClose(false, false, false) &&
        !OverlayLayout::shouldDrawPresentationClose(false, true, true));
    passOrFail("top image information bar is removed from framed and presentation modes",
        !OverlayLayout::usesTopInfoBar());
    passOrFail("zoom percentage indicator stays in the lower-left safe margin",
        zoomIndicator.x == OverlayLayout::ZOOM_INDICATOR_MARGIN &&
        zoomIndicator.y + zoomIndicator.height == height - OverlayLayout::ZOOM_INDICATOR_MARGIN &&
        zoomIndicator.width == OverlayLayout::ZOOM_INDICATOR_WIDTH &&
        zoomIndicator.height == OverlayLayout::ZOOM_INDICATOR_HEIGHT);
}

// 四个缩放/窗口命令的规则。它们以前散在 main.cpp 里，既测不到又容易改漏一处——
// 「适应图片」就曾经只改了窗口没改缩放，窗口放大了画面没跟上，四周露出一圈背景。
void expectZoomCommands() {
    constexpr int64_t base = 10000;   // 与 CurImageParameter::ZOOM_BASE 一致

    // ── 适应窗口：大图缩进窗口 ─────────────────────────────────────────
    // 9000x9000 的图放进 800x600 的窗口，短边说了算：600/9000
    passOrFail("fit-to-window shrinks a large image until the short side fits",
        ZoomPolicy::fitWindowZoom(9000, 9000, 800, 600, base) == 600 * base / 9000 &&
        ZoomPolicy::fitWindowZoom(4000, 1000, 800, 600, base) == 800 * base / 4000);

    // ── 适应窗口：小图不放大 ───────────────────────────────────────────
    // 这是这次改的规矩：把 100x100 撑满 2000 像素宽的窗口只会糊成一片
    passOrFail("fit-to-window never upscales an image smaller than the window",
        ZoomPolicy::fitWindowZoom(100, 100, 2000, 1500, base) == base &&
        ZoomPolicy::fitWindowZoom(799, 599, 800, 600, base) == base &&
        // 正好一样大也是 100%，不多不少
        ZoomPolicy::fitWindowZoom(800, 600, 800, 600, base) == base);

    // 一边比窗口大、另一边比窗口小时仍然要缩，只是以大的那边为准
    passOrFail("fit-to-window still shrinks when only one side overflows",
        ZoomPolicy::fitWindowZoom(4000, 100, 800, 600, base) == 800 * base / 4000);

    // ── 适应窗口：旋转后按旋转的样子算 ─────────────────────────────────
    // 4000x1000 竖过来是 1000x4000，该按高度算
    passOrFail("fit-to-window measures the rotated shape, not the stored one",
        ZoomPolicy::fitWindowZoomRotated(4000, 1000, 0, 800, 600, base) ==
            ZoomPolicy::fitWindowZoom(4000, 1000, 800, 600, base) &&
        ZoomPolicy::fitWindowZoomRotated(4000, 1000, 1, 800, 600, base) ==
            ZoomPolicy::fitWindowZoom(1000, 4000, 800, 600, base) &&
        ZoomPolicy::fitWindowZoomRotated(4000, 1000, 2, 800, 600, base) ==
            ZoomPolicy::fitWindowZoom(4000, 1000, 800, 600, base) &&
        ZoomPolicy::fitWindowZoomRotated(4000, 1000, 3, 800, 600, base) ==
            ZoomPolicy::fitWindowZoom(1000, 4000, 800, 600, base));

    // ── 适应窗口：烂输入不能把程序带崩 ─────────────────────────────────
    // 解码失败、窗口还没就绪时这些值真的会是 0
    passOrFail("fit-to-window falls back to 100% instead of dividing by zero",
        ZoomPolicy::fitWindowZoom(0, 100, 800, 600, base) == base &&
        ZoomPolicy::fitWindowZoom(100, 0, 800, 600, base) == base &&
        ZoomPolicy::fitWindowZoom(100, 100, 0, 600, base) == base &&
        ZoomPolicy::fitWindowZoom(100, 100, 800, 0, base) == base &&
        ZoomPolicy::fitWindowZoom(-1, -1, -1, -1, base) == base);

    // 极端比例也不能算出 0 —— 0 会让画面彻底消失
    passOrFail("fit-to-window never returns a zoom of zero",
        ZoomPolicy::fitWindowZoom(4000000, 10, 800, 600, base) >= 1);

    // ── 适应图片：客户区正好等于图片，四边零留白 ───────────────────────
    // 这是「适应图片」零留白的根据：窗口按 scale 定，缩放也必须是同一个 scale
    {
        const auto small = InitialWindowLayout::calculateFitImage(640, 480, 2560, 1392);
        const bool exactlyImage = small.clientWidth == 640 && small.clientHeight == 480 &&
            std::abs(small.scale - 1.0) < 1e-9;

        const auto huge = InitialWindowLayout::calculateFitImage(9000, 9000, 2560, 1392);
        // 客户区必须等于「图片 × scale」，否则按 scale 设缩放就会和窗口对不上
        const bool matchesScale =
            huge.clientWidth == static_cast<int>(std::lround(9000 * huge.scale)) &&
            huge.clientHeight == static_cast<int>(std::lround(9000 * huge.scale));
        // 不能超出工作区的 90%
        const bool withinWorkArea = huge.clientWidth <= 2560 * 90 / 100 + 1 &&
            huge.clientHeight <= 1392 * 90 / 100 + 1;
        // 正方形图片得到正方形窗口，不是 4:3
        const bool keepsAspect = huge.clientWidth == huge.clientHeight;

        passOrFail("fit-window-to-image sizes the client area to the image itself",
            exactlyImage && matchesScale && withinWorkArea && keepsAspect && huge.scale < 1.0);
    }

    // 极扁的图也要保持比例，别被工作区的宽高比带偏
    {
        const auto wide = InitialWindowLayout::calculateFitImage(8000, 500, 2560, 1392);
        const double sourceAspect = 8000.0 / 500.0;
        const double windowAspect = static_cast<double>(wide.clientWidth) / wide.clientHeight;
        passOrFail("fit-window-to-image keeps the aspect ratio of a very wide image",
            std::abs(sourceAspect - windowAspect) / sourceAspect < 0.02);
    }

    // ── 预览：缩略图要画在真图将要占据的那个矩形里 ─────────────────────
    // 系统给 SVG 的缩略图是 995x1024，而 SVG 自己是 280x288，尺寸毫无关系。
    // 不折算的话，换成真图的那一刻画面会突然缩小三倍。
    {
        const int sourceWidth = 9000;
        const int previewWidth = 1024;
        const int64_t zoomForSource = ZoomPolicy::fitWindowZoom(9000, 9000, 750, 750, base);
        const int64_t zoomForPreview =
            ZoomPolicy::previewZoom(zoomForSource, sourceWidth, previewWidth);

        // 两者画出来的宽度必须一致（允许一个像素的取整误差）
        const double sourceOnScreen = sourceWidth * static_cast<double>(zoomForSource) / base;
        const double previewOnScreen = previewWidth * static_cast<double>(zoomForPreview) / base;
        passOrFail("a preview thumbnail is drawn in the rectangle the real image will occupy",
            std::abs(sourceOnScreen - previewOnScreen) <= 1.0);
    }

    // 缩略图比真图大（SVG 那种）同样要成立
    {
        const int64_t zoomForSource = ZoomPolicy::fitWindowZoom(280, 288, 750, 750, base);
        const int64_t zoomForPreview = ZoomPolicy::previewZoom(zoomForSource, 280, 995);
        const double sourceOnScreen = 280 * static_cast<double>(zoomForSource) / base;
        const double previewOnScreen = 995 * static_cast<double>(zoomForPreview) / base;
        passOrFail("the same holds when the thumbnail is larger than the real image",
            std::abs(sourceOnScreen - previewOnScreen) <= 1.0);
    }

    passOrFail("preview folding leaves a normal image untouched",
        ZoomPolicy::previewZoom(1234, 0, 100) == 1234 &&
        ZoomPolicy::previewZoom(1234, 100, 0) == 1234 &&
        ZoomPolicy::previewZoom(1234, 500, 500) == 1234);

    // ── 报给用户的百分比：预览期间要按真图口径 ─────────────────────────
    // 否则标题上会先显示 73% 再跳到 8%，而画面其实一动没动
    {
        const int64_t zoomForSource = ZoomPolicy::fitWindowZoom(9000, 9000, 750, 750, base);
        const double previewToSource = 9000.0 / 1024.0;
        const int64_t zoomForPreview = ZoomPolicy::previewZoom(zoomForSource, 9000, 1024);
        passOrFail("the reported percentage stays the same across the preview-to-real swap",
            ZoomPolicy::reportedPercent(zoomForPreview, previewToSource, base) ==
            ZoomPolicy::reportedPercent(zoomForSource, 1.0, base));
    }

    passOrFail("the reported percentage is unchanged when there is no preview",
        ZoomPolicy::reportedPercent(base, 1.0, base) == 100 &&
        ZoomPolicy::reportedPercent(base / 2, 1.0, base) == 50 &&
        // 折算系数非法时按原值报，不能报出 0 或负数
        ZoomPolicy::reportedPercent(base, 0.0, base) == 100 &&
        ZoomPolicy::reportedPercent(base, -1.0, base) == 100);

    // ── 实际大小：永远是 100%，与窗口无关 ──────────────────────────────
    // 这条没有专门的函数，用显示百分比把契约钉住：ZOOM_BASE 就是 100%
    passOrFail("actual size means exactly one hundred percent",
        ZoomPolicy::displayPercent(base, base) == 100);
}

void expectTooltipPolicy() {
    using namespace TooltipPolicy;
    passOrFail("toolbar tooltip waits half a second before appearing",
        !visible(0, false, false) && !visible(SHOW_DELAY_MS - 1, false, false) && visible(SHOW_DELAY_MS, false, false));
    passOrFail("toolbar tooltip hides by itself after five seconds instead of staying forever",
        visible(SHOW_DELAY_MS + AUTO_HIDE_MS - 1, false, false) && !visible(SHOW_DELAY_MS + AUTO_HIDE_MS, false, false) &&
        !visible(600000, false, false));
    passOrFail("pressing the button hides its tooltip until the cursor leaves",
        !visible(SHOW_DELAY_MS + 100, true, false) && !visible(SHOW_DELAY_MS + 100, true, true));
    passOrFail("moving straight to the next button shows its tooltip almost at once",
        visible(RESHOW_DELAY_MS, false, true) && !visible(RESHOW_DELAY_MS - 1, false, true));
    passOrFail("quick reshow only right after another tooltip and never on the very first hover",
        quickReshow(100, true) && !quickReshow(RESHOW_WINDOW_MS + 1, true) && !quickReshow(10, false));
    passOrFail("a broken clock never shows a tooltip", !visible(std::numeric_limits<double>::quiet_NaN(), false, false) &&
        !visible(-5, false, false));
    passOrFail("tooltip text matches the 9 pt system tooltip, smaller than the 16 px toolbar text",
        TEXT_SIZE == 12 && HintLayout::scale(TEXT_SIZE, 144) == 18);
}

void expectLayerHint() {
    using namespace LayerHint;
    passOrFail("layer hint starts transparent and fades in", opacity(0) == 0 && opacity(FADE_IN_MS / 2) > 0 && opacity(FADE_IN_MS / 2) < 255);
    passOrFail("layer hint holds at full opacity", opacity(FADE_IN_MS) == 255 && opacity(FADE_IN_MS + HOLD_MS - 1) == 255);
    passOrFail("layer hint fades out and then finishes", opacity(TOTAL_MS - FADE_OUT_MS / 2) < 255 && opacity(TOTAL_MS) == 0 && finished(TOTAL_MS) && !finished(TOTAL_MS - 1));
    passOrFail("hovering pins the hint at full opacity", opacity(hoverElapsed()) == 255);
    passOrFail("layer hint stays faint (surface at most ~55% opaque)", (SURFACE_ARGB >> 24) <= 0x8C);
    const auto r = place(1200, 800, 96, 160);
    passOrFail("layer hint sits in the top-right corner (the layers panel opens on the right)", r.x + r.width == 1200 - LOGICAL_MARGIN && r.y == LOGICAL_MARGIN && r.height == LOGICAL_HEIGHT);
    passOrFail("layer hint is clickable inside and not outside", r.contains(r.x + 1, r.y + 1) && !r.contains(r.x + r.width, r.y));
    const auto scaledRect = place(2400, 1600, 192, 320);
    passOrFail("layer hint scales with DPI", scaledRect.height == LOGICAL_HEIGHT * 2 && scaledRect.x + scaledRect.width == 2400 - LOGICAL_MARGIN * 2);
    passOrFail("layer hint moves below the fullscreen info bar", place(1200, 800, 96, 160, 40).y == LOGICAL_MARGIN + 40);
    const Rect close{ 1200 - 46, 0, 46, 46 };
    const auto moved = place(1200, 800, 96, 160, 0, close);
    passOrFail("layer hint moves left of the immersive close button", !intersects(moved, close) && moved.x + moved.width <= close.x && moved.y == LOGICAL_MARGIN);
    passOrFail("layer hint is dropped when the window is too small", place(150, 40, 96, 160).empty());
}

void expectJpegPreview() {
    using namespace JpegPreview;
    passOrFail("jpeg preview only for big images whose system preview is too small",
        wanted(160, 134'000'000, 2560) && !wanted(2560, 134'000'000, 2560) && !wanted(160, 8'000'000, 2560) && wanted(0, 20'000'000, 1024));
    passOrFail("jpeg preview picks the cheapest scale that still covers 60% of the screen edge",
        chooseDenominator(14173, 2560) == 8 && chooseDenominator(6400, 2560) == 4 && chooseDenominator(6000, 2560) == 2 && chooseDenominator(4000, 2560) == 2 && chooseDenominator(3000, 2560) == 2);
    passOrFail("jpeg preview recognises jpeg extensions case-insensitively",
        isJpegPath(L"C:/a/B.JPG") && isJpegPath(L"x.jpeg") && isJpegPath(L"x.jfif") && !isJpegPath(L"x.png") && !isJpegPath(L"x.jpg.png"));

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // RGB：生成一张 4000x3000 的四色 JPEG，缩小解出来尺寸对、颜色对
    cv::Mat source(3000, 4000, CV_8UC3);
    source(cv::Rect(0, 0, 2000, 1500)).setTo(cv::Scalar(0, 0, 255));
    source(cv::Rect(2000, 0, 2000, 1500)).setTo(cv::Scalar(0, 255, 0));
    source(cv::Rect(0, 1500, 2000, 1500)).setTo(cv::Scalar(255, 0, 0));
    source(cv::Rect(2000, 1500, 2000, 1500)).setTo(cv::Scalar(40, 120, 200));
    std::vector<uchar> encoded;
    cv::imencode(".jpg", source, encoded, { cv::IMWRITE_JPEG_QUALITY, 95 });
    const auto file = std::filesystem::temp_directory_path() / L"huabang-jpeg-preview-test.jpg";
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(encoded.data()), static_cast<std::streamsize>(encoded.size()));
    const auto rgb = decode(file.wstring(), 2560);
    const auto closeTo = [](const cv::Mat& m, int x, int y, int b, int g, int r) {
        const auto& p = m.at<cv::Vec4b>(y, x);
        return std::abs(p[0] - b) <= 12 && std::abs(p[1] - g) <= 12 && std::abs(p[2] - r) <= 12 && p[3] == 255;
    };
    passOrFail("jpeg preview decodes at 1/2 scale with the stored size reported",
        rgb.image.cols == 2000 && rgb.image.rows == 1500 && rgb.sourceWidth == 4000 && rgb.sourceHeight == 3000 && rgb.orientation == 1);
    passOrFail("jpeg preview keeps colours and channel order",
        !rgb.image.empty() && closeTo(rgb.image, 500, 400, 0, 0, 255) && closeTo(rgb.image, 1500, 400, 0, 255, 0) &&
        closeTo(rgb.image, 500, 1100, 255, 0, 0) && closeTo(rgb.image, 1500, 1100, 40, 120, 200));
    std::filesystem::remove(file);

    // CMYK：四个象限分别是纯 C、纯 M、纯 Y、纯 K（无 ICC，走公式换算），缩小解出来是青、品红、黄、黑
    const auto cmyk = decode(L"test/image-tools/cmyk-quadrants.jpg", 256);
    const auto px = [&](int x, int y) { return cmyk.image.at<cv::Vec4b>(y, x); };
    bool colours = !cmyk.image.empty();
    if (colours) {
        const int w = cmyk.image.cols, h = cmyk.image.rows;
        const auto c = px(w / 4, h / 4), m = px(w * 3 / 4, h / 4), y = px(w / 4, h * 3 / 4), k = px(w * 3 / 4, h * 3 / 4);
        colours = c[2] < 40 && c[1] > 215 && c[0] > 215 &&     // 青：R 低
                  m[1] < 40 && m[2] > 215 && m[0] > 215 &&     // 品红：G 低
                  y[0] < 40 && y[1] > 215 && y[2] > 215 &&     // 黄：B 低
                  k[0] < 40 && k[1] < 40 && k[2] < 40;         // 黑
    }
    passOrFail("cmyk jpeg preview converts inks to the right colours", colours && cmyk.image.cols == 256 && cmyk.image.rows == 192);
}

void expectImageInvert() {
    // 「反色显示」（论坛 126）：画布是预乘 alpha 的 BGRA，反色必须写成 a − c。
    uint8_t px[] = { 10, 200, 255, 255,   0, 0, 0, 153,   40, 0, 100, 100,   0, 0, 0, 0 };
    ImageInvert::invertPremultipliedBgra(px, 4);
    passOrFail("invert turns opaque pixels into 255 - c", px[0] == 245 && px[1] == 55 && px[2] == 0 && px[3] == 255);
    passOrFail("invert keeps the translucent immersive backdrop premultiplied (c <= a) and its alpha",
        px[4] == 153 && px[5] == 153 && px[6] == 153 && px[7] == 153);
    passOrFail("invert of a half-transparent pixel stays within its alpha", px[8] == 60 && px[9] == 100 && px[10] == 0 && px[11] == 100);
    passOrFail("fully transparent pixels stay fully transparent", px[12] == 0 && px[13] == 0 && px[14] == 0 && px[15] == 0);
    uint8_t twice[] = { 12, 34, 56, 200 };
    ImageInvert::invertPremultipliedBgra(twice, 1);
    ImageInvert::invertPremultipliedBgra(twice, 1);
    passOrFail("inverting twice restores the original pixel", twice[0] == 12 && twice[1] == 34 && twice[2] == 56 && twice[3] == 200);
}

void expectImmersiveTransition() {
    using namespace ImmersiveTransition;
    const auto first = open(0), mid = open(OPEN_MS / 2.0), last = open(OPEN_MS);
    // 1.40.0 维护者录屏：照 Picasa 从 4% 起步、背景从 0 压暗，首帧是一个没压暗背景的小方块，
    // 看起来像「闪了一帧小图」。现在从 85% 起步，图和背景同一条曲线淡入。
    passOrFail("open animation never starts as a small separate-looking image (>= 85% size)",
        OPEN_START_SCALE >= 0.85 && first.imageScale == OPEN_START_SCALE && !first.done);
    bool together = true;
    for (int ms = 0; ms <= OPEN_MS; ++ms) together = together && open(ms).imageOpacity == open(ms).backdropOpacity;
    passOrFail("open animation fades image and dimmed backdrop in together (no image on an undimmed desktop)",
        together && first.imageOpacity == 0);
    passOrFail("open animation is short and ease-out: most of the fade is done at the halfway point",
        OPEN_MS <= 250 && mid.imageOpacity > 0.8 && mid.imageScale > 0.95 && mid.imageScale < 1);
    passOrFail("open animation ends exactly at the real layout", last.imageScale == 1 &&
        last.imageOpacity == 1 && last.backdropOpacity == 1 && last.done);
    bool grows = true;
    for (int ms = 1; ms <= OPEN_MS; ++ms) grows = grows && open(ms).imageScale >= open(ms - 1).imageScale;
    passOrFail("open animation never shrinks back", grows);
    // 进度按上屏帧推进、每帧有上限：每帧都慢（300 ms）时也要放够约 200/34 ≈ 6 帧，不会只剩首末两帧。
    passOrFail("a slow frame advances the open animation by at most one capped step",
        frameAdvance(300) == MAX_FRAME_ADVANCE_MS && frameAdvance(16.7) == 16.7 &&
        frameAdvance(0) == 0 && frameAdvance(-5) == 0);
    {
        double elapsed = 0; int frames = 0;
        while (!open(elapsed).done && frames < 1000) { elapsed += frameAdvance(300); ++frames; }
        passOrFail("even with every frame slow, the open animation shows at least 5 steps",
            frames >= 5 && open(frameAdvance(300)).imageOpacity < 0.6);
    }

    const auto c0 = close(0), c1 = close(CLOSE_MS * 0.5), c2 = close(CLOSE_MS);
    passOrFail("close animation starts from the current frame unchanged",
        c0.imageScale == 1 && c0.imageOpacity == 1 && c0.backdropOpacity == 1 && !c0.done);
    passOrFail("close animation shrinks toward the centre while the image is still visible",
        c1.imageScale < 0.6 && c1.imageOpacity == 1 && c1.backdropOpacity < 0.6);
    passOrFail("close animation ends fully transparent", c2.imageOpacity == 0 && c2.backdropOpacity == 0 && c2.done);
    passOrFail("keyboard close waits for the whole close animation", CloseFadePolicy::FADE_MS >= CLOSE_MS &&
        CloseFadePolicy::lingerMs(false, 500) >= CLOSE_MS && CloseFadePolicy::lingerMs(true, 10) >= CLOSE_MS);
    passOrFail("a broken clock jumps straight to the end instead of producing NaN geometry",
        open(std::numeric_limits<double>::quiet_NaN()).done && close(-5).imageScale == 1);

    const Rect image{100, 50, 400, 300};
    const auto small = scaledAboutCenter(image, 0.5);
    passOrFail("scaling keeps the image centre in place",
        small.width == 200 && small.height == 150 && small.x == 200 && small.y == 125);
    const auto dot = scaledAboutCenter(image, 0.0);
    passOrFail("scaled image never collapses below one pixel", dot.width == 1 && dot.height == 1);
    passOrFail("an image fully inside with background around it can animate", canAnimate(image, 800, 600));
    passOrFail("a zoomed-in image that overflows the canvas does not animate", !canAnimate({-10, 0, 900, 600}, 800, 600));
    passOrFail("an image exactly covering the canvas has no background to sample and does not animate",
        !canAnimate({0, 0, 800, 600}, 800, 600));
    passOrFail("a panorama touching left and right but with space above still animates", canAnimate({0, 200, 800, 100}, 800, 600));
}

void expectCloseFadePolicy() {
    // 鼠标点关闭：淡出后还要等满系统双击时间，第二下才落在自己身上而不是背后窗口的关闭键上。
    passOrFail("mouse close lingers for the system double-click time",
        CloseFadePolicy::lingerMs(true, 500) == 500);
    passOrFail("keyboard close exits once the fade has reached the screen",
        CloseFadePolicy::lingerMs(false, 500) == CloseFadePolicy::FADE_MS + CloseFadePolicy::PRESENT_SLACK_MS);
    passOrFail("an absurd double-click time is capped so closing never looks hung",
        CloseFadePolicy::lingerMs(true, 5000) == CloseFadePolicy::MAX_LINGER_MS);
    passOrFail("a tiny double-click time still covers the whole fade",
        CloseFadePolicy::lingerMs(true, 10) == CloseFadePolicy::FADE_MS + CloseFadePolicy::PRESENT_SLACK_MS);
    passOrFail("fade starts opaque and ends fully transparent",
        CloseFadePolicy::opacity(0) == 1.0 && CloseFadePolicy::opacity(CloseFadePolicy::FADE_MS) == 0.0 &&
        CloseFadePolicy::opacity(10000) == 0.0);
    bool monotonic = true;
    for (int ms = 1; ms <= CloseFadePolicy::FADE_MS; ++ms)
        monotonic = monotonic && CloseFadePolicy::opacity(ms) <= CloseFadePolicy::opacity(ms - 1);
    passOrFail("fade opacity never brightens again", monotonic);
    passOrFail("the window is not destroyed while it still has to absorb clicks",
        !CloseFadePolicy::shouldDestroy(499, 500) && CloseFadePolicy::shouldDestroy(500, 500));
}

void expectZoomPolicy() {
    {
        // 沉浸留白按 Picasa 实测：1680×950 屏左右各 74（4.4%）、上下各 58（6.1%）
        const auto box = ZoomPolicy::immersiveFitBox(1680, 950);
        passOrFail("immersive fit leaves Picasa-like margins on every side",
            box.width == 1680 - 2 * 76 && box.height == 950 - 2 * 57);
        const auto zoom = ZoomPolicy::fitWindowZoom(3000, 2000, box.width, box.height, 1000);
        passOrFail("a large landscape photo no longer touches the screen edge in immersive view",
            3000 * zoom / 1000 <= box.width && 2000 * zoom / 1000 <= box.height && 2000 * zoom / 1000 >= box.height - 2);
        passOrFail("small images keep their real size inside the immersive margins",
            ZoomPolicy::fitWindowZoom(300, 200, box.width, box.height, 1000) == 1000);
        const auto tiny = ZoomPolicy::immersiveFitBox(10, 10);
        passOrFail("immersive margins never collapse a tiny viewport", tiny.width >= 1 && tiny.height >= 1);
    }
    constexpr int64_t zoomBase = 1 << 16;
    const auto levels = ZoomPolicy::buildLevels(zoomBase);
    const auto actual = std::find(levels.begin(), levels.end(), zoomBase);
    bool downMatches = actual != levels.end();
    bool upMatches = actual != levels.end();
    constexpr std::array expectedDown{
        87, 76, 66, 57, 50, 43, 38, 33, 28, 25, 21, 19, 16,
        14, 12, 11, 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    constexpr std::array expectedUp{
        115, 132, 152, 175, 201, 231, 266, 306, 352, 405, 465,
        535, 615, 708, 813, 936, 1076, 1238, 1423, 1637, 1882, 2162 };
    if (actual != levels.end()) {
        const auto index = static_cast<std::size_t>(std::distance(levels.begin(), actual));
        for (std::size_t offset = 0; offset < expectedDown.size(); ++offset) {
            if (index <= offset) {
                downMatches = false;
                break;
            }
            const int percent = static_cast<int>(std::llround(
                levels[index - offset - 1] * 100.0 / zoomBase));
            downMatches = downMatches && percent == expectedDown[offset];
        }
        for (std::size_t offset = 0; offset < expectedUp.size(); ++offset) {
            if (index + offset + 1 >= levels.size()) {
                upMatches = false;
                break;
            }
            const int percent = static_cast<int>(std::llround(
                levels[index + offset + 1] * 100.0 / zoomBase));
            upMatches = upMatches && std::abs(percent - expectedUp[offset]) <= 2;
        }
    }
    passOrFail("zoom buttons and wheel share the Picasa-style geometric levels",
        downMatches && upMatches &&
        std::llround(levels.front() * 100.0 / zoomBase) == ZoomPolicy::MIN_PERCENT &&
        std::llround(levels.back() * 100.0 / zoomBase) == ZoomPolicy::MAX_PERCENT);
    passOrFail("zoom animation uses monotonic smooth-step timing",
        ZoomPolicy::ANIMATION_DURATION_MS == 220 &&
        ZoomPolicy::easeSmoothStep(0.0) == 0.0 &&
        ZoomPolicy::easeSmoothStep(0.25) < ZoomPolicy::easeSmoothStep(0.5) &&
        ZoomPolicy::easeSmoothStep(0.5) < ZoomPolicy::easeSmoothStep(0.75) &&
        ZoomPolicy::easeSmoothStep(1.0) == 1.0);
    passOrFail("zoom labels round the settled 115 percent target consistently",
        ZoomPolicy::displayPercent(std::llround(zoomBase * 1.15), zoomBase) == 115);
    passOrFail("zoom percentage indicator holds and then fades completely",
        ZoomPolicy::indicatorAlpha(-1) == 0 &&
        ZoomPolicy::indicatorAlpha(0) == 255 &&
        ZoomPolicy::indicatorAlpha(ZoomPolicy::INDICATOR_HOLD_MS) == 255 &&
        ZoomPolicy::indicatorAlpha(ZoomPolicy::INDICATOR_HOLD_MS +
            ZoomPolicy::INDICATOR_FADE_MS / 2) > 0 &&
        ZoomPolicy::indicatorAlpha(ZoomPolicy::INDICATOR_TOTAL_MS) == 0);
    passOrFail("canvas presentation is synchronized to the display refresh",
        FramePacingPolicy::usesDisplaySynchronizedPresent());
}

void expectZoomEditPolicy() {
    std::string text = "98";
    passOrFail("first typed digit replaces the selected zoom percentage",
        ZoomEditPolicy::appendDigit(text, '1', true) && text == "1");
    passOrFail("zoom editor appends digits up to its visible numeric limit",
        ZoomEditPolicy::appendDigit(text, '5', false) &&
        ZoomEditPolicy::appendDigit(text, '0', false) && text == "150");
    passOrFail("zoom editor accepts exact values and clamps supported bounds",
        ZoomEditPolicy::parsePercent("150") == 150 &&
        ZoomEditPolicy::parsePercent("0") == ZoomEditPolicy::MIN_PERCENT &&
        ZoomEditPolicy::parsePercent("99999") == ZoomEditPolicy::MAX_PERCENT);
    passOrFail("zoom editor rejects empty or non-numeric values",
        !ZoomEditPolicy::parsePercent("").has_value() &&
        !ZoomEditPolicy::parsePercent("12x").has_value());
}

void expectSlideshowPolicy() {
    passOrFail("幻灯片按持久化秒数调度且边界受限",SlideshowPolicy::intervalMs(1)==1000&&SlideshowPolicy::intervalMs(15)==15000&&SlideshowPolicy::intervalMs(999)==300000&&SlideshowPolicy::intervalMs(0)==1000);
    passOrFail("slideshow advances every three seconds only with multiple images",
        SlideshowPolicy::INTERVAL_MS == 3000 &&
        !SlideshowPolicy::canPlay(1) && SlideshowPolicy::canPlay(2) &&
        !SlideshowPolicy::shouldAdvance(false, 3, true) &&
        !SlideshowPolicy::shouldAdvance(true, 1, true) &&
        !SlideshowPolicy::shouldAdvance(true, 3, false) &&
        SlideshowPolicy::shouldAdvance(true, 3, true));
}

// 按 libjpeg 的公式造一张量化表，用来验证反推是否自洽
static JpegQuality::Table makeLibjpegTable(int quality, int id = 0) {
    const int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    JpegQuality::Table table;
    table.id = id;
    const auto& standard = id == 0 ?
        JpegQuality::STANDARD_LUMINANCE : JpegQuality::STANDARD_CHROMINANCE;
    for (int i = 0; i < 64; ++i)
        table.values[i] = std::clamp((standard[i] * scale + 50) / 100, 1, 255);
    return table;
}

void expectJpegQuality() {
    // 自洽：按 libjpeg 公式造表，再反推应当回到原质量（取整误差 ±1）
    bool roundTrip = true;
    for (int q : { 20, 30, 40, 50, 60, 70, 75, 80, 85, 90, 95 }) {
        const auto table = makeLibjpegTable(q);
        const auto scale = JpegQuality::estimateScale(table, JpegQuality::STANDARD_LUMINANCE);
        if (!scale) { roundTrip = false; break; }
        if (std::abs(JpegQuality::scaleToQuality(*scale) - q) > 1) { roundTrip = false; break; }
    }
    passOrFail("jpeg quality round-trips through libjpeg's table scaling", roundTrip);

    // 质量 100 时整张表被夹成全 1，这种情况精确判定而不走反推
    passOrFail("jpeg quality reports 100 for an all-ones table",
        JpegQuality::isAllOnes(makeLibjpegTable(100)) &&
        !JpegQuality::isAllOnes(makeLibjpegTable(90)));

    // 有效项太少就不给结论，不能硬编一个数
    JpegQuality::Table saturated;
    saturated.values.fill(255);
    passOrFail("jpeg quality declines to guess when the table is saturated",
        !JpegQuality::estimateScale(saturated, JpegQuality::STANDARD_LUMINANCE).has_value());

    // 不是 JPEG 就没有量化表
    const std::array<uint8_t, 8> png{ 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };
    passOrFail("jpeg quality returns nothing for non-JPEG data",
        !JpegQuality::estimate(png).has_value() &&
        JpegQuality::parseTables(png).empty());

    // 真实 JPEG 的标记扫描：造一个只含 SOI + DQT + SOS 的最小文件
    std::vector<uint8_t> minimal{ 0xFF, 0xD8, 0xFF, 0xDB, 0x00, 0x43, 0x00 };
    const auto table = makeLibjpegTable(85);
    for (int i = 0; i < 64; ++i)
        minimal.push_back(static_cast<uint8_t>(table.values[i]));
    minimal.insert(minimal.end(), { 0xFF, 0xDA, 0x00, 0x02 });
    const auto parsed = JpegQuality::parseTables(minimal);
    const auto estimated = JpegQuality::estimate(minimal);
    passOrFail("jpeg quality reads the quantization table out of a DQT segment",
        parsed.size() == 1 && parsed[0].id == 0 && !parsed[0].sixteenBit &&
        estimated.has_value() && std::abs(*estimated - 85) <= 1);
}

void expectColorSpaceName() {
    // EXIF ColorSpace 的三种取值
    passOrFail("color space maps the EXIF ColorSpace values",
        ColorSpaceName::fromExifColorSpace("1") == "sRGB" &&
        ColorSpaceName::fromExifColorSpace("2") == "Adobe RGB" &&
        // 65535 是「未校准」，等于没说，不能把它当成一个色彩空间显示出来
        ColorSpaceName::fromExifColorSpace("65535").empty());

    // ICC v2 的 desc 标签：128 字节头 + 标签数 + 一条 12 字节标签项 + textDescriptionType
    const char* name = "Adobe RGB (1998)";
    const uint32_t asciiCount = 17;   // 含结尾 0
    std::vector<uint8_t> icc(128, 0);
    const auto pushBE32 = [](std::vector<uint8_t>& out, uint32_t v) {
        out.push_back(static_cast<uint8_t>(v >> 24));
        out.push_back(static_cast<uint8_t>(v >> 16));
        out.push_back(static_cast<uint8_t>(v >> 8));
        out.push_back(static_cast<uint8_t>(v));
        };
    pushBE32(icc, 1);              // 标签数
    pushBE32(icc, 0x64657363u);    // 'desc'
    const uint32_t dataOffset = 144;
    pushBE32(icc, dataOffset);
    pushBE32(icc, 12 + asciiCount);
    icc.resize(dataOffset, 0);
    pushBE32(icc, 0x64657363u);    // type 'desc'
    pushBE32(icc, 0);              // reserved
    pushBE32(icc, asciiCount);
    for (const char* p = name; *p; ++p)
        icc.push_back(static_cast<uint8_t>(*p));
    icc.push_back(0);
    // 头部的声明长度必须与实际一致，否则解析会拒绝跳偏移
    icc[0] = static_cast<uint8_t>(icc.size() >> 24);
    icc[1] = static_cast<uint8_t>(icc.size() >> 16);
    icc[2] = static_cast<uint8_t>(icc.size() >> 8);
    icc[3] = static_cast<uint8_t>(icc.size());

    passOrFail("color space reads the description out of an ICC v2 profile",
        ColorSpaceName::fromIccProfile(icc) == "Adobe RGB (1998)");

    // ICC 优先于 EXIF：相机导出 Adobe RGB 时 EXIF 常写 65535，只看 EXIF 会显示不出来
    passOrFail("color space prefers the ICC description over EXIF",
        ColorSpaceName::resolve(icc, "65535") == "Adobe RGB (1998)" &&
        ColorSpaceName::resolve({}, "1") == "sRGB");

    // InteropIndex 是 Adobe RGB 的另一处线索
    passOrFail("color space falls back to the EXIF interoperability index",
        ColorSpaceName::resolve({}, "65535", "R03") == "Adobe RGB" &&
        ColorSpaceName::resolve({}, "65535", "R98") == "sRGB");

    // 什么线索都没有时返回空——不猜
    passOrFail("color space stays empty when nothing identifies it",
        ColorSpaceName::resolve({}, "").empty() &&
        ColorSpaceName::fromIccProfile({}).empty());

    // 截断的 ICC 不能让解析越界或吐出乱码
    std::vector<uint8_t> truncated(icc.begin(), icc.begin() + 140);
    passOrFail("color space survives a truncated ICC profile",
        ColorSpaceName::fromIccProfile(truncated).empty());
}

void expectImageHistogram() {
    // 抽样步长：小图全取，大图按目标采样数收敛
    passOrFail("histogram samples every pixel only while the image is small",
        ImageHistogram::sampleStride(100, 100) == 1 && ImageHistogram::sampleStride(500, 500) == 1 &&
        ImageHistogram::sampleStride(9000, 9000) > 1 &&
        static_cast<uint64_t>(9000 / ImageHistogram::sampleStride(9000, 9000)) *
            (9000 / ImageHistogram::sampleStride(9000, 9000)) <= ImageHistogram::TARGET_SAMPLES * 2);

    // BT.601 权重：纯绿的亮度应远高于纯蓝
    passOrFail("histogram weights luminance by BT.601",
        ImageHistogram::lumaOf(0, 255, 0) == 149 && ImageHistogram::lumaOf(0, 0, 255) == 76 &&
        ImageHistogram::lumaOf(255, 0, 0) == 29 && ImageHistogram::lumaOf(255, 255, 255) == 255);

    ImageHistogram::Bins bins;
    ImageHistogram::accumulate(bins, 10, 20, 30);
    ImageHistogram::accumulate(bins, 10, 20, 30);
    ImageHistogram::accumulate(bins, 200, 200, 200);
    passOrFail("histogram counts each sampled pixel once per channel",
        bins.sampled == 3 && bins.blue[10] == 2 && bins.green[20] == 2 &&
        bins.red[30] == 2 && bins.blue[200] == 1);

    // 峰值归一化会被单一色块压平：一个 bin 占绝大多数时，
    // 其余形状必须还能看见，否则直方图等于没显示
    std::array<uint32_t, ImageHistogram::HISTOGRAM_BINS> flooded{};
    flooded[0] = 1'000'000;        // 纯色背景
    flooded[100] = 1000;           // 真正关心的分布
    flooded[101] = 800;
    flooded[102] = 600;
    const auto naive = ImageHistogram::normalize(flooded, 64, 0);   // 不裁离群值
    const auto clipped = ImageHistogram::normalize(flooded, 64, 3); // 裁掉最高 3 个
    passOrFail("histogram clips outlier bins so the rest of the shape stays visible",
        naive[100] == 0 && clipped[100] == 64 && clipped[101] > 0);

    // 全零直方图不能除零
    std::array<uint32_t, ImageHistogram::HISTOGRAM_BINS> zero{};
    const auto zeroed = ImageHistogram::normalize(zero, 64);
    passOrFail("histogram handles an all-zero channel without dividing by zero",
        std::ranges::all_of(zeroed, [](int v) { return v == 0; }));

    // 只有一个 bin 非零时，裁离群值会把峰值裁成 0，必须退回真实峰值
    std::array<uint32_t, ImageHistogram::HISTOGRAM_BINS> single{};
    single[128] = 500;
    const auto singleHeights = ImageHistogram::normalize(single, 64, 3);
    passOrFail("histogram falls back to the real peak when clipping empties it",
        singleHeights[128] == 64);

    // 256 个 bin 摊到窄面板上，细峰不能被漏掉
    std::vector<int> heights(ImageHistogram::HISTOGRAM_BINS, 0);
    heights[200] = 50;
    const auto columns = ImageHistogram::resampleToWidth(heights, 64);
    passOrFail("histogram resampling keeps a narrow peak visible",
        columns.size() == 64 &&
        std::ranges::any_of(columns, [](int v) { return v == 50; }));
    passOrFail("histogram resampling tolerates a zero width",
        ImageHistogram::resampleToWidth(heights, 0).empty());
}

void expectHistogramFromPixels() {
    // 三通道 BGRA：造一张左半纯蓝、右半纯红的图，统计结果应当各占一半
    constexpr int width = 64, height = 32, channels = 4;
    std::vector<uint8_t> buffer(static_cast<std::size_t>(width) * height * channels, 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            auto* p = buffer.data() + (static_cast<std::size_t>(y) * width + x) * channels;
            if (x < width / 2) { p[0] = 255; p[1] = 0; p[2] = 0; }   // 蓝
            else { p[0] = 0; p[1] = 0; p[2] = 255; }                 // 红
            p[3] = 255;
        }
    }
    const auto bins = ImageHistogram::accumulateFrom(width, height, channels,
        [&](int y) { return buffer.data() + static_cast<std::size_t>(y) * width * channels; });

    const uint64_t half = static_cast<uint64_t>(width) * height / 2;
    passOrFail("histogram accumulates a real pixel buffer channel by channel",
        bins.sampled == static_cast<uint64_t>(width) * height &&
        bins.blue[255] == half && bins.blue[0] == half &&
        bins.red[255] == half && bins.red[0] == half &&
        bins.green[0] == static_cast<uint64_t>(width) * height);

    // 单通道灰度：三个通道应填同一个值，亮度等于该值
    std::vector<uint8_t> gray(static_cast<std::size_t>(width) * height, 128);
    const auto grayBins = ImageHistogram::accumulateFrom(width, height, 1,
        [&](int y) { return gray.data() + static_cast<std::size_t>(y) * width; });
    passOrFail("histogram treats a single-channel buffer as gray",
        grayBins.blue[128] == grayBins.sampled &&
        grayBins.green[128] == grayBins.sampled &&
        grayBins.red[128] == grayBins.sampled &&
        grayBins.luma[128] == grayBins.sampled);

    // 空输入与非法通道数不能越界访问
    passOrFail("histogram rejects degenerate buffer descriptions",
        ImageHistogram::accumulateFrom(0, 32, 4, [&](int) { return buffer.data(); }).empty() &&
        ImageHistogram::accumulateFrom(64, 0, 4, [&](int) { return buffer.data(); }).empty() &&
        ImageHistogram::accumulateFrom(64, 32, 0, [&](int) { return buffer.data(); }).empty() &&
        ImageHistogram::accumulateFrom(64, 32, 4,
            [](int) -> const uint8_t* { return nullptr; }).empty());
}

void expectInfoPanelFields() {
    const std::string raw =
        "路径: D:\\photo\\IMG_0001.jpg\n"
        "大小: 4.2 MB\n"
        "分辨率: 6000x4000\n"
        "色彩空间: 65535\n"
        "型号: ILCE-7S\n";

    // 解析好的色彩空间与质量因子应当出现在基本信息里
    const auto model = ImageInfoPresentation::build(raw, UiLanguage::SIMPLIFIED, "RGB · 24bpp",
        "Adobe RGB (1998)", 85);
    const auto hasBasic = [&model](std::string_view label, std::string_view value) {
        return std::ranges::any_of(model.basic, [&](const ImageInfoPresentation::Row& row) {
            return row.label == label && row.value == value;
            });
        };
    passOrFail("info panel shows the resolved color space and quality factor",
        hasBasic("色彩空间", "Adobe RGB (1998)") && hasBasic("质量因子", "约 85"));

    // 同一份 EXIF 换成繁體，标签要跟着换成台湾用词，不能还是简体那套
    const auto traditional = ImageInfoPresentation::build(raw, UiLanguage::TRADITIONAL,
        "RGB · 24bpp", "Adobe RGB (1998)", 85);
    const auto hasTraditional = [&traditional](std::string_view label) {
        return std::ranges::any_of(traditional.basic,
            [&](const ImageInfoPresentation::Row& row) { return row.label == label; });
        };
    passOrFail("the info panel uses Taiwanese wording in traditional Chinese",
        hasTraditional("檔案名稱") && hasTraditional("解析度") &&
        hasTraditional("色彩空間") && hasTraditional("品質因子") &&
        std::ranges::any_of(traditional.details,
            [](const ImageInfoPresentation::Row& row) { return row.label == "相機"; }));

    // EXIF 原始值 65535 不能再作为「色彩空间」重复列一遍——
    // 同一个标签出现两次、其中一个还是看不懂的数字，只会让人犯疑
    passOrFail("info panel drops the raw EXIF color space once it is resolved",
        std::ranges::none_of(model.details, [](const ImageInfoPresentation::Row& row) {
            return row.label == "色彩空间";
            }));

    // 两项都很短，紧凑面板也要能看到
    const auto compact = ImageInfoPresentation::compactRows(model, UiLanguage::SIMPLIFIED);
    passOrFail("info panel surfaces both fields in the compact layout",
        std::ranges::any_of(compact, [](const ImageInfoPresentation::Row& row) {
            return row.label == "色彩空间"; }) &&
        std::ranges::any_of(compact, [](const ImageInfoPresentation::Row& row) {
            return row.label == "质量因子"; }));

    // 估不出质量因子（0）时不能显示「约 0」；色彩空间为空时同理
    const auto bare = ImageInfoPresentation::build(raw, UiLanguage::SIMPLIFIED, "RGB · 24bpp", {}, 0);
    passOrFail("info panel omits the fields when nothing identifies them",
        std::ranges::none_of(bare.basic, [](const ImageInfoPresentation::Row& row) {
            return row.label == "质量因子" || row.label == "色彩空间"; }) &&
        // 这时 EXIF 原始值该照旧出现在照片信息里，不能一起丢掉
        std::ranges::any_of(bare.details, [](const ImageInfoPresentation::Row& row) {
            return row.label == "色彩空间"; }));

    // 英文界面用英文标签
    const auto english = ImageInfoPresentation::build(raw, UiLanguage::ENGLISH, "RGB · 24bpp", "sRGB", 92);
    passOrFail("info panel labels the fields in English when the UI is English",
        std::ranges::any_of(english.basic, [](const ImageInfoPresentation::Row& row) {
            return row.label == "Color space" && row.value == "sRGB"; }) &&
        std::ranges::any_of(english.basic, [](const ImageInfoPresentation::Row& row) {
            return row.label == "Quality" && row.value == "~92"; }));
}

void expectInfoPanelOpacity() {
    using namespace ViewerOptions;

    // 默认档保持加这个选项之前的 alpha，升级后观感不变
    passOrFail("info panel keeps its original alpha on the default level",
        infoPanelAlpha(DEFAULT_INFO_PANEL_OPACITY) == 0xD1u &&
        DEFAULT_INFO_PANEL_OPACITY == InfoPanelOpacity::Strong);

    passOrFail("info panel opacity levels increase monotonically",
        infoPanelAlpha(InfoPanelOpacity::Light) < infoPanelAlpha(InfoPanelOpacity::Medium) &&
        infoPanelAlpha(InfoPanelOpacity::Medium) < infoPanelAlpha(InfoPanelOpacity::Strong) &&
        infoPanelAlpha(InfoPanelOpacity::Strong) < infoPanelAlpha(InfoPanelOpacity::Opaque) &&
        infoPanelAlpha(InfoPanelOpacity::Opaque) == 0xFFu);

    // 只换 alpha，颜色本身不能动
    passOrFail("info panel opacity replaces only the alpha byte",
        withPanelAlpha(0xD10A0E1Au, InfoPanelOpacity::Opaque) == 0xFF0A0E1Au &&
        withPanelAlpha(0xD10A0E1Au, InfoPanelOpacity::Light) == 0x8C0A0E1Au);

    std::array<uint32_t, 1024> storage{};
    reset(storage.data(), storage.size());
    passOrFail("info panel options default after a reset",
        infoPanelOpacity(storage.data()) == DEFAULT_INFO_PANEL_OPACITY &&
        infoHistogramEnabled(storage.data()) == DEFAULT_INFO_HISTOGRAM);

    setInfoPanelOpacity(storage.data(), InfoPanelOpacity::Light);
    setInfoHistogramEnabled(storage.data(), false);
    passOrFail("info panel options round-trip through storage",
        infoPanelOpacity(storage.data()) == InfoPanelOpacity::Light &&
        !infoHistogramEnabled(storage.data()));

    // 越界值回落到默认，不能把野值透出去
    storage[INFO_PANEL_OPACITY_INDEX] = 99u;
    storage[INFO_HISTOGRAM_INDEX] = 7u;
    initialize(storage.data(), storage.size());
    passOrFail("info panel options fall back when storage holds out-of-range values",
        infoPanelOpacity(storage.data()) == DEFAULT_INFO_PANEL_OPACITY &&
        infoHistogramEnabled(storage.data()) == DEFAULT_INFO_HISTOGRAM);

    // 版本 1 的设置文件升级到 2：只补新字段，用户改过的既有配置必须保留
    std::array<uint32_t, 1024> upgraded{};
    reset(upgraded.data(), upgraded.size());
    setOpenMode(upgraded.data(), OpenMode::FitImage);
    setDoubleClickAction(upgraded.data(), DoubleClickAction::None);
    setEdgeArrowsEnabled(upgraded.data(), true);
    upgraded[VERSION_INDEX] = 1u;
    upgraded[INFO_PANEL_OPACITY_INDEX] = 0u;   // 版本 1 里这两格是空的
    upgraded[INFO_HISTOGRAM_INDEX] = 0u;
    initialize(upgraded.data(), upgraded.size());
    passOrFail("info panel options are seeded incrementally without wiping older settings",
        upgraded[VERSION_INDEX] == STORAGE_VERSION &&
        infoPanelOpacity(upgraded.data()) == DEFAULT_INFO_PANEL_OPACITY &&
        infoHistogramEnabled(upgraded.data()) == DEFAULT_INFO_HISTOGRAM &&
        openMode(upgraded.data()) == OpenMode::FitImage &&
        doubleClickAction(upgraded.data()) == DoubleClickAction::None &&
        edgeArrowsEnabled(upgraded.data()));
}

void expectLivePhotoOptions() {
    using namespace ViewerOptions;
    std::array<uint32_t, 1024> storage{};
    reset(storage.data(), storage.size());
    passOrFail("live photo autoplay is muted by default, matching macOS Photos",
        !livePhotoAutoSound(storage.data()) && !DEFAULT_LIVE_PHOTO_SOUND);

    setLivePhotoAutoSound(storage.data(), true);
    passOrFail("live photo autoplay sound round-trips through storage",
        livePhotoAutoSound(storage.data()));

    storage[LIVE_PHOTO_SOUND_INDEX] = 5u;
    initialize(storage.data(), storage.size());
    passOrFail("live photo autoplay sound falls back when storage holds an out-of-range value",
        livePhotoAutoSound(storage.data()) == DEFAULT_LIVE_PHOTO_SOUND);

    // 版本 2 升级到 3：只补新字段。这一格故意放个 1，证明迁移确实写了默认值，
    // 而不是碰巧原本就是 0。用户改过的既有配置必须原样保留。
    std::array<uint32_t, 1024> upgraded{};
    reset(upgraded.data(), upgraded.size());
    setOpenMode(upgraded.data(), OpenMode::FitImage);
    setInfoPanelOpacity(upgraded.data(), InfoPanelOpacity::Light);
    setInfoHistogramEnabled(upgraded.data(), false);
    upgraded[VERSION_INDEX] = 2u;
    upgraded[LIVE_PHOTO_SOUND_INDEX] = 1u;
    initialize(upgraded.data(), upgraded.size());
    passOrFail("version 2 settings survive while new fields are seeded",
        upgraded[VERSION_INDEX] == STORAGE_VERSION && upgraded[INFO_TEXT_ONLY]==0 &&
        livePhotoAutoSound(upgraded.data()) == DEFAULT_LIVE_PHOTO_SOUND &&
        fullscreenInfoBar(upgraded.data()) == DEFAULT_FULLSCREEN_INFO &&
        openMode(upgraded.data()) == OpenMode::FitImage &&
        infoPanelOpacity(upgraded.data()) == InfoPanelOpacity::Light &&
        !infoHistogramEnabled(upgraded.data()));

    // 版本 3 升级到 4：只补全屏信息条这一格，版本 3 之前的配置一律不动。
    // 这一格故意先填 1，证明迁移确实写了默认值，而不是碰巧原本就是 0。
    std::array<uint32_t, 1024> fromVersion3{};
    reset(fromVersion3.data(), fromVersion3.size());
    setLivePhotoAutoSound(fromVersion3.data(), true);
    setDoubleClickAction(fromVersion3.data(), DoubleClickAction::None);
    fromVersion3[VERSION_INDEX] = 3u;
    fromVersion3[FULLSCREEN_INFO_INDEX] = 7u;
    initialize(fromVersion3.data(), fromVersion3.size());
    passOrFail("the fullscreen info bar is seeded without wiping version 3 settings",
        fullscreenInfoBar(fromVersion3.data()) == DEFAULT_FULLSCREEN_INFO &&
        livePhotoAutoSound(fromVersion3.data()) &&
        doubleClickAction(fromVersion3.data()) == DoubleClickAction::None);

    // 新增的两个枚举值必须能存下来：双击「下一张」、打开方式「图片适应窗口」
    std::array<uint32_t, 1024> added{};
    reset(added.data(), added.size());
    setDoubleClickAction(added.data(), DoubleClickAction::NextImage);
    setOpenMode(added.data(), OpenMode::FitImageInWindow);
    initialize(added.data(), added.size());
    passOrFail("double-click next image and fit-in-window open mode round-trip",
        doubleClickAction(added.data()) == DoubleClickAction::NextImage &&
        openMode(added.data()) == OpenMode::FitImageInWindow &&
        !opensImmersive(OpenMode::FitImageInWindow));

    // 已经是版本 3 的文件：用户打开的声音不能被迁移逻辑冲掉
    std::array<uint32_t, 1024> current{};
    reset(current.data(), current.size());
    setLivePhotoAutoSound(current.data(), true);
    initialize(current.data(), current.size());
    passOrFail("a version 3 settings file keeps the user's live photo sound choice",
        livePhotoAutoSound(current.data()));
}

void expectMotionTiming() {
    using namespace MotionTiming;
    passOrFail("frame duration follows the stream frame rate",
        frameMsFromRate(30, 1) == 33 && frameMsFromRate(60, 1) == 17 &&
        frameMsFromRate(30000, 1001) == 33 && frameMsFromRate(24, 1) == 42 &&
        frameMsFromRate(0, 0) == FALLBACK_FRAME_MS && frameMsFromRate(30, 0) == FALLBACK_FRAME_MS);

    passOrFail("30 fps timestamps give per-frame durations that add up to real time",
        durationsFromTimestamps({ 0, 33, 67, 100 }, 33) == std::vector<int>{ 33, 34, 33, 33 });
    passOrFail("60 fps clips are timed at 60 fps instead of the old fixed 33 ms",
        durationsFromTimestamps({ 0, 17, 33, 50 }, 33) == std::vector<int>{ 17, 16, 17, 17 });
    passOrFail("missing timestamps fall back to the stream frame duration",
        durationsFromTimestamps({ 0, NO_TIMESTAMP, 67, 100 }, 33) == std::vector<int>{ 33, 33, 33, 33 });
    passOrFail("backwards or huge timestamp jumps are not trusted",
        durationsFromTimestamps({ 0, 33, 20, 53 }, 30) == std::vector<int>{ 33, 30, 33, 33 } &&
        durationsFromTimestamps({ 0, 5000 }, 40) == std::vector<int>{ 40, 40 });
    passOrFail("degenerate timestamp lists stay well formed",
        durationsFromTimestamps({}, 33).empty() &&
        durationsFromTimestamps({ 7 }, 25) == std::vector<int>{ 25 });

    const std::vector<int> durations{ 33, 34, 33 };
    passOrFail("frame start times accumulate along the timeline",
        frameStartMs(durations, 0) == 0 && frameStartMs(durations, 1) == 33 &&
        frameStartMs(durations, 2) == 67 && frameStartMs(durations, 3) == 100 &&
        totalMs(durations) == 100);
    passOrFail("the timeline picks the frame covering the elapsed time",
        frameIndexAt(durations, -5) == 0 && frameIndexAt(durations, 0) == 0 &&
        frameIndexAt(durations, 32) == 0 && frameIndexAt(durations, 33) == 1 &&
        frameIndexAt(durations, 66) == 1 && frameIndexAt(durations, 67) == 2 &&
        frameIndexAt(durations, 99) == 2);
    passOrFail("the timeline reports the end once all frames have been shown",
        frameIndexAt(durations, 100) == -1 && frameIndexAt({}, 0) == -1);

    // 1 kHz 单声道：一个采样正好 1 ms，偏移量一眼看得出来
    const std::vector<int16_t> ramp{ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    auto late = ramp;
    alignAudio(late, 1000, 1, 3, 100);
    passOrFail("audio that starts after the first frame is padded with silence",
        late.size() == 13 && late[0] == 0 && late[2] == 0 && late[3] == 1 && late[12] == 10);
    auto early = ramp;
    alignAudio(early, 1000, 1, -3, 100);
    passOrFail("audio that starts before the first frame has its head trimmed",
        early.size() == 7 && early.front() == 4 && early.back() == 10);
    auto longer = ramp;
    alignAudio(longer, 1000, 1, 0, 5);
    passOrFail("audio stops together with the last frame",
        longer.size() == 5 && longer.back() == 5);
    std::vector<int16_t> stereo{ 1, -1, 2, -2, 3, -3, 4, -4 };
    alignAudio(stereo, 1000, 2, -1, 100);
    passOrFail("alignment moves whole sample frames so stereo channels stay paired",
        stereo.size() == 6 && stereo[0] == 2 && stereo[1] == -2);
    auto afterEnd = ramp;
    alignAudio(afterEnd, 1000, 1, 100, 100);
    auto implausible = ramp;
    alignAudio(implausible, 1000, 1, -(MAX_AUDIO_LEAD_MS + 1), 100);
    passOrFail("audio that cannot overlap the picture is dropped rather than misplaced",
        afterEnd.empty() && implausible.empty());

    AudioClip clip;
    clip.sampleRate = 48000;
    clip.channels = 2;
    clip.samples.resize(48000 * 2 * 3);
    passOrFail("an audio clip reports its length in milliseconds",
        clip.durationMs() == 3000 && clip.frameCount() == 144000 && !clip.empty() && AudioClip{}.empty());
}

void expectLivePhotoBadge() {
    using namespace LivePhotoBadge;
    passOrFail("the LIVE badge text width follows the loading badge estimate",
        logicalTextWidth(L"实况") == 28 && logicalTextWidth(L"LIVE") == 28 && logicalWidth(28) == 66);

    const Rect image{ 100, 50, 400, 300 };
    const Rect placed = place(image, 800, 600, 96, 28);
    passOrFail("the LIVE badge sits just inside the image's top-left corner",
        placed.x == 112 && placed.y == 62 && placed.width == 66 && placed.height == 24);

    const Rect zoomed = place({ -500, -300, 2000, 1500 }, 800, 600, 96, 28);
    passOrFail("a zoomed-in image keeps the badge at the window's top-left",
        zoomed.x == 12 && zoomed.y == 12);

    const Rect offRight = place({ 790, 590, 400, 300 }, 800, 600, 96, 28);
    passOrFail("the badge is kept inside the window when the image is panned away",
        offRight.x == 800 - 66 - 12 && offRight.y == 600 - 24 - 12);

    const Rect hiDpi = place(image, 1600, 1200, 192, 28);
    passOrFail("the badge scales with DPI",
        hiDpi.width == 132 && hiDpi.height == 48 && hiDpi.x == 124 && hiDpi.y == 74);

    passOrFail("a window too small for the badge draws and hits nothing",
        place(image, 60, 40, 96, 28).empty() && !place(image, 60, 40, 96, 28).contains(0, 0));

    passOrFail("the badge hit area is its own rectangle",
        placed.contains(112, 62) && placed.contains(177, 85) &&
        !placed.contains(178, 62) && !placed.contains(112, 86) && !placed.contains(111, 70));

    // 1.40.0：实况只画圆形图标，优先放在图片外面，不压照片（维护者 2026-11-30）
    const Rect above = placeIcon(image, 800, 600, 96);
    passOrFail("the live icon goes just above the image's top-left corner when there is room",
        above.x == 100 && above.y == 50 - 8 - 28 && above.width == 28 && above.height == 28 && !intersects(above, image));
    const Rect left = placeIcon({ 100, 20, 400, 560 }, 800, 600, 96);
    passOrFail("without room above, the live icon goes left of the image",
        left.x == 100 - 8 - 28 && left.y == 20 && !intersects(left, { 100, 20, 400, 560 }));
    const Rect corner = placeIcon({ 0, 0, 800, 600 }, 800, 600, 96);
    passOrFail("an image filling the window puts the live icon in the window corner",
        corner.x == 12 && corner.y == 12);
    const Rect band{ 0, 0, 800, 40 };
    const Rect belowBar = placeIcon({ 0, 0, 800, 600 }, 800, 600, 96, band);
    passOrFail("the live icon never overlaps the fullscreen info bar",
        !intersects(belowBar, band) && belowBar.x == 12 && belowBar.y == 48);
    const Rect aboveBlocked = placeIcon({ 100, 60, 400, 300 }, 800, 600, 96, band);
    passOrFail("the slot above the image is skipped when the info bar is there",
        !intersects(aboveBlocked, band) && !intersects(aboveBlocked, { 100, 60, 400, 300 }));
    passOrFail("the live icon scales with DPI and still fits a tiny window or nothing",
        placeIcon(image, 1600, 1200, 192).width == 56 && placeIcon(image, 40, 40, 96).empty());
}

void expectLoadingBadge() {
    // 估不出耗时（尺寸没查到）：只出文字，不能凭空编个数字
    passOrFail("loading badge omits the countdown when no estimate is available",
        LoadingBadge::compose("原图加载中", 0, 500) == "原图加载中" &&
        LoadingBadge::compose("原图加载中", -1, 500) == "原图加载中");

    // 倒计时按毫秒三位显示，数字才明显在动
    passOrFail("loading badge counts down with millisecond precision",
        LoadingBadge::compose("原图加载中", 2800, 0) == "原图加载中  2.800s" &&
        LoadingBadge::compose("原图加载中", 2800, 947) == "原图加载中  1.853s" &&
        LoadingBadge::compose("原图加载中", 2800, 2799) == "原图加载中  0.001s");

    // 估短了就收起数字：继续显示 0.000 是在撒谎，解码根本没有进度回调
    passOrFail("loading badge drops the countdown once the estimate is exhausted",
        LoadingBadge::compose("原图加载中", 2800, 2800) == "原图加载中" &&
        LoadingBadge::compose("原图加载中", 2800, 9000) == "原图加载中");
}

void expectDecodeEstimate() {
    DecodeEstimate::Model model;

    // 输出字节数 = 宽 × 高 × 位深 ÷ 8。位深缺失或离谱时按 32 位兜底，宁可高估。
    passOrFail("decode estimate derives output bytes from dimensions and bit depth",
        DecodeEstimate::outputBytes(9000, 9000, 48) == 486'000'000LL &&
        DecodeEstimate::outputBytes(100, 100, 0) == 40'000LL &&
        DecodeEstimate::outputBytes(100, 100, 999) == 40'000LL &&
        DecodeEstimate::outputBytes(0, 100, 24) == 0LL);

    // 静态速率表按实测最慢值取。moon_81M.png 实测 2793 ms，估值应落在同一量级且不低估。
    const int64_t moonBytes = DecodeEstimate::outputBytes(9000, 9000, 48);
    const int64_t moonEstimate = model.estimateMs(L"D:\\x\\moon.png", moonBytes);
    passOrFail("decode estimate for a 486 MB PNG lands near the measured 2793 ms",
        moonEstimate >= 2400 && moonEstimate <= 3400);

    // JPEG 快两个数量级，不能套用 PNG 的速率
    const int64_t jpegBytes = DecodeEstimate::outputBytes(8191, 8193, 24);
    const int64_t jpegEstimate = model.estimateMs(L"D:\\x\\big.jpg", jpegBytes);
    passOrFail("decode estimate separates JPEG throughput from PNG",
        jpegEstimate >= 60 && jpegEstimate <= 220 && jpegEstimate * 8 < moonEstimate);

    // 扩展名大小写不敏感
    passOrFail("decode estimate matches extensions case-insensitively",
        model.estimateMs(L"D:\\x\\big.JPG", jpegBytes) == jpegEstimate);

    // 没有尺寸就没有估值，不能编
    passOrFail("decode estimate yields nothing without dimensions",
        model.estimateMs(L"D:\\x\\big.jpg", 0) == 0);

    // 回采真实耗时后，后续估值应向实测收敛
    const int64_t before = model.estimateMs(L"D:\\x\\a.png", moonBytes);
    for (int i = 0; i < 12; ++i)
        model.record(L"D:\\x\\a.png", moonBytes, 1200);   // 实测比静态表快得多
    const int64_t after = model.estimateMs(L"D:\\x\\a.png", moonBytes);
    passOrFail("decode estimate converges toward observed throughput",
        before > 2000 && after >= 1100 && after <= 1400 && after < before);

    // 计时噪声样本要丢掉，否则速率会被拉飞
    DecodeEstimate::Model noisy;
    const int64_t baseline = noisy.estimateMs(L"D:\\x\\b.png", moonBytes);
    for (int i = 0; i < 12; ++i)
        noisy.record(L"D:\\x\\b.png", moonBytes, 1);      // 1 ms 显然是噪声
    passOrFail("decode estimate ignores implausibly short samples",
        noisy.estimateMs(L"D:\\x\\b.png", moonBytes) == baseline);
}

void expectImageViewTransform() {
    const auto fixture=readFile("test/image-tools/rotation-nonsquare.ppm");
    const cv::Mat asymmetric=cv::imdecode(fixture,cv::IMREAD_COLOR);
    passOrFail("非方形旋转复现夹具可独立解码为7x3",asymmetric.cols==7&&asymmetric.rows==3&&asymmetric.type()==CV_8UC3);
    if(asymmetric.empty())return;
    bool oldFailed=false;
    for(int rotation=0;rotation<4;++rotation)for(bool h:{false,true})for(bool v:{false,true}){
        const auto expected=ImageExport::transform(asymmetric,rotation,h,v);cv::Mat actual(expected.size(),CV_8UC3);
        for(int y=0;y<actual.rows;++y)for(int x=0;x<actual.cols;++x){const auto p=ImageViewTransform::forSourceImage(x,y,asymmetric.cols,asymmetric.rows,rotation,h,v);actual.at<cv::Vec3b>(y,x)=asymmetric.at<cv::Vec3b>(p.y,p.x);}
        passOrFail("非方形图四方向旋转和双镜像逐像素匹配独立OpenCV参考",cv::norm(actual,expected,cv::NORM_INF)==0);
        if(rotation==1){const auto wrong=ImageViewTransform::displayToSource(0,0,asymmetric.cols,asymmetric.rows,rotation,h,v);const auto correct=ImageViewTransform::forSourceImage(0,0,asymmetric.cols,asymmetric.rows,rotation,h,v);oldFailed|=wrong.x!=correct.x||wrong.y!=correct.y;}
    }
    passOrFail("修复前未交换宽高的生产调用在非方形夹具确实失败",oldFailed);
    RightDragZoom::Gesture gesture;gesture.begin(100,100,65536);
    bool steady=true;for(int x=110;x<800;++x)steady &= !gesture.move(x,100+x%3-1,96,19,false);
    passOrFail("水平右拖与一像素噪声不缩放，但消费拖动防止菜单穿透",steady&&gesture.release());
    gesture.begin(100,100,65536);
    passOrFail("右拖阈值内不缩放且短按保留原右键行为",!gesture.move(102,103,96,9,false)&&!gesture.release());
    gesture.begin(100,100,65536);const auto up=gesture.move(100,0,96,9,false),down=gesture.move(100,200,96,9,false);
    passOrFail("右拖上放大下缩小，按起点计算不累计漂移",up&&down&&*up>65536&&*down<65536&&gesture.move(100,100,96,9,false)==65536&&gesture.release());
    gesture.begin(0,0,65536);const auto reverse=gesture.move(0,100,96,9,true);gesture.cancel();
    passOrFail("反转方向且捕获取消后吞掉右键抬起",reverse&&*reverse>65536&&!gesture.held()&&gesture.release()&&!gesture.release());
    gesture.begin(0,0,65536);const auto normal=gesture.move(0,-100,96,9,false);gesture.begin(0,0,65536);
    const auto scaled=gesture.move(0,-200,192,9,false);gesture.begin(0,0,65536);
    passOrFail("右拖缩放按DPI等比例且最高灵敏度真正更高",scaled==normal&&gesture.move(0,-200,192,19,false)>normal);
    const auto identity = ImageViewTransform::displayToSource(2, 3, 10, 8, 0, false, false);
    const auto horizontal = ImageViewTransform::displayToSource(2, 3, 10, 8, 0, true, false);
    const auto vertical = ImageViewTransform::displayToSource(2, 3, 10, 8, 0, false, true);
    const auto clockwise = ImageViewTransform::displayToSource(2, 3, 8, 10, 1, false, false);
    const auto combined = ImageViewTransform::displayToSource(2, 3, 8, 10, 1, true, true);
    passOrFail("image view transforms preserve, flip, and rotate source coordinates",
        identity.x == 2 && identity.y == 3 &&
        horizontal.x == 7 && horizontal.y == 3 &&
        vertical.x == 2 && vertical.y == 4 &&
        clockwise.x == 6 && clockwise.y == 2 &&
        combined.x == 3 && combined.y == 5);
}

void expectViewingPolicies() {
    const std::array<ReadingLayout::Size, 5> sizes{{{800, 1200}, {1200, 800}, {600, 900}, {400, 1600}, {160, 80}}};
    for (bool horizontal : {false, true}) for (bool doubled : {false, true}) for (int shift : {0, 1}) {
        const auto layout = ReadingLayout::build(sizes, 900, 650, horizontal, doubled, shift, false, false);
        bool valid = layout.groups.size() == ReadingPolicy::groupCount(5, doubled, shift);
        int seen[5]{};
        double previous = -1;
        for (const auto& group : layout.groups) {
            valid &= group.offset > previous && group.extent > 0 && group.scale > 0 && group.scale <= 1;
            previous = group.offset;
            for (const auto& page : group.pages) if (page.index >= 0) {
                ++seen[page.index];
                valid &= page.width > 0 && page.height > 0 &&
                    std::abs(page.width / page.height - sizes[page.index].width / sizes[page.index].height) < 1e-9;
            }
        }
        for (int n : seen) valid &= n == 1;
        passOrFail("continuous layouts retain all pages and aspect ratios in every axis/page/alignment combination", valid);
    }
    const auto vertical = ReadingLayout::build(sizes, 900, 650, false, false, 0, false, false);
    passOrFail("continuous reading clamps scroll bounds and locates the next group",
        ReadingLayout::clampOffset(-10, vertical.total, 650) == 0 &&
        ReadingLayout::clampOffset(1e9, vertical.total, 650) == vertical.total - 650 &&
        vertical.groupAt(vertical.groups[1].offset) == 1);
    const auto enlarged = ReadingLayout::build(sizes, 900, 650, false, false, 0, false, false, 1, 2);
    passOrFail("temporary reading enlargement affects only the current group",
        enlarged.groups[0].scale == vertical.groups[0].scale &&
        enlarged.groups[1].scale == vertical.groups[1].scale * 2 &&
        enlarged.groups[2].scale == vertical.groups[2].scale);
    // 1357x1018 窗口、800x1200 页：旧的量化倍率往返会在 306% 旁插入
    // 200541（标准值为200540），使一次滚轮只缩小一个定点刻度，看起来无效。
    for (const double baseScale : {934.0 / 1200, 0.317, 1.0}) {
        double multiplier = 1;
        bool exact = true;
        for (const int percent : {100, 115, 132, 152, 175, 201, 231, 266, 306, 266, 231, 201}) {
            const auto target = std::llround(65536.0 * percent / 100);
            multiplier = ReadingLayout::enlargementForScale(baseScale * multiplier,
                multiplier, double(target) / 65536);
            exact &= std::llround(baseScale * multiplier * 65536) == target;
        }
        passOrFail("reading zoom preserves exact requested levels without quantization drift", exact);
    }
    passOrFail("reading zoom bounds and invalid scale fallback remain safe",
        ReadingLayout::enlargementForScale(1, 1, 1000) == 100 &&
        ReadingLayout::enlargementForScale(1, 1, 0.001) == 0.01 &&
        ReadingLayout::enlargementForScale(0, 1, 1) == 1);
    const std::array<ReadingLayout::Size, 3> smallPages{{{40, 30}, {40, 30}, {40, 30}}};
    const auto tight = ReadingLayout::build(smallPages, 900, 650, false, false, 0, false, false);
    const auto tightHorizontal = ReadingLayout::build(smallPages, 900, 650, true, false, 0, false, false);
    passOrFail("continuous pages join at their edges instead of adding viewport-sized blank gaps",
        tight.groups[0].extent == 62 && tight.groups[1].pages[0].y - tight.groups[0].pages[0].y == 78 &&
        tightHorizontal.groups[0].extent == 72 && tightHorizontal.groups[1].pages[0].x - tightHorizontal.groups[0].pages[0].x == 88);
    const auto configPath = std::filesystem::temp_directory_path() /
        ("HuabangViewerReader-" + std::to_string(GetCurrentProcessId()) + ".db");
    {
        std::ofstream file(configPath, std::ios::binary | std::ios::trunc);
        const std::string head(4096, 'R'); file << head;
    }
    ConfigFile::writeLines(configPath.wstring(), {"editor.0.name=Paint", "target.copy.active=2", "rotation.sample=1"});
    ReadingConfig readerConfig;
    readerConfig.load(configPath.wstring());
    readerConfig.setPairing("C:/一本书", 1);
    readerConfig.setZoom("C:/一本书/01.png", 131072);
    const bool saved = readerConfig.save();
    ReadingConfig reloaded;
    reloaded.load(configPath.wstring());
    const auto lines = ConfigFile::readLines(configPath.wstring());
    std::ifstream configFile(configPath, std::ios::binary);
    std::string header(4096, '\0'); configFile.read(header.data(), 4096); configFile.close();
    passOrFail("reader preferences persist per collection without changing the fixed header or foreign configuration keys",
        saved && reloaded.pairing("C:/一本书") == 1 && reloaded.pairing("C:/另一本") == 0 &&
        reloaded.zoom("C:/一本书/01.png") == 131072 && header == std::string(4096, 'R') &&
        std::ranges::find(lines, "editor.0.name=Paint") != lines.end() &&
        std::ranges::find(lines, "target.copy.active=2") != lines.end() &&
        std::ranges::find(lines, "rotation.sample=1") != lines.end());
    std::error_code configError; std::filesystem::remove(configPath, configError);
    const int64_t base = 65536;
    passOrFail("continuous zoom measures elapsed time, not the number of repeated keyboard messages",
        ContinuousZoom::at(base, 1, 280, base) == base &&
        ContinuousZoom::at(base, 1, 1280, base) == base * 4 &&
        ContinuousZoom::at(base, -1, 1280, base) == base / 4);
    passOrFail("continuous zoom clamps long key holds to valid limits",
        ContinuousZoom::at(base, 1, 50000, base) == base * 100 &&
        ContinuousZoom::at(base, -1, 50000, base) == base / 100);
    passOrFail("frame progress maps both endpoints and the exact middle without frame overflow",
        AnimationControls::frameAt(10, 10, 101, 71) == 0 &&
        AnimationControls::frameAt(60, 10, 101, 71) == 35 &&
        AnimationControls::frameAt(111, 10, 101, 71) == 70 &&
        AnimationControls::frameAt(200, 0, 0, 0) == 0);
    const std::array<uint8_t, 8> transparentEdge{255, 0, 0, 0, 0, 0, 255, 255};
    passOrFail("high-quality area filtering uses premultiplied alpha at transparent edges",
        ImageResampling::areaBgra(transparentEdge.data(), 2, 1, 8, 4, 0, 0, 2, 1) == 0x80FF0000u);
    std::array<uint8_t, 64> checker{};
    for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) checker[y * 8 + x] = (x + y) % 2 ? 255 : 0;
    passOrFail("area filtering suppresses aliasing rather than picking a single checkerboard corner",
        ImageResampling::areaBgra(checker.data(), 8, 8, 8, 1, 0, 0, 8, 8) == 0xFF808080u);
    std::array<uint32_t, 777> storage{};
    ViewerOptions::initialize(storage.data(), storage.size());
    storage[ViewingOptions::BASE - 1] = 0x12345678;
    storage[ViewingOptions::BASE + ViewingOptions::SLOTS] = 0x23456789;
    ViewingOptions::initialize(storage.data(), storage.size(), false);
    passOrFail("new viewing storage does not overlap earlier settings or adjacent reserve fields",
        storage[ViewingOptions::BASE - 1] == 0x12345678 &&
        storage[ViewingOptions::BASE + ViewingOptions::SLOTS] == 0x23456789 &&
        storage[ViewingOptions::SHAPE] == 1 && storage[ViewingOptions::LONG_IMAGE] == 0);
    storage[ViewingOptions::LOCK] = 1;
    storage[ViewingOptions::SHAPE] = 2;
    storage[ViewingOptions::SCALE] = 1;
    ViewingOptions::initialize(storage.data(), storage.size());
    passOrFail("locked viewing rules retain window shape and zoom rule across reinitialization",
        storage[ViewingOptions::LOCK] == 1 && storage[ViewingOptions::SHAPE] == 2 &&
        storage[ViewingOptions::SCALE] == 1);
    std::array<uint32_t, 777> legacy{};
    ViewerOptions::initialize(legacy.data(), legacy.size());
    ViewerOptions::setOpenMode(legacy.data(), ViewerOptions::OpenMode::FitImage);
    ViewingOptions::initialize(legacy.data(), legacy.size());
    passOrFail("legacy fit-image settings migrate independently from the startup window shape",
        legacy[ViewingOptions::SHAPE] == 0 && legacy[ViewingOptions::WINDOW] == 1 &&
        legacy[ViewingOptions::LONG_IMAGE] == 1 && legacy[ViewingOptions::LOCK] == 0);
    passOrFail("navigation clamps both ends without wrapping when disabled",
        ViewingOptions::neighbor(0, 5, -1, false) == 0 &&
        ViewingOptions::neighbor(4, 5, 1, false) == 4 &&
        ViewingOptions::neighbor(0, 5, -1, true) == 4 &&
        ViewingOptions::neighbor(0, 0, 1, true) == -1);
    passOrFail("upscale is optional and never changes the default fit-window limit",
        ZoomPolicy::fitWindowZoom(100, 100, 800, 600, 65536) == 65536 &&
        ZoomPolicy::fitWindowZoom(100, 100, 800, 600, 65536, true) == 65536 * 6);
    passOrFail("long-image detection excludes ordinary portraits, rotated landscapes and non-overflowing images",
        LongImagePolicy::isLong(300, 3000, 800) && !LongImagePolicy::isLong(500, 1000, 800) &&
        !LongImagePolicy::isLong(3000, 300, 800) && !LongImagePolicy::isLong(100, 400, 800));
    passOrFail("long-image panning stops at top and bottom at each zoom",
        LongImagePolicy::verticalLimit(3000, 800, 65536, 65536) == 1100 &&
        LongImagePolicy::clampVertical(2000, 3000, 800, 65536, 65536) == 1100 &&
        LongImagePolicy::clampVertical(-5000, 3000, 800, 32768, 65536) == -350);
    storage[ViewingOptions::DRAG_SPEED] = 2;
    passOrFail("drag speed is bounded to the requested one two or three times",
        ViewingOptions::dragFactor(storage.data()) == 3 && ViewingOptions::dragFactor(nullptr) == 1);
    bool allPagesExactlyOnce = true;
    for (int count = 1; count <= 17; ++count) for (int shift = 0; shift < 2; ++shift) {
        std::array<int, 17> seen{};
        for (int group = 0; group < ReadingPolicy::groupCount(count, true, shift); ++group)
            for (int page : ReadingPolicy::pages(group, count, true, shift)) if (page >= 0) ++seen[page];
        for (int page = 0; page < count; ++page) allPagesExactlyOnce &= seen[page] == 1;
    }
    passOrFail("both double-page alignments retain every odd or even page exactly once", allPagesExactlyOnce);
    passOrFail("placing the current page left or right changes pairing rather than page order",
        ReadingPolicy::shiftForPage(1, false) == 1 && ReadingPolicy::shiftForPage(1, true) == 0 &&
        ReadingPolicy::pages(0, 6, true, 1) == std::array{-1, 0} &&
        ReadingPolicy::pages(0, 6, true, 0) == std::array{0, 1});
}

void expectViewerOptions() {
    std::array<uint32_t, 777> storage{};
    ViewerOptions::initialize(storage.data(), storage.size());
    passOrFail("viewer options start from the documented defaults",
        storage[ViewerOptions::MAGIC_INDEX] == ViewerOptions::STORAGE_MAGIC &&
        !ViewerOptions::edgeArrowsEnabled(storage.data()) &&
        ViewerOptions::dragMovesWindow(storage.data()) &&
        ViewerOptions::doubleClickAction(storage.data()) ==
            ViewerOptions::DoubleClickAction::ToggleFullscreen &&
        ViewerOptions::openMode(storage.data()) ==
            ViewerOptions::OpenMode::ImmersivePreview);

    // 新配置区不能和快捷键区重叠，否则改一个会串掉另一个。
    passOrFail("viewer options live clear of the shortcut storage range",
        ViewerOptions::STORAGE_BASE >
            ShortcutConfig::BINDING_BASE_INDEX + ShortcutConfig::DEFAULT_BINDINGS.size());

    ViewerOptions::setEdgeArrowsEnabled(storage.data(), true);
    ViewerOptions::setDoubleClickAction(storage.data(),
        ViewerOptions::DoubleClickAction::ToggleMaximize);
    ViewerOptions::setOpenMode(storage.data(), ViewerOptions::OpenMode::FitImage);
    ViewerOptions::setDragMovesWindow(storage.data(), false);
    ViewerOptions::initialize(storage.data(), storage.size());
    passOrFail("valid viewer options survive revalidation",
        ViewerOptions::edgeArrowsEnabled(storage.data()) &&
        !ViewerOptions::dragMovesWindow(storage.data()) &&
        ViewerOptions::doubleClickAction(storage.data()) ==
            ViewerOptions::DoubleClickAction::ToggleMaximize &&
        ViewerOptions::openMode(storage.data()) == ViewerOptions::OpenMode::FitImage);

    // 设置文件里这块区域可能是旧版留下的任意字节，越界值必须回落到默认。
    storage[ViewerOptions::DOUBLE_CLICK_INDEX] = 999u;
    storage[ViewerOptions::OPEN_MODE_INDEX] = 999u;
    storage[ViewerOptions::EDGE_ARROWS_INDEX] = 7u;
    ViewerOptions::initialize(storage.data(), storage.size());
    passOrFail("out-of-range viewer options fall back to defaults",
        ViewerOptions::doubleClickAction(storage.data()) ==
            ViewerOptions::DoubleClickAction::ToggleFullscreen &&
        ViewerOptions::openMode(storage.data()) ==
            ViewerOptions::OpenMode::ImmersivePreview &&
        !ViewerOptions::edgeArrowsEnabled(storage.data()));

    std::array<uint32_t, 777> legacy{};
    ViewerOptions::initialize(legacy.data(), legacy.size());
    passOrFail("a settings file predating viewer options is seeded rather than left blank",
        legacy[ViewerOptions::VERSION_INDEX] == ViewerOptions::STORAGE_VERSION &&
        ViewerOptions::openMode(legacy.data()) == ViewerOptions::OpenMode::ImmersivePreview);
    legacy[ViewerOptions::VERSION_INDEX]=4;legacy[ViewerOptions::EDGE_ARROWS_INDEX]=1;
    legacy[ViewerOptions::RIGHT_DRAG_INDEX]=999;legacy[ViewerOptions::TRANSFORM_SAVE_HINT]=0;
    ViewerOptions::initialize(legacy.data(),legacy.size());
    passOrFail("v4设置增量迁移只补新设置，右拖默认关闭，保存提示默认开启",legacy[ViewerOptions::EDGE_ARROWS_INDEX]==1&&legacy[ViewerOptions::RIGHT_DRAG_INDEX]==0&&legacy[ViewerOptions::RIGHT_DRAG_SENSITIVITY]==9&&legacy[ViewerOptions::TRANSFORM_SAVE_HINT]==1);
    legacy[ViewerOptions::RIGHT_DRAG_INDEX]=2;legacy[ViewerOptions::RIGHT_DRAG_SENSITIVITY]=19;legacy[ViewerOptions::TRANSFORM_SAVE_HINT]=0;
    ViewerOptions::initialize(legacy.data(),legacy.size());
    passOrFail("右拖反向20档及关闭保存提示跨重读保留",legacy[ViewerOptions::RIGHT_DRAG_INDEX]==2&&legacy[ViewerOptions::RIGHT_DRAG_SENSITIVITY]==19&&legacy[ViewerOptions::TRANSFORM_SAVE_HINT]==0);

    passOrFail("dragging moves the window only when the image cannot pan",
        ViewerOptions::dragShouldMoveWindow(true, false, false) &&
        !ViewerOptions::dragShouldMoveWindow(true, false, true) &&
        !ViewerOptions::dragShouldMoveWindow(true, true, false) &&
        !ViewerOptions::dragShouldMoveWindow(false, false, false));

    passOrFail("only the immersive preview mode opens without a window frame",
        ViewerOptions::opensImmersive(ViewerOptions::OpenMode::ImmersivePreview) &&
        !ViewerOptions::opensImmersive(ViewerOptions::OpenMode::FitImage) &&
        !ViewerOptions::opensImmersive(ViewerOptions::OpenMode::RememberLastSize));
}

void expectInitialWindowLayout() {
    const auto fitted = InitialWindowLayout::calculateFitImage(640, 480, 1920, 1080);
    passOrFail("the fit-image window matches the picture one to one when it fits",
        fitted.scale == 1.0 && fitted.clientWidth == 640 && fitted.clientHeight == 480);

    const auto fittedLarge = InitialWindowLayout::calculateFitImage(3840, 2160, 1920, 1080);
    passOrFail("an oversized picture shrinks to the work-area cap while keeping its ratio",
        fittedLarge.clientWidth == 1728 && fittedLarge.clientHeight == 972 &&
        fittedLarge.scale < 1.0);

    const auto fittedTall = InitialWindowLayout::calculateFitImage(400, 4000, 1920, 1080);
    passOrFail("a very tall picture is capped by height and stays proportional",
        fittedTall.clientHeight == 972 &&
        fittedTall.clientWidth == std::lround(400.0 * 972.0 / 4000.0));

    const auto small = InitialWindowLayout::calculate(640, 480, 1920, 1080);
    passOrFail("the hidden startup seed keeps small source dimensions intact",
        small.scale == 1.0 && small.renderedImageWidth == 640 && small.renderedImageHeight == 480 &&
        small.clientWidth == 1296 && small.clientHeight == 972);

    const auto tiny = InitialWindowLayout::calculate(100, 50, 1920, 1080);
    passOrFail("the hidden startup seed keeps tiny source dimensions intact",
        tiny.scale == 1.0 && tiny.renderedImageWidth == 100 && tiny.renderedImageHeight == 50 &&
        tiny.clientWidth == 1296 && tiny.clientHeight == 972);

    const auto large = InitialWindowLayout::calculate(3000, 2000, 1920, 1080);
    passOrFail("the hidden startup seed uses the fallback 4:3 ratio",
        std::abs(large.scale - 1296.0 / 3000.0) < 0.000001 &&
        large.renderedImageWidth == 1296 && large.renderedImageHeight == 864 &&
        large.clientWidth == 1296 && large.clientHeight == 972);

    const auto portrait = InitialWindowLayout::calculate(2000, 3000, 1920, 1080);
    passOrFail("the hidden startup seed can fit a portrait image",
        std::abs(portrait.scale - 972.0 / 3000.0) < 0.000001 &&
        portrait.renderedImageWidth == 648 && portrait.renderedImageHeight == 972 &&
        portrait.clientWidth == 1296 && portrait.clientHeight == 972);

    const auto square = InitialWindowLayout::calculate(2000, 2000, 1920, 1080);
    passOrFail("the hidden startup seed can fit a square image",
        square.renderedImageWidth == 972 && square.renderedImageHeight == 972 &&
        square.clientWidth == 1296 && square.clientHeight == 972);

    const auto portraitMonitor = InitialWindowLayout::calculate(1000, 1000, 1080, 1920);
    passOrFail("the hidden seed caps its 4:3 ratio on a portrait monitor",
        portraitMonitor.clientWidth == 972 && portraitMonitor.clientHeight == 729 &&
        portraitMonitor.renderedImageWidth == 729 && portraitMonitor.renderedImageHeight == 729);
}

void expectPresentationLayout() {
    const auto small = PresentationLayout::calculate(671, 477, 1920, 1020, 120);
    passOrFail("Picasa-sized small images use logical 100 percent at monitor DPI",
        std::abs(small.scale - 1.25) < 0.000001 &&
        small.renderedWidth == 839 && small.renderedHeight == 596 &&
        small.imageLeft == 540 && small.imageTop == 192 &&
        small.bottomReservedPixels == 40 && !small.portrait);

    const auto wide = PresentationLayout::calculate(1514, 857, 1920, 1020, 120);
    passOrFail("large landscape images fit the measured Picasa preview height",
        wide.renderedWidth == 1486 && wide.renderedHeight == 841 &&
        wide.imageLeft == 217 && wide.imageTop == 69 &&
        !wide.portrait && !wide.longLandscape && !wide.extendsBelowViewport);

    const auto exactLandscapeSixteenNine = PresentationLayout::calculate(1600, 900, 1920, 1020, 120);
    const auto panoramic = PresentationLayout::calculate(4000, 1000, 1920, 1020, 120);
    passOrFail("only landscapes wider than 16 by 9 use readable centered panorama mode",
        !exactLandscapeSixteenNine.longLandscape &&
        exactLandscapeSixteenNine.renderedWidth == 1495 &&
        exactLandscapeSixteenNine.renderedHeight == 841 &&
        panoramic.longLandscape && panoramic.renderedWidth == 3364 &&
        panoramic.renderedHeight == 841 && panoramic.imageLeft == -722 &&
        panoramic.initialSlideX == 0);

    const auto tall = PresentationLayout::calculate(723, 1130, 1920, 1020, 120);
    passOrFail("ordinary portrait photos up to 16 by 9 open fully visible",
        std::abs(tall.scale - 980.0 / 1130.0) < 0.000001 &&
        tall.renderedWidth == 627 && tall.renderedHeight == 980 &&
        tall.imageLeft == 646 && tall.imageTop == 0 &&
        tall.initialSlideY == -20 && tall.portrait && !tall.longPortrait &&
        !tall.extendsBelowViewport);

    const auto suppliedPortrait = PresentationLayout::calculate(3060, 4080, 1920, 1020, 120);
    passOrFail("the supplied 3 by 4 portrait photo opens fully visible",
        suppliedPortrait.renderedWidth == 735 && suppliedPortrait.renderedHeight == 980 &&
        suppliedPortrait.imageTop == 0 && !suppliedPortrait.longPortrait &&
        !suppliedPortrait.extendsBelowViewport);

    const auto exactSixteenNine = PresentationLayout::calculate(900, 1600, 1920, 1020, 120);
    const auto longPortrait = PresentationLayout::calculate(900, 1601, 1920, 1020, 120);
    passOrFail("only portraits taller than 16 by 9 use readable top-aligned long-image mode",
        !exactSixteenNine.longPortrait && exactSixteenNine.renderedHeight == 980 &&
        longPortrait.longPortrait && longPortrait.renderedWidth == 1125 &&
        longPortrait.renderedHeight == 2001 && longPortrait.imageTop == 0 &&
        longPortrait.extendsBelowViewport);

    const auto veryWideLongPortrait = PresentationLayout::calculate(2000, 4001, 1920, 1020, 120);
    passOrFail("long portraits shrink only when their width exceeds the preview limit",
        std::abs(veryWideLongPortrait.scale - 1728.0 / 2000.0) < 0.000001 &&
        veryWideLongPortrait.renderedWidth == 1728 &&
        veryWideLongPortrait.renderedHeight == 3457 &&
        veryWideLongPortrait.longPortrait);

    const auto smallWindow = PresentationLayout::calculateWindowed(small, 1920, 1020);
    const auto wideWindow = PresentationLayout::calculateWindowed(wide, 1920, 1020);
    const auto tallWindow = PresentationLayout::calculateWindowed(tall, 1920, 1020);
    passOrFail("leaving presentation mode wraps the window client around the displayed image",
        smallWindow.clientWidth == 839 && smallWindow.clientHeight == 596 &&
        wideWindow.clientWidth == 1486 && wideWindow.clientHeight == 841);
    passOrFail("a portrait returning to the framed window remains top aligned when capped",
        tallWindow.clientWidth == 627 && tallWindow.clientHeight == 918 &&
        tallWindow.initialSlideY == 31);
    passOrFail("the current image layout determines the next framed window",
        tallWindow.clientWidth != smallWindow.clientWidth &&
        tallWindow.clientHeight != smallWindow.clientHeight &&
        tallWindow.clientWidth <= 1920 * PresentationLayout::WINDOWED_MAX_PERCENT / 100 &&
        tallWindow.clientHeight <= 1020 * PresentationLayout::WINDOWED_MAX_PERCENT / 100);
}

void expectMonitorPlacement() {
    const std::vector<MonitorPlacement::Monitor> monitors{
        { L"\\\\.\\DISPLAY1", { 0, 0, 1920, 1040 }, true },
        { L"\\\\.\\DISPLAY2", { -1280, 0, 0, 1024 }, false },
    };

    const auto remembered = MonitorPlacement::select(monitors, true, L"\\\\.\\display2");
    passOrFail("remembered monitor selection is device-name based and case-insensitive",
        remembered.index == 1 && remembered.matchedRememberedMonitor);

    const auto disabled = MonitorPlacement::select(monitors, false, L"\\\\.\\DISPLAY2");
    const auto disconnected = MonitorPlacement::select(monitors, true, L"\\\\.\\DISPLAY9");
    passOrFail("disabled or disconnected monitor memory falls back to the primary monitor",
        disabled.index == 0 && !disabled.matchedRememberedMonitor &&
        disconnected.index == 0 && !disconnected.matchedRememberedMonitor);

    const auto cursorOpen = MonitorPlacement::selectForImageOpen(
        monitors, 1, true, L"\\\\.\\DISPLAY1");
    const auto missingCursor = MonitorPlacement::selectForImageOpen(
        monitors, MonitorPlacement::NO_MONITOR, true, L"\\\\.\\DISPLAY2");
    passOrFail("remembered monitor takes priority over the mouse on image launch",
        cursorOpen.index == 0 && cursorOpen.matchedRememberedMonitor &&
        missingCursor.index == 1 && missingCursor.matchedRememberedMonitor);

    const auto cursorFallback = MonitorPlacement::selectForImageOpen(
        monitors, 1, true, L"\\\\.\\DISPLAY9");
    const auto disabledCursor = MonitorPlacement::selectForImageOpen(
        monitors, 1, false, L"\\\\.\\DISPLAY1");
    const auto firstOpen = MonitorPlacement::selectForImageOpen(monitors, 1, true, {});
    passOrFail("disabled, disconnected, or unset monitor memory uses the cursor monitor",
        cursorFallback.index == 1 && !cursorFallback.matchedRememberedMonitor &&
        disabledCursor.index == 1 && !disabledCursor.matchedRememberedMonitor &&
        firstOpen.index == 1 && !firstOpen.matchedRememberedMonitor);
    const auto noMonitors = MonitorPlacement::selectForImageOpen({}, 0, true, L"display1");
    passOrFail("an empty monitor list remains safe on image launch",
        noMonitors.index == MonitorPlacement::NO_MONITOR);

    const MonitorPlacement::Rect secondaryWindow{ -1180, 100, -380, 700 };
    const auto relative = MonitorPlacement::toRelative(secondaryWindow, monitors[1].workArea);
    const auto restored = MonitorPlacement::restore(relative, monitors[1].workArea);
    passOrFail("window coordinates round-trip on a monitor left of the primary display",
        relative.left == 100 && relative.top == 100 && relative.right == 900 && relative.bottom == 700 &&
        restored.left == secondaryWindow.left && restored.top == secondaryWindow.top &&
        restored.right == secondaryWindow.right && restored.bottom == secondaryWindow.bottom);

    const auto clamped = MonitorPlacement::restore({ 1800, 900, 3000, 1800 }, monitors[0].workArea);
    passOrFail("restored windows are clamped inside the selected monitor work area",
        clamped.left == 720 && clamped.top == 140 && clamped.right == 1920 && clamped.bottom == 1040);
    for (int dpi : {96, 144, 192, 288}) {
        const int width = 600 * dpi / 96, height = 550 * dpi / 96;
        const auto centered = MonitorPlacement::centeredNear({400, 200, 3400, 2000},
            width, height, {0, 0, 3840, 2160});
        passOrFail("设置页按最终DPI外框居中，不按旧逻辑尺寸定位",
            std::abs(centered.left + centered.right - 3800) <= 1 &&
            std::abs(centered.top + centered.bottom - 2200) <= 1 &&
            centered.width() == width && centered.height() == height);
    }
    const auto secondary = MonitorPlacement::centeredNear({-1100, 100, -100, 900},
        600, 550, {-1280, 0, 0, 1040});
    passOrFail("设置页在负坐标副屏仍以调用窗口居中", secondary.left == -900 && secondary.top == 225);
    const auto edge = MonitorPlacement::centeredNear({0, 0, 400, 300}, 600, 550, {0, 40, 1280, 1040});
    passOrFail("设置页居中后避开工作区左上边界", edge.left == 0 && edge.top == 40 && edge.width() == 600);
}

void expectToolbarIcons(const std::vector<std::string>& paths) {
    bool allValid = paths.size() == 19;   // 新增「适应图片」
    for (const auto& path : paths) {
        const auto source = readFile(path);
        const auto renderer = SvgRenderer::create(source);
        if (!renderer) {
            allValid = false;
            continue;
        }
        const auto bitmap = renderer->renderToBitmap(OverlayLayout::BASE_ICON_SIZE, OverlayLayout::BASE_ICON_SIZE);
        size_t visiblePixels = 0;
        for (size_t offset = 0; offset + 3 < bitmap.bgra.size(); offset += 4) {
            visiblePixels += bitmap.bgra[offset + 3] > 0;
        }
        allValid = allValid && bitmap.width == OverlayLayout::BASE_ICON_SIZE &&
            bitmap.height == OverlayLayout::BASE_ICON_SIZE && visiblePixels > 8;
    }
    passOrFail("all reference viewer overlay SVG resources render correctly", allValid);
}

uint16_t readLittleEndian16(const std::vector<uint8_t>& bytes, std::size_t offset) {
    if (offset + 2 > bytes.size())
        return 0;
    return static_cast<uint16_t>(bytes[offset] | bytes[offset + 1] << 8);
}

uint32_t readLittleEndian32(const std::vector<uint8_t>& bytes, std::size_t offset) {
    if (offset + 4 > bytes.size())
        return 0;
    return static_cast<uint32_t>(bytes[offset]) |
        static_cast<uint32_t>(bytes[offset + 1]) << 8 |
        static_cast<uint32_t>(bytes[offset + 2]) << 16 |
        static_cast<uint32_t>(bytes[offset + 3]) << 24;
}

void expectApplicationIcons(const std::vector<std::string>& paths) {
    constexpr std::array expectedSizes{ 16, 24, 32, 36, 48, 64, 96, 128, 256 };
    bool allValid = paths.size() == 3;
    std::vector<uint8_t> reference;
    for (const auto& path : paths) {
        const auto bytes = readFile(path);
        if (reference.empty())
            reference = bytes;
        allValid = allValid && bytes == reference && bytes.size() > 6 + expectedSizes.size() * 16 &&
            readLittleEndian16(bytes, 0) == 0 && readLittleEndian16(bytes, 2) == 1 &&
            readLittleEndian16(bytes, 4) == expectedSizes.size();
        for (std::size_t index = 0; allValid && index < expectedSizes.size(); ++index) {
            const std::size_t entry = 6 + index * 16;
            const int width = bytes[entry] == 0 ? 256 : bytes[entry];
            const int height = bytes[entry + 1] == 0 ? 256 : bytes[entry + 1];
            const uint32_t dataSize = readLittleEndian32(bytes, entry + 8);
            const uint32_t dataOffset = readLittleEndian32(bytes, entry + 12);
            allValid = allValid && width == expectedSizes[index] && height == expectedSizes[index] &&
                dataSize > 0 && dataOffset >= 6 + expectedSizes.size() * 16 &&
                static_cast<std::size_t>(dataOffset) + dataSize <= bytes.size();
        }
    }
    passOrFail("application icon resources share all nine transparent Windows sizes", allValid);
}

void expectRotationPersistence() {
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto databasePath = std::filesystem::temp_directory_path() /
        (L"HuabangImageViewerRotationStore-" + std::to_wstring(unique) + L".db");
    const std::wstring originalPath = L"C:\\Images\\Example.PNG";
    const std::wstring samePathDifferentCase = L"c:\\images\\example.png";

    RotationStore first(databasePath);
    first.set(originalPath, 1);
    const bool firstSave = first.save();

    RotationStore afterRestart(databasePath);
    const bool firstReload = afterRestart.load();
    passOrFail("rotation survives a store restart and path matching is case-insensitive",
        firstSave && firstReload && afterRestart.get(samePathDifferentCase) == 1);

    afterRestart.set(samePathDifferentCase, 3);
    const bool secondSave = afterRestart.save();
    RotationStore afterSecondRestart(databasePath);
    passOrFail("updated rotation survives a second restart",
        secondSave && afterSecondRestart.load() && afterSecondRestart.get(originalPath) == 3);

    afterSecondRestart.set(originalPath, 0);
    const bool resetSave = afterSecondRestart.save();
    RotationStore afterReset(databasePath);
    passOrFail("returning to the original orientation removes the persisted override",
        resetSave && afterReset.load() && afterReset.get(originalPath) == 0 && afterReset.size() == 0);

    // 旋转记录搬进设置文件的文本区之后，「坏文件」的样子变了：不再是魔数对不上，
    // 而是文本区里都是读不懂的行。要求不变——读不出来就当没有，绝不能返回旧值。
    afterReset.set(originalPath, 2);
    const bool beforeCorruption = afterReset.save();
    {
        std::ofstream corrupt(databasePath, std::ios::binary | std::ios::trunc);
        corrupt << "not a rotation database";
    }
    RotationStore corrupted(databasePath);
    passOrFail("a truncated settings file yields no rotations instead of stale data",
        beforeCorruption && corrupted.load() && corrupted.get(originalPath) == 0 &&
        corrupted.size() == 0);

    {
        // 头还在、文本区是垃圾：逐行跳过，同样一条都不认
        std::vector<char> head(static_cast<std::size_t>(ConfigFile::HEAD_SIZE), 'Z');
        std::ofstream garbage(databasePath, std::ios::binary | std::ios::trunc);
        garbage.write(head.data(), ConfigFile::HEAD_SIZE);
        garbage << "Rot0=" << "\r\n"
                << "Rot1=9|whatever" << "\r\n"
                << "a line without any equals sign" << "\r\n"

                << "Rot2=1|" << "\r\n";
    }
    RotationStore garbled(databasePath);
    passOrFail("unreadable rotation lines are skipped rather than trusted",
        garbled.load() && garbled.size() == 0 && garbled.get(originalPath) == 0);


    ConfigFile::writeLines(databasePath.wstring(), {"ExternalTest=keep", "Rot0=1|"+ExternalEditorConfig::escape(originalPath), "Mirror0=2|"+ExternalEditorConfig::escape(originalPath), "Mirror1=12|ignored"});
    RotationStore transforms(databasePath);
    passOrFail("旧旋转与新镜像记录合并且拒绝畸形多位值",transforms.load() &&
        transforms.getTransform(originalPath)==RotationStore::Transform{1,false,true} && transforms.size()==1);
    for(int rotation=0;rotation<4;++rotation)for(bool h:{false,true})for(bool v:{false,true}) {
        transforms.setTransform(originalPath,{rotation,h,v});
        const bool saved=transforms.save();RotationStore again(databasePath);
        passOrFail("旋转与双镜像16组合跨存储重载一致",saved&&again.load()&&
            again.getTransform(samePathDifferentCase)==RotationStore::Transform{rotation,h,v});
        const auto lines=ConfigFile::readLines(databasePath.wstring());
        passOrFail("变换保存保留其他配置行",std::find(lines.begin(),lines.end(),"ExternalTest=keep")!=lines.end());
    }
    transforms.erase(originalPath);transforms.save();RotationStore erased(databasePath);
    passOrFail("删除或保存原图后可同时清除旋转镜像",erased.load()&&erased.size()==0);
    std::error_code ignored;
    std::filesystem::remove(databasePath, ignored);
}

void expectRenamePolicy() {
    const std::filesystem::path source = LR"(D:\images\holiday.photo.png)";
    const auto target = RenamePolicy::buildTargetPath(source, L"summer trip");
    passOrFail("rename keeps the current image extension",
        target == std::filesystem::path(LR"(D:\images\summer trip.png)"));
    passOrFail("rename trims surrounding whitespace before validation",
        RenamePolicy::trim(L"  summer trip  ") == L"summer trip");
    passOrFail("rename accepts a normal Unicode file name",
        RenamePolicy::validate(L"夏日照片", L".png") == RenamePolicy::ValidationError::None);
    passOrFail("rename rejects an empty file name",
        RenamePolicy::validate(L"", L".png") == RenamePolicy::ValidationError::Empty);
    passOrFail("rename rejects Windows-invalid characters",
        RenamePolicy::validate(L"bad:name", L".png") == RenamePolicy::ValidationError::InvalidCharacter);
    passOrFail("rename rejects a trailing dot",
        RenamePolicy::validate(L"bad.", L".png") == RenamePolicy::ValidationError::TrailingDotOrSpace);
    passOrFail("rename rejects reserved Windows device names",
        RenamePolicy::validate(L"CON.notes", L".png") == RenamePolicy::ValidationError::ReservedName);
    passOrFail("rename rejects an overlong file component",
        RenamePolicy::validate(std::wstring(252, L'a'), L".png") == RenamePolicy::ValidationError::TooLong);

    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto testDirectory = std::filesystem::temp_directory_path() /
        (L"HuabangImageViewerRename-" + std::to_wstring(unique));
    const auto original = testDirectory / L"original.png";
    const auto renamed = testDirectory / L"renamed-by-production.png";
    const auto occupied = testDirectory / L"occupied.png";
    std::error_code ignored;
    std::filesystem::create_directories(testDirectory, ignored);
    {
        std::ofstream fixture(original, std::ios::binary);
        fixture << "rename regression fixture";
    }
    const auto renamedResult = RenamePolicy::renameFile(original, L"renamed-by-production");
    passOrFail("production rename moves a real file and preserves its extension",
        renamedResult.error == RenamePolicy::OperationError::None &&
        renamedResult.target == renamed && std::filesystem::exists(renamed) &&
        !std::filesystem::exists(original));
    {
        std::ofstream fixture(occupied, std::ios::binary);
        fixture << "must not be overwritten";
    }
    const auto collisionResult = RenamePolicy::renameFile(renamed, L"occupied");
    passOrFail("production rename refuses to overwrite an existing file",
        collisionResult.error == RenamePolicy::OperationError::AlreadyExists &&
        std::filesystem::exists(renamed) && std::filesystem::file_size(occupied) == 23);
    std::filesystem::remove(renamed, ignored);
    std::filesystem::remove(occupied, ignored);
    std::filesystem::remove(testDirectory, ignored);
}

// 关闭图片已经变成快捷键动作（默认绑 Esc），这里只剩「Esc 没被快捷键占用时干什么」。
void expectEscapeBehavior() {
    passOrFail("an unbound Escape leaves presentation first",
        EscapeBehavior::resolve(true, true, true) == EscapeBehavior::Action::ExitPresentation);
    passOrFail("an unbound Escape exits fullscreen when not presenting",
        EscapeBehavior::resolve(false, true, true) == EscapeBehavior::Action::ExitFullScreen);
    passOrFail("an unbound Escape restores a maximized window",
        EscapeBehavior::resolve(false, false, true) == EscapeBehavior::Action::RestoreWindow);
    passOrFail("an unbound Escape does nothing in a normal window",
        EscapeBehavior::resolve(false, false, false) == EscapeBehavior::Action::Ignore);
}

void expectSettingsPage() {
    using namespace SettingsPage;
    // ---- 条目表：旧版 30 行选项 + 5 个复选框，一个不少，一个不重复（优先 1:1 并入默认缩放规则）----
    std::array<int, 30> radioSeen{};
    std::array<int, 6> checkSeen{};
    int pickerRows = 0;
    for (const auto& row : OPTION_ROWS) {
        if (row.legacy == PICKER_OPEN_PANEL) ++pickerRows;
        else if (row.legacy >= CHECKBOX) ++checkSeen[row.legacy - CHECKBOX];
        else ++radioSeen[row.legacy];
    }
    passOrFail("the 'open color panel after picking' switch appears once as a toggle in General",
        pickerRows == 1 && OPTION_ROWS[optionRowIndex(PICKER_OPEN_PANEL)].kind == Kind::Toggle &&
        OPTION_ROWS[optionRowIndex(PICKER_OPEN_PANEL)].section == Section::General);
    passOrFail("every old display/input row appears exactly once in the new settings page",
        std::all_of(radioSeen.begin(), radioSeen.end(), [](int n) { return n == 1; }));
    passOrFail("old behaviour toggles appear once; 'prefer 1:1' is merged into the default zoom rule",
        checkSeen[0] == 1 && checkSeen[1] == 1 && checkSeen[2] == 1 && checkSeen[3] == 1 && checkSeen[4] == 0 && checkSeen[5] == 1);

    // 选项条数直接从 Setting.h 的 optionDef 读，不手抄一张可能同时写错的期望表。
    const auto settingSourcePath = std::filesystem::path(__FILE__).parent_path().parent_path() / "HuabangImageViewer/include/Setting.h";
    const auto settingBytes = readFile(settingSourcePath.string());
    const std::string settingSource(settingBytes.begin(), settingBytes.end());
    const std::regex defPattern(R"(case (\d+): return \{ \d+, \{([^}]*)\})");
    std::map<int, int> declared;
    for (auto match = std::sregex_iterator(settingSource.begin(), settingSource.end(), defPattern); match != std::sregex_iterator(); ++match) {
        const auto ids = (*match)[2].str();
        const bool empty = ids.find_first_not_of(" ") == std::string::npos;
        declared[std::stoi((*match)[1].str())] = empty ? 0 : static_cast<int>(std::count(ids.begin(), ids.end(), ',')) + 1;
    }
    bool countsMatch = declared.size() == 30;
    for (const auto& row : OPTION_ROWS) {
        if (row.legacy >= CHECKBOX) continue;
        if (row.kind == Kind::Slider) countsMatch &= declared[row.legacy] == 0 && row.options == 20;
        else countsMatch &= declared[row.legacy] == row.options;
        if (row.kind == Kind::Toggle) countsMatch &= row.options == 2;
    }
    passOrFail("option counts in the page model match the labels declared in Setting.h", countsMatch);

    // ---- 布局 ----
    Input input; input.editorCount = 3; input.extensionCount = 83;
    for (int i = 0; i < OPTION_ROW_COUNT; ++i) input.stacked[i] = OPTION_ROWS[i].options > 3;
    const auto layout = build(input);
    bool ordered = true;
    for (int s = 1; s < SECTION_COUNT; ++s) ordered &= layout.sectionTop[s] > layout.sectionTop[s - 1];
    passOrFail("sections are laid out top to bottom in navigation order", ordered && layout.sectionTop[0] == PAD_TOP);
    bool cardsInside = true, cardsApart = true;
    for (std::size_t i = 0; i < layout.cards.size(); ++i) {
        const auto& c = layout.cards[i].rect;
        cardsInside &= c.x == CARD_X && c.width == CARD_W && c.bottom() <= layout.contentHeight;
        if (i) cardsApart &= c.y >= layout.cards[i - 1].rect.bottom();
    }
    passOrFail("cards share one column and never overlap", cardsInside && cardsApart);
    bool itemsInCards = true;
    for (const auto& item : layout.items) {
        bool inside = false;
        for (const auto& c : layout.cards) inside |= item.rect.y >= c.rect.y && item.rect.bottom() <= c.rect.bottom() && c.section == item.section;
        itemsInCards &= inside;
    }
    passOrFail("every row sits inside a card of its own section", itemsInCards);
    passOrFail("the content is taller than the view, so it scrolls continuously", maxScroll(layout) > 0);

    // ---- Scroll Spy ----
    passOrFail("the first section is active at the top", activeSection(layout, 0) == Section::General);
    bool spy = true;
    for (int s = 0; s < SECTION_COUNT; ++s) {
        const int target = scrollTargetFor(layout, static_cast<Section>(s));
        spy &= activeSection(layout, target) == static_cast<Section>(s) || target == maxScroll(layout);
    }
    passOrFail("clicking a section scrolls to a position where that section is highlighted", spy);
    bool titleAtTop = true;
    for (int s = 0; s < SECTION_COUNT; ++s) {
        const int target = scrollTargetFor(layout, static_cast<Section>(s));
        if (target != maxScroll(layout)) titleAtTop &= layout.sectionTop[s] - target == JUMP_TOP;
    }
    // 维护者 2026-12-01：点左栏后标题上面空了一行（停在 28 处），要求标题顶到最上面
    passOrFail("clicking a section puts its title at the top of the view with no blank line above", titleAtTop && JUMP_TOP <= 8);
    passOrFail("at the very bottom the last section is highlighted", activeSection(layout, maxScroll(layout)) == Section::About);
    bool spyMonotonic = true;
    for (int y = 0, last = 0; y <= maxScroll(layout); y += 37) {
        const int now = static_cast<int>(activeSection(layout, y));
        spyMonotonic &= now >= last; last = now;
    }
    passOrFail("scrolling down never moves the highlight backwards", spyMonotonic);
    const Rect deep{ CARD_X, layout.contentHeight - 300, CARD_W, 44 };
    const int revealed = scrollToReveal(layout, 0, deep);
    passOrFail("revealing a row brings it fully into the view",
        deep.y >= revealed && deep.bottom() <= revealed + VIEW_HEIGHT && scrollToReveal(layout, revealed, deep) == revealed);

    // ---- 控件几何 ----
    bool controls = true;
    for (const auto& item : layout.items) {
        if (item.block != Block::Option) continue;
        const auto& row = OPTION_ROWS[item.index];
        const auto& r = item.rect;
        auto inside = [&](const Rect& c) { return c.x >= r.x && c.right() <= r.right() && c.y >= r.y && c.bottom() <= r.bottom(); };
        if (row.kind == Kind::Toggle) controls &= inside(toggleTrack(r));
        if (row.kind == Kind::Slider) {
            const auto track = sliderTrack(r);
            controls &= inside(track) && inside(sliderValue(r));
            for (int level = 0; level < row.options; ++level)
                controls &= sliderLevelAt(track, row.options, sliderKnobX(track, row.options, level)) == level;
        }
        if (row.kind == Kind::Segmented) {
            const bool stacked = r.height == STACK_H;
            const auto group = segmentGroup(r, stacked);
            controls &= inside(group) && segment(group, row.options, row.options - 1).right() == group.right();
            for (int o = 0; o < row.options; ++o)
                controls &= segmentAt(group, row.options, segment(group, row.options, o).centerX()) == o;
            if (!stacked) controls &= labelRect(r, false).right() <= group.x;
        }
    }
    passOrFail("every toggle, segment and slider level sits in its row and round-trips through hit testing", controls);

    auto blockRect = [&](Block b) { for (const auto& i : layout.items) if (i.block == b) return i.rect; return Rect{}; };
    const auto keyboard = blockRect(Block::Keyboard);
    bool keys = true;
    for (int i = 0; i < KEYBOARD_ROWS; ++i) {
        const auto row = keyboardRow(keyboard, i), cap = keyCap(keyboard, i), clear = keyClear(keyboard, i);
        keys &= row.bottom() <= keyboardFooter(keyboard).y && cap.right() <= clear.x && clear.right() <= row.right() && cap.y >= row.y && cap.bottom() <= row.bottom();
    }
    passOrFail("every shortcut row fits the keyboard card with key box and clear button side by side", keys);
    const auto association = blockRect(Block::Association);
    bool tags = associationTag(association, 82).bottom() + 12 <= associationButton(association, 0).y;
    for (int i = 0; i < 4; ++i) tags &= associationButton(association, i).bottom() <= association.bottom();
    tags &= associationButton(association, 2).right() < associationButton(association, 3).x;
    tags &= associationInfo(association).x >= associationFilter(association).right() &&
        associationInfo(association).right() < association.right() - ROW_PAD - 160 &&
        associationTip(association).right() <= association.right() && associationTip(association).bottom() <= association.bottom();
    passOrFail("83 format tags, the info icon, its tip and the four buttons all fit the association card", tags);
    {
        // 维护者 2026-12-01：点左栏「文件关联」后底部四个按钮落在视口外。跳过去之后整张卡片（含按钮）都要在视口里。
        const int jump = scrollTargetFor(layout, Section::Association);
        bool visible = association.y - jump >= 0;
        for (int i = 0; i < 4; ++i) visible &= associationButton(association, i).bottom() - jump <= VIEW_HEIGHT;
        passOrFail("jumping to File associations from the sidebar shows the whole card including its four buttons", visible);
    }
    const auto about = blockRect(Block::About);
    passOrFail("about buttons and both QR codes stay inside the about card",
        aboutButton(about, 0).right() < aboutButton(about, 1).x && aboutButton(about, 1).bottom() <= about.bottom() &&
        aboutQr(about, 1).right() <= about.right() && aboutQr(about, 0).bottom() + 40 <= aboutButton(about, 0).y);
    const auto editors = blockRect(Block::Editors);
    passOrFail("editor name, path and remove controls do not overlap",
        editorName(editors, 2).right() <= editorPath(editors, 2).x && editorPath(editors, 2).right() <= editorRemove(editors, 2).x &&
        editorRemove(editors, 2).bottom() <= editors.bottom() - 40);
    // 维护者 2026-12-01：去掉底部「更改会立即保存 / 完成」那一行，提示放到左栏最下面
    passOrFail("the content view fills the whole height and the saved hint sits at the bottom of the sidebar",
        VIEW_HEIGHT == HEIGHT && SAVED_HINT.right() <= SIDEBAR && SAVED_HINT.bottom() <= HEIGHT &&
        SAVED_HINT.y > navItem(SECTION_COUNT - 1).bottom() && SAVED_HINT.y > resultItem(MAX_RESULTS - 1).bottom());
    passOrFail("search box and all navigation items fit the sidebar",
        SEARCH.right() <= SIDEBAR && navItem(SECTION_COUNT - 1).bottom() <= HEIGHT - 16 && resultItem(MAX_RESULTS - 1).bottom() <= HEIGHT);
    passOrFail("external entries open General, Associations, Shortcuts and About",
        sectionForEntry(0) == Section::General && sectionForEntry(1) == Section::Association &&
        sectionForEntry(2) == Section::Shortcuts && sectionForEntry(3) == Section::About);

    // ---- 搜索 ----
    passOrFail("search matches any language, ignores ASCII case and needs every word",
        matches("主题 Theme 主題", "theme") && matches("主题 Theme 主題", "THE") && matches("主题 Theme 主題", "主题") &&
        matches("右键拖动缩放 Right-drag zoom", "right zoom") && !matches("主题 Theme", "theme x") && !matches("主题", "") && !matches("主题", "   "));

    // ---- 主题对比度（WCAG）----
    bool contrast = true;
    for (const auto* c : { &SettingsTheme::Light, &SettingsTheme::Dark }) {
        contrast &= ContrastRatio::between(c->text, c->card) >= 4.5 && ContrastRatio::between(c->text, c->page) >= 4.5 &&
            ContrastRatio::between(c->text, c->sidebar) >= 4.5 && ContrastRatio::between(c->textMuted, c->card) >= 4.5 &&
            ContrastRatio::between(c->textMuted, c->control) >= 4.5 && ContrastRatio::between(c->textMuted, c->page) >= 4.5 &&
            ContrastRatio::between(c->onAccent, c->accent) >= 4.5 && ContrastRatio::between(c->accent, c->card) >= 3.0 &&
            ContrastRatio::between(c->accent, c->navActive) >= 3.0 && ContrastRatio::between(c->text, c->navActive) >= 4.5 &&
            ContrastRatio::between(c->text, c->highlight) >= 4.5 && ContrastRatio::between(c->text, c->segmentOn) >= 4.5 && ContrastRatio::between(c->text, c->hover) >= 4.5 &&
            ContrastRatio::between(c->scrollThumb, c->page) >= 2.0 && ContrastRatio::between(c->danger, c->hover) >= 3.0;
    }
    passOrFail("settings theme text, accents and controls meet WCAG contrast in light and dark", contrast);
}

void expectExternalEditorConfig() {
    std::vector<ExternalEditorConfig::Entry> editors;
    const auto paintPath = L"C:\\Windows\\System32\\mspaint.exe";
    passOrFail("external editor defaults to the executable name when no custom name is supplied",
        ExternalEditorConfig::defaultName(paintPath) == L"mspaint" &&
        ExternalEditorConfig::resolvedName(L"   ", paintPath) == L"mspaint" &&
        ExternalEditorConfig::add(editors, { L"画图", paintPath }));
    passOrFail("external editor menu labels use a space without parentheses",
        ExternalEditorConfig::menuLabel(editors.front(), UiLanguage::SIMPLIFIED) == L"在 画图" &&
        ExternalEditorConfig::menuLabel(editors.front(), UiLanguage::ENGLISH) == L"Open in 画图" &&
        ExternalEditorConfig::menuLabel(editors.front(), UiLanguage::SIMPLIFIED).find(L'（') ==
            std::wstring::npos &&
        ExternalEditorConfig::menuLabel(editors.front(), UiLanguage::SIMPLIFIED).find(L'(') ==
            std::wstring::npos);

    for (int index = 1; index < 10; ++index) {
        ExternalEditorConfig::add(editors,
            { L"编辑器 " + std::to_wstring(index),
                L"C:\\Editors\\editor" + std::to_wstring(index) + L".exe" });
    }
    passOrFail("external editor settings accept ten user-named applications and reject an eleventh",
        editors.size() == ExternalEditorConfig::MAX_EDITORS &&
        !ExternalEditorConfig::add(editors,
            { L"Too many", L"C:\\Editors\\extra.exe" }));

    passOrFail("selecting an existing editor path updates its custom display name without duplication",
        ExternalEditorConfig::add(editors, { L"日常画图", paintPath }) &&
        editors.size() == ExternalEditorConfig::MAX_EDITORS &&
        editors.front().name == L"日常画图");

    const auto tempDirectory = std::filesystem::temp_directory_path() /
        (L"HuabangImageViewer-ExternalEditors-" + std::to_wstring(GetCurrentProcessId()));
    const auto configFile = tempDirectory / L"huabang-imageviewer.db";
    std::error_code ignored;
    std::filesystem::create_directories(tempDirectory, ignored);
    const bool saved = ExternalEditorConfig::save(configFile.wstring(), editors);
    const auto loaded = ExternalEditorConfig::load(configFile.wstring());
    passOrFail("external editor names and Unicode executable paths persist in the settings file",
        saved && loaded == editors &&
        std::filesystem::file_size(configFile, ignored) > ConfigFile::HEAD_SIZE);

    // 三份配置挤在同一个文件里，谁保存都不能把别人的行抹掉——
    // 这正是 5 个文件并成 3 个之后最容易翻车的地方。
    FileTargetConfig::Model targets;
    FileTargetConfig::addTarget(targets, L"D:\\相册\\精选",
        FileTargetConfig::Operation::Copy);
    FileTargetConfig::addTarget(targets, L"E:\\backup",
        FileTargetConfig::Operation::Move);
    const bool targetsSaved = FileTargetConfig::save(configFile.wstring(), targets);

    RotationStore rotations;
    rotations.setStoragePath(configFile);
    rotations.set(L"D:\\照片\\a 1.png", 1);
    rotations.set(L"D:\\照片\\b.png", 3);
    const bool rotationsSaved = rotations.save();

    // 再存一遍编辑器：它必须把目标和旋转那些行原样带回去
    const bool editorsResaved = ExternalEditorConfig::save(configFile.wstring(), editors);

    RotationStore reloaded;
    reloaded.setStoragePath(configFile);
    const bool rotationsReloaded = reloaded.load();
    const auto targetsReloaded = FileTargetConfig::load(configFile.wstring());
    const auto editorsReloaded = ExternalEditorConfig::load(configFile.wstring());

    passOrFail("editors, copy targets, and rotations share one settings file without clobbering each other",
        targetsSaved && rotationsSaved && editorsResaved && rotationsReloaded &&
        editorsReloaded == editors &&
        targetsReloaded.targets.size() == 2 &&
        targetsReloaded.targets.front() == L"D:\\相册\\精选" &&
        FileTargetConfig::activeTarget(targetsReloaded,
            FileTargetConfig::Operation::Copy) == L"D:\\相册\\精选" &&
        FileTargetConfig::activeTarget(targetsReloaded,
            FileTargetConfig::Operation::Move) == L"E:\\backup" &&
        reloaded.get(L"D:\\照片\\a 1.png") == 1 &&
        reloaded.get(L"D:\\照片\\b.png") == 3);

    // 头 4096 字节是设置结构体，文本区只能追加在后面：
    // 写文本不能把已有的设置抹掉，否则用户一配置编辑器，窗口位置和主题就全丢了。
    std::vector<char> head(static_cast<std::size_t>(ConfigFile::HEAD_SIZE), '\0');
    {
        std::ifstream probe(configFile, std::ios::binary);
        probe.read(head.data(), ConfigFile::HEAD_SIZE);
    }
    for (std::size_t index = 0; index < head.size(); ++index)
        head[index] = static_cast<char>('A' + (index % 26));
    {
        std::fstream writer(configFile, std::ios::binary | std::ios::in | std::ios::out);
        writer.write(head.data(), ConfigFile::HEAD_SIZE);
    }
    const bool editorsAfterHead = ExternalEditorConfig::save(configFile.wstring(), editors);
    std::vector<char> headAfter(static_cast<std::size_t>(ConfigFile::HEAD_SIZE), '\0');
    {
        std::ifstream probe(configFile, std::ios::binary);
        probe.read(headAfter.data(), ConfigFile::HEAD_SIZE);
    }
    passOrFail("writing the text section leaves the fixed-size settings block untouched",
        editorsAfterHead && headAfter == head &&
        ExternalEditorConfig::load(configFile.wstring()) == editors);

    std::filesystem::remove(configFile, ignored);
    std::filesystem::remove(tempDirectory, ignored);

    passOrFail("external editor image argument preserves spaces and Unicode with quotes",
        ExternalEditorConfig::quoteImageArgument(L"D:\\Pictures\\测试 图片.png") ==
            L"\"D:\\Pictures\\测试 图片.png\"");
}

void expectClipboardFile() {
    // 「复制文件」放进剪贴板的 CF_HDROP：DROPFILES 头 + 宽字符路径 + 两个结尾零。错一个字节，
    // 资源管理器和浏览器就当剪贴板里没有文件，粘贴毫无反应，也不报错。
    const std::wstring path = L"D:\\相册\\花棒 2026.jpg";
    const auto data = ClipboardFile::buildDropFiles(path);
    const auto* header = reinterpret_cast<const DROPFILES*>(data.data());
    const auto* text = reinterpret_cast<const wchar_t*>(data.data() + header->pFiles);
    const std::size_t chars = (data.size() - header->pFiles) / sizeof(wchar_t);
    passOrFail("copy-file clipboard data is a wide DROPFILES list holding exactly the image path, double-NUL terminated",
        header->pFiles == sizeof(DROPFILES) && header->fWide && chars == path.size() + 2 &&
        std::wstring(text) == path && text[path.size()] == 0 && text[path.size() + 1] == 0);
}

void expectZoomAnimation() {
    using namespace ZoomAnimation;
    // 粘性流体：两端、单调，以及分析文档第五节的进度表（含 20 毫秒前瞻，1.09 秒和 0.6 秒两种时长）
    bool monotonic = viscousFluid(0) == 0 && viscousFluid(1) == 1 && viscousFluid(-1) == 0 && viscousFluid(2) == 1;
    for (int i = 1; i <= 1000; ++i) monotonic &= viscousFluid(i / 1000.0) >= viscousFluid((i - 1) / 1000.0);
    passOrFail("viscous-fluid easing starts at 0, ends at 1 and never runs backwards", monotonic);
    struct Row { double ms, longDuration, shortDuration; };
    const Row table[] = { {50, .112, .327}, {100, .295, .653}, {150, .507, .822}, {200, .659, .909},
        {300, .836, .976}, {400, .922, .994}, {600, .982, 1.0} };
    bool matches = true;
    for (const auto& r : table) {
        matches &= std::abs(viscousFluid((r.ms + 20) / 1090.0) - r.longDuration) < 0.0015;
        matches &= std::abs(viscousFluid((r.ms + 20) / 600.0) - r.shortDuration) < 0.0015;
    }
    passOrFail("viscous-fluid progress matches the Picasa table (20 ms look-ahead, 1.09 s and 0.6 s)", matches);

    // 轨道：放完落在目标上；第一帧（0 毫秒）已经动了；放完的段并进基准值
    Track track; track.jumpTo(0);
    track.animateTo(10, 0, 0.6);
    bool basics = track.value(0) > 0 && track.value(0) < 0.5 && std::abs(track.value(0.6) - 10) < 1e-9 &&
        track.target() == 10 && !track.finished(0.3) && track.finished(0.59);
    track.prune(0.6);
    basics &= track.idle() && track.value(5) == 10;
    passOrFail("an animation track lands exactly on its target, moves on the first frame and prunes finished segments", basics);

    // 叠加：中途改目标，值和速度都不跳（逐毫秒采样，相邻差不超过整段平均速度的若干倍、且没有反向）
    Track additive; additive.jumpTo(0);
    additive.animateTo(100, 0, 0.6);
    // 新段从「此刻」起算、求值多看 20 毫秒，所以追加那一帧会先走一小步（粘性流体起步慢，约为新增距离的 3.6%）——
    // 这正是「一滚就动」的来源，和 Picasa 一致。其余每一毫秒速度都连续，全程不倒退。
    double previous = additive.value(0), previousStep = 0, worstJump = 0, retargetStep = 0; bool forward = true;
    for (int ms = 1; ms <= 1400; ++ms) {
        const double now = ms / 1000.0;
        const bool retarget = ms == 150 || ms == 260;
        if (ms == 150) additive.animateTo(200, now, 0.6);   // 动画中再滚一格
        if (ms == 260) additive.animateTo(300, now, 0.6);
        const double v = additive.value(now);
        const double step = v - previous;
        forward &= step >= -1e-9;
        if (retarget) retargetStep = std::max(retargetStep, step - previousStep);
        else if (ms > 2 && ms != 151 && ms != 261) worstJump = std::max(worstJump, std::abs(step - previousStep));
        previous = v; previousStep = step;
    }
    passOrFail("retargeting mid-animation never reverses, keeps speed continuous, and its first step is under 5% of the added distance",
        forward && std::abs(additive.value(2) - 300) < 1e-9 && worstJump < 0.1 && retargetStep < 5.0);

    // 滚轮：×1.15 一格；快滚停在「适合窗口 / 100%」；停在吸附点上的那一格被吃掉；慢滚照常越过；夹在上下限内
    const double fit = 0.4, one = 1.0;
    bool wheel = std::abs(nextWheelZoom(1.0, 1, fit, one, false, 0.01, 100) - 1.15) < 1e-12 &&
        std::abs(nextWheelZoom(1.0, -2, fit, one, false, 0.01, 100) - 1 / (1.15 * 1.15)) < 1e-12 &&
        std::abs(nextWheelZoom(1.0, 1.0 / 3, fit, one, false, 0.01, 100) - std::pow(1.15, 1.0 / 3)) < 1e-12;
    wheel &= nextWheelZoom(0.95, 1, fit, one, true, 0.01, 100) == one;          // 快滚跨过 100%：停在 100%
    wheel &= nextWheelZoom(one, 1, fit, one, true, 0.01, 100) == one;            // 正停在 100%：这格吃掉
    wheel &= std::abs(nextWheelZoom(one, 1, fit, one, false, 0.01, 100) - 1.15) < 1e-12;  // 停手再滚：越过
    wheel &= nextWheelZoom(0.42, -1, fit, one, true, 0.01, 100) == fit;          // 缩小方向同样吸附「适合窗口」
    wheel &= nextWheelZoom(90, 3, fit, one, false, 0.01, 100) == 100 && nextWheelZoom(0.011, -3, fit, one, false, 0.01, 100) == 0.01;
    wheel &= nextWheelZoom(0.3, 40, fit, one, true, 0.01, 100) == fit;           // 一次跨过两档：停在近的那档
    passOrFail("wheel zoom steps x1.15 per notch, snaps to fit and 100% while scrolling fast, and stays in range", wheel);

    // 锚点：缩放到任何倍率，锚点下的图片像素都还在原来的屏幕位置
    const int vw = 1200, vh = 800, iw = 3000, ih = 2000;
    const double zoomBase = 65536, zoom0 = 0.3 * zoomBase;
    const double ax = 900, ay = 250;
    const Slide s0{ 37, -12 };
    const double sx = (ax - s0.x - (vw - iw * zoom0 / zoomBase) / 2) * zoomBase / zoom0;
    const double sy = (ay - s0.y - (vh - ih * zoom0 / zoomBase) / 2) * zoomBase / zoom0;
    bool anchored = true;
    for (double z : { 0.3, 0.45, 1.0, 2.7, 0.05 }) {
        const auto s = anchoredSlide(ax, ay, sx, sy, z * zoomBase, zoomBase, vw, vh, iw, ih);
        const double left = s.x + (vw - iw * z) / 2, top = s.y + (vh - ih * z) / 2;
        anchored &= std::abs(left + sx * z - ax) < 1e-6 && std::abs(top + sy * z - ay) < 1e-6;
    }
    anchored &= std::abs(anchoredSlide(ax, ay, sx, sy, zoom0, zoomBase, vw, vh, iw, ih).x - s0.x) < 1e-6;
    passOrFail("anchored zoom keeps the pixel under the anchor at the same screen position at every zoom", anchored);
}

void expectHomeScreenLayout() {
    passOrFail("startup is a code-laid-out functional page without a raster hero image",
        !HomeScreenLayout::USES_LEGACY_JARKVIEWER_DIAGRAM &&
        !HomeScreenLayout::USES_RASTER_HERO_IMAGE &&
        HomeScreenLayout::WIDTH == 500 && HomeScreenLayout::HEIGHT == 372 &&
        HomeScreenLayout::hasSeparatedGuideCards());
    passOrFail("startup open button and settings button stay inside the canvas, settings below the cards",
        HomeScreenLayout::isInside(HomeScreenLayout::OPEN_BUTTON) &&
        HomeScreenLayout::isInside(HomeScreenLayout::SETTINGS_BUTTON) &&
        HomeScreenLayout::OPEN_BUTTON.y < HomeScreenLayout::GUIDE_CARDS.front().y &&
        HomeScreenLayout::GUIDE_CARDS.front().y +
            HomeScreenLayout::GUIDE_CARDS.front().height < HomeScreenLayout::SETTINGS_BUTTON.y &&
        HomeScreenLayout::ASSOCIATION_BUTTON.x + HomeScreenLayout::SETTINGS_BUTTON.x + HomeScreenLayout::SETTINGS_BUTTON.width == HomeScreenLayout::WIDTH &&
        HomeScreenLayout::ASSOCIATION_BUTTON.y == HomeScreenLayout::SETTINGS_BUTTON.y &&
        HomeScreenLayout::VERSION_LINE.y >= HomeScreenLayout::SETTINGS_BUTTON.y + HomeScreenLayout::SETTINGS_BUTTON.height);
    // 内容区设计坐标 → 整张首页按 rendered 画出来时的客户区坐标
    const auto toClient = [](const HomeScreenLayout::Rect& rendered, double ux, double uy) {
        const double cx = HomeScreenLayout::CONTENT_X + ux * HomeScreenLayout::CONTENT_SCALE_NUM / HomeScreenLayout::CONTENT_SCALE_DEN;
        const double cy = HomeScreenLayout::CONTENT_Y + uy * HomeScreenLayout::CONTENT_SCALE_NUM / HomeScreenLayout::CONTENT_SCALE_DEN;
        return std::pair<int, int>{ rendered.x + int(cx * rendered.width / HomeScreenLayout::CANVAS_WIDTH),
                                    rendered.y + int(cy * rendered.height / HomeScreenLayout::CANVAS_HEIGHT) };
    };
    {
        // 维护者 2026-12-01：首页加能直接点的「设置」。按渲染后的矩形（DPI/窗口缩放后）点它的中心要命中，
        // 点打开按钮的中心不能误命中设置。
        const HomeScreenLayout::Rect rendered{ 100, 50, 1350, 960 };
        const auto& b = HomeScreenLayout::SETTINGS_BUTTON;
        const auto& o = HomeScreenLayout::OPEN_BUTTON;
        const auto [sx, sy] = toClient(rendered, b.x + b.width / 2.0, b.y + b.height / 2.0);
        const auto [ox, oy] = toClient(rendered, o.x + o.width / 2.0, o.y + o.height / 2.0);
        passOrFail("the home settings button is hit through a scaled render and does not steal the open button",
            HomeScreenLayout::hitSettingsButton(rendered, sx, sy) && !HomeScreenLayout::hitOpenButton(rendered, sx, sy) &&
            HomeScreenLayout::hitOpenButton(rendered, ox, oy) && !HomeScreenLayout::hitSettingsButton(rendered, ox, oy));
        // 维护者 2026-12-01：首页加「文件关联」一键打开设置的关联一节
        const auto& a = HomeScreenLayout::ASSOCIATION_BUTTON;
        const auto [ax, ay] = toClient(rendered, a.x + a.width / 2.0, a.y + a.height / 2.0);
        passOrFail("the home file-association button is hit on its own and never as settings or open",
            HomeScreenLayout::hitAssociationButton(rendered, ax, ay) && !HomeScreenLayout::hitSettingsButton(rendered, ax, ay) &&
            !HomeScreenLayout::hitOpenButton(rendered, ax, ay) && !HomeScreenLayout::hitAssociationButton(rendered, sx, sy));
    }
    // 维护者 2026-12-01：首页「设置」被底部浮动工具栏压住点不到。首页做成和设置窗口差不多大，
    // 任何 DPI 下设置按钮（整个内容区）都在工具栏和它的悬停显现区上方。
    bool clearOfToolbar = HomeScreenLayout::CANVAS_WIDTH == 900 && HomeScreenLayout::CANVAS_HEIGHT == 640;
    for (int dpi : { 96, 120, 144, 192 }) {
        const auto canvas = HomeScreenLayout::nativeCanvas(dpi);
        const auto place = HomeScreenLayout::contentPlacement(dpi);
        const auto bar = OverlayLayout::toolbarRect(canvas.width, canvas.height, dpi);
        const int settingsBottom = place.y + HomeScreenLayout::scaleForDpi(   // 最下面的版本行也在工具栏上方
            HomeScreenLayout::VERSION_LINE.y + HomeScreenLayout::VERSION_LINE.height, HomeScreenLayout::contentDpi(dpi));
        clearOfToolbar &= settingsBottom <= bar.y - HomeScreenLayout::scaleForDpi(12, dpi) &&
            place.x >= 0 && place.x + place.width <= canvas.width;
    }
    passOrFail("the home page is settings-sized and the toolbar never covers the settings button", clearOfToolbar);
    passOrFail("startup text is generated at native monitor DPI without post-raster enlargement",
        HomeScreenLayout::nativeCanvas(96).width == 900 &&
        HomeScreenLayout::nativeCanvas(96).height == 640 &&
        HomeScreenLayout::nativeCanvas(144).width == 1350 &&
        HomeScreenLayout::nativeCanvas(144).height == 960 &&
        HomeScreenLayout::contentDpi(96) == 124 && HomeScreenLayout::contentDpi(144) == 187);
    {
        const auto& o = HomeScreenLayout::OPEN_BUTTON;
        const HomeScreenLayout::Rect native{ 0, 0, HomeScreenLayout::CANVAS_WIDTH, HomeScreenLayout::CANVAS_HEIGHT };
        const HomeScreenLayout::Rect doubled{ 50, 75, HomeScreenLayout::CANVAS_WIDTH * 2, HomeScreenLayout::CANVAS_HEIGHT * 2 };
        const auto [nx, ny] = toClient(native, o.x + o.width / 2.0, o.y + o.height / 2.0);
        const auto [dx, dy] = toClient(doubled, o.x + o.width / 2.0, o.y + o.height / 2.0);
        passOrFail("startup open button hit target follows native and DPI-scaled rendering",
            HomeScreenLayout::hitOpenButton(native, nx, ny) && HomeScreenLayout::hitOpenButton(doubled, dx, dy) &&
            !HomeScreenLayout::hitOpenButton(doubled, 50 + 8, 75 + 8));
    }
}

void expectTextRendering() {
    passOrFail("logical text size scales continuously with monitor DPI",
        TextRenderingPolicy::scaledPixelSize(18, 96) == 18 &&
        TextRenderingPolicy::scaledPixelSize(18, 120) == 23 &&
        TextRenderingPolicy::scaledPixelSize(18, 144) == 27 &&
        TextRenderingPolicy::scaledPixelSize(18, 192) == 36);
    passOrFail("non-adaptive interface text uses native Windows ClearType",
        TextRenderingPolicy::usesNativeClearType(false, true) &&
        !TextRenderingPolicy::usesNativeClearType(true, true) &&
        !TextRenderingPolicy::usesNativeClearType(false, false));
    passOrFail("glyph antialiasing keeps endpoints and strengthens intermediate coverage",
        TextRenderingPolicy::enhanceCoverage(0) == 0 &&
        TextRenderingPolicy::enhanceCoverage(64) > 64 &&
        TextRenderingPolicy::enhanceCoverage(128) > 128 &&
        TextRenderingPolicy::enhanceCoverage(255) == 255);
    const auto systemFont = SystemFont::findPreferredPath();
    passOrFail("Windows system font replaces the embedded fifteen megabyte font",
        SystemFont::PREFERRED_FILE_NAMES.front() == L"msyh.ttc" &&
        systemFont.has_value() &&
        std::filesystem::is_regular_file(*systemFont));
}

void expectExifValueFormat() {
    using namespace std::string_literals;
    const auto shown = [](const char* tag, const char* raw, uint32_t language = UiLanguage::SIMPLIFIED) {
        const auto value = ExifValueFormat::format(tag, raw, language);
        return value ? *value : "<未翻译>"s;
        };

    // 快门：一秒以内摄影界一律写 1/x。相机写进 EXIF 的分数五花八门，尼康这台
    // 把 1/60 秒存成 10/600，照搬分母就成了「1/600 秒」，差十倍。
    passOrFail("sub-second exposure times read as the shutter speeds photographers use",
        shown("Exif.Photo.ExposureTime", "10/600") == "1/60 s" &&
        shown("Exif.Photo.ExposureTime", "1/125") == "1/125 s" &&
        shown("Exif.Photo.ExposureTime", "3/1000") == "1/333 s");
    // 1/1.6 秒这种慢门取整会变成 1/2，差了三分之一档
    passOrFail("slow shutter speeds keep the fractional stop instead of rounding to 1/2",
        shown("Exif.Photo.ExposureTime", "10/16") == "1/1.6 s");
    passOrFail("exposures of a second or more read as plain seconds",
        shown("Exif.Photo.ExposureTime", "5/1") == "5 s" &&
        shown("Exif.Photo.ExposureTime", "16/10") == "1.6 s" &&
        shown("Exif.Photo.ExposureTime", "30/1") == "30 s");
    // ShutterSpeedValue 是 APEX：秒数 = 2^(-S)
    passOrFail("the APEX shutter speed converts to a real exposure time",
        shown("Exif.Photo.ShutterSpeedValue", "6/1") == "1/64 s" &&
        shown("Exif.Photo.ShutterSpeedValue", "0/1") == "1 s");

    passOrFail("aperture reads as an f-number without a trailing zero",
        shown("Exif.Photo.FNumber", "80/10") == "f/8" &&
        shown("Exif.Photo.FNumber", "28/10") == "f/2.8" &&
        shown("Exif.Photo.FNumber", "18/10") == "f/1.8");
    // ApertureValue 也是 APEX：f = 2^(A/2)
    passOrFail("the APEX aperture value converts to an f-number",
        shown("Exif.Photo.ApertureValue", "6/1") == "f/8" &&
        shown("Exif.Photo.MaxApertureValue", "0/1") == "f/1");

    passOrFail("focal length carries its millimetre unit",
        shown("Exif.Photo.FocalLength", "899/10") == "89.9 mm" &&
        shown("Exif.Photo.FocalLength", "500/10") == "50 mm" &&
        shown("Exif.Photo.FocalLengthIn35mmFilm", "24") == "24 mm");

    // 曝光补偿要带符号，不然看不出偏哪边；三分之一档是相机的常用步进，
    // 折成 0.33 不如保留分数。
    passOrFail("exposure compensation is signed and keeps third-stop fractions",
        shown("Exif.Photo.ExposureBiasValue", "0/10") == "0 EV" &&
        shown("Exif.Photo.ExposureBiasValue", "1/3") == "+1/3 EV" &&
        shown("Exif.Photo.ExposureBiasValue", "-2/3") == "-2/3 EV" &&
        shown("Exif.Photo.ExposureBiasValue", "1/1") == "+1 EV" &&
        shown("Exif.Photo.ExposureBiasValue", "33/100") == "+0.33 EV");

    passOrFail("enumerated EXIF fields read as words in all three languages",
        shown("Exif.Photo.WhiteBalance", "0") == "自动" &&
        shown("Exif.Photo.WhiteBalance", "0", UiLanguage::ENGLISH) == "Auto" &&
        shown("Exif.Photo.WhiteBalance", "0", UiLanguage::TRADITIONAL) == "自動" &&
        shown("Exif.Image.Orientation", "1") == "正常" &&
        shown("Exif.Image.Orientation", "6") == "顺时针 90°" &&
        shown("Exif.Photo.MeteringMode", "5") == "多分区测光" &&
        shown("Exif.Photo.ExposureProgram", "3") == "光圈优先" &&
        shown("Exif.Photo.ColorSpace", "1") == "sRGB" &&
        shown("Exif.Photo.SceneCaptureType", "1") == "风景");

    // 闪光灯是位域，不是枚举
    passOrFail("the flash bit field reads as whether it fired and in which mode",
        shown("Exif.Photo.Flash", "16") == "未闪光，强制关闭" &&
        shown("Exif.Photo.Flash", "25") == "已闪光，自动" &&
        shown("Exif.Photo.Flash", "32") == "无闪光灯" &&
        shown("Exif.Photo.Flash", "0") == "未闪光" &&
        shown("Exif.Photo.Flash", "89") == "已闪光，自动，防红眼");

    // 规范之外的取值不猜：厂商私有扩展按自己的表编号，照着规范翻会翻出错的词，
    // 而错的词比一个数字更误导人。
    passOrFail("values outside the specification are left alone instead of guessed",
        shown("Exif.Photo.WhiteBalance", "7") == "<未翻译>" &&
        shown("Exif.Image.Orientation", "0") == "<未翻译>" &&
        shown("Exif.Image.Orientation", "9") == "<未翻译>");
    passOrFail("unknown tags and malformed rationals fall back to the generic display",
        shown("Exif.Nikon3.Quality", "3") == "<未翻译>" &&
        shown("Exif.Photo.FNumber", "80/0") == "<未翻译>" &&
        shown("Exif.Photo.FNumber", "abc") == "<未翻译>" &&
        shown("Exif.Photo.ExposureTime", "") == "<未翻译>" &&
        shown("Exif.Photo.FocalLength", "1/2/3") == "<未翻译>");

    // 分母为 0 不是「整数」，是坏数据——当成整数会把 80/0 显示成 f/80
    passOrFail("a zero denominator is rejected rather than treated as a whole number",
        !ExifValueFormat::parseRational("5/0").has_value() &&
        ExifValueFormat::parseRational("5")->denominator == 1 &&
        ExifValueFormat::parseRational("-3/2")->numerator == -3);
}

void expectImageInfoPresentation() {
    constexpr std::string_view rawInfo =
        "路径: C:\\Pictures\\这是一个非常长而且必须完整换行显示的图片文件名_sample.png\n"
        "大小: 103.0 KiB\n"
        "分辨率: 671x477\n"
        "原始日期时间: 2026-08-28 10:20:30\n"
        "型号: Sample Camera\n"
        "制造商: Sample Maker\n"
        "镜头型号: 24-70mm\n"
        "曝光时间: 1/125 s\n"
        "光圈值: F2.8\n"
        "ISO感光度: 200\n"
        "白平衡: 自动\n"
        "色彩空间: sRGB\n"
        "Xmp.xmp.CreatorTool: Microsoft Windows Photo Viewer with a deliberately long creator name\n"
        "Xmp.xmpMM.InstanceID: uuid:faf5bdd5-ba3d-11da-ad31-d33d75182f1b\n"
        "Exif.Photo.MakerNote: private binary payload\n";
    const auto model = ImageInfoPresentation::build(rawInfo, UiLanguage::SIMPLIFIED, "RGBA · 32bpp");

    passOrFail("full image information preserves the complete filename path and color mode",
        model.basic.size() == 6 &&
        model.basic[0].label == "文件名" &&
        model.basic[0].value == "这是一个非常长而且必须完整换行显示的图片文件名_sample.png" &&
        model.basic[1].label == "路径" && model.basic[1].value.starts_with("C:\\Pictures\\") &&
        model.basic[2].value == "PNG" && model.basic[3].value == "103.0 KiB" &&
        model.basic[4].value == "671 × 477 px" && model.basic[5].value == "RGBA · 32bpp");
    const auto compact = ImageInfoPresentation::compactRows(model, UiLanguage::SIMPLIFIED);
    passOrFail("compact image information follows the five-field reference order",
        compact.size() == 5 && compact[0].label == "格式" &&
        compact[1].label == "文件大小" && compact[2].label == "分辨率" &&
        compact[3].label == "色彩" && compact[4].label == "文件名");
    passOrFail("image information keeps all selected useful metadata and omits MakerNote noise",
        model.details.size() > 6 &&
        std::ranges::none_of(model.details, [](const ImageInfoPresentation::Row& row) {
            return row.label.contains("MakerNote") || row.value.contains("MakerNote");
            }));
    const std::string longValue = compact.back().value;
    const auto wrapped = ImageInfoPresentation::wrapUtf8(longValue, 18);
    std::string restored;
    for (const auto& line : wrapped)
        restored += line;
    passOrFail("long UTF-8 image information wraps without ellipsis truncation or hidden bytes",
        wrapped.size() > 1 && restored == longValue &&
        ImageInfoPresentation::joinWrappedLines(wrapped).find("...") == std::string::npos);
    passOrFail("image information uses twelve-pixel compact and full cards",
        ImageInfoPresentation::LOGICAL_FONT_SIZE == 12 &&
        ImageInfoPresentation::LOGICAL_COMPACT_PANEL_WIDTH == 288 &&
        ImageInfoPresentation::LOGICAL_FULL_PANEL_WIDTH == 340);
    passOrFail("image information scrolling clamps at both content boundaries",
        ImageInfoPresentation::clampScrollOffset(800, 300, -20) == 0 &&
        ImageInfoPresentation::clampScrollOffset(800, 300, 240) == 240 &&
        ImageInfoPresentation::clampScrollOffset(800, 300, 900) == 500);

    // 完整面板此前也被 400 逻辑像素的上限卡住：880 高的窗口里它只占左下角一小块，
    // 「照片信息」刚露出标题就到底，相机/光圈/快门要滚好几次才看得见，而窗口
    // 还空着四百多像素。现在它跟着可用高度长，紧凑面板仍保持小卡片不变。
    constexpr int kCompactLimit = ImageInfoPresentation::LOGICAL_COMPACT_MAX_HEIGHT;
    passOrFail("the full information panel grows with the window instead of stopping at a fixed height",
        ImageInfoPresentation::maxPanelHeight(
            ImageInfoPresentation::Mode::Full, 848, kCompactLimit) == 848 &&
        ImageInfoPresentation::maxPanelHeight(
            ImageInfoPresentation::Mode::Full, 220, kCompactLimit) == 220);
    passOrFail("the compact information card stays a corner card however tall the window is",
        ImageInfoPresentation::maxPanelHeight(
            ImageInfoPresentation::Mode::Compact, 848, kCompactLimit) == kCompactLimit &&
        ImageInfoPresentation::maxPanelHeight(
            ImageInfoPresentation::Mode::Compact, 220, kCompactLimit) == 220);
    passOrFail("a window too short for any panel yields no panel instead of a negative height",
        ImageInfoPresentation::maxPanelHeight(
            ImageInfoPresentation::Mode::Full, 0, kCompactLimit) == 0 &&
        ImageInfoPresentation::maxPanelHeight(
            ImageInfoPresentation::Mode::Compact, -40, kCompactLimit) == 0);
}

void expectWindowTitlePresentation() {
    const auto title = WindowTitlePresentation::build({
        .current = 3,
        .total = 16,
        .zoomPercent = 125,
        .pixelWidth = 1514,
        .pixelHeight = 857,
        .fileSize = L"1.6 MiB",
        .fileName = L"gpu心智图.png",
        });
    passOrFail("window title reads position, name, pixels with size, then zoom",
        title == L"[03/16] gpu心智图.png 1514x857(1.6MB) 125%");

    // 序号补零对齐：标题栏是比例字体，补空格照样跳，只有补零宽度才固定。
    const auto padded = WindowTitlePresentation::build({
        .current = 8, .total = 22, .zoomPercent = 110,
        .pixelWidth = 671, .pixelHeight = 477,
        .fileSize = L"108.0 KiB",
        .fileName = L"PixPin_2026-07-14_17-12-54.png",
        });
    passOrFail("single-digit position is zero padded to the width of the total",
        padded == L"[08/22] PixPin_2026-07-14_17-12-54.png 671x477(108.0KB) 110%");

    // 状态和旋转排在最后：它们时有时无，夹在中间会把后面的字段整体推走。
    const auto decorated = WindowTitlePresentation::build({
        .state = L"暂停",
        .current = 3, .total = 4, .zoomPercent = 100,
        .pixelWidth = 64, .pixelHeight = 64,
        .fileSize = L"2.3 KiB",
        .fileName = L"a.gif",
        .rotation = L"右转 90°",
        });
    passOrFail("optional state and rotation trail the fixed fields",
        decorated == L"[3/4] a.gif 64x64(2.3KB) 100% 暂停 右转 90°");

    passOrFail("file size drops the space and the IEC i",
        WindowTitlePresentation::compactSize(L"1.6 MiB") == L"1.6MB" &&
        WindowTitlePresentation::compactSize(L"980 KiB") == L"980KB" &&
        WindowTitlePresentation::compactSize(L"12 Bytes") == L"12Bytes");
}

void expectFileTargetConfig() {
    using namespace FileTargetConfig;

    Model model;
    addTarget(model, LR"(D:\photos\精选)", Operation::Copy);
    addTarget(model, LR"(D:\photos\废片)", Operation::Move);
    passOrFail("copy and move keep independent default target folders",
        model.targets.size() == 2 && model.copyActive == 0 && model.moveActive == 1 &&
        activeTarget(model, Operation::Copy) == LR"(D:\photos\精选)" &&
        activeTarget(model, Operation::Move) == LR"(D:\photos\废片)");

    // 同一个位置再加一次不该多出一条，只是把它切回当前
    addTarget(model, LR"(d:/photos/精选)", Operation::Move);
    passOrFail("re-adding an existing target only switches that operation",
        model.targets.size() == 2 && model.copyActive == 0 && model.moveActive == 0);

    for (int index = 0; index < 4; ++index)
        addTarget(model, L"D:\\photos\\第" + std::to_wstring(index), Operation::Copy);
    passOrFail("the target list is capped at five without evicting the other default",
        model.targets.size() == MAX_TARGETS &&
        activeTarget(model, Operation::Move) == LR"(D:\photos\精选)");

    Model pinned;
    addTarget(pinned, L"C:\\Desktop\\01", Operation::Copy);
    addTarget(pinned, L"C:\\Desktop\\02", Operation::Move);
    for (int index = 0; index < 10; ++index)
        addTarget(pinned, L"D:\\recent\\" + std::to_wstring(index), Operation::Move);
    passOrFail("a fixed copy folder survives repeated changes to move history",
        pinned.targets.size() == MAX_TARGETS &&
        activeTarget(pinned, Operation::Copy) == L"C:\\Desktop\\01" &&
        activeTarget(pinned, Operation::Move) == L"D:\\recent\\9");

    // 删掉当前之前的一项，当前指向的那个位置要跟着往前挪，不能指到别人身上
    Model shifting;
    addTarget(shifting, L"A", Operation::Copy);
    addTarget(shifting, L"B", Operation::Move);
    addTarget(shifting, L"C", Operation::Copy);
    setActive(shifting, 2, Operation::Move);
    removeTarget(shifting, 0);
    passOrFail("removing an earlier target keeps both defaults on the same folders",
        shifting.targets.size() == 2 &&
        activeTarget(shifting, Operation::Copy) == L"C" &&
        activeTarget(shifting, Operation::Move) == L"C");
    removeTarget(shifting, 1);
    passOrFail("removing the current targets falls back to the last folder",
        shifting.targets.size() == 1 &&
        activeTarget(shifting, Operation::Copy) == L"B" &&
        activeTarget(shifting, Operation::Move) == L"B");
    removeTarget(shifting, 0);
    passOrFail("an empty list reports no copy or move target",
        !hasTarget(shifting, Operation::Copy) &&
        !hasTarget(shifting, Operation::Move) &&
        activeTarget(shifting, Operation::Copy).empty() &&
        activeTarget(shifting, Operation::Move).empty());

    const auto legacy = loadFrom({ "TargetCount=2", "TargetActive=1",
        "Target0=C:\\old", "Target1=D:\\shared" });
    passOrFail("the old shared target migrates to both independent defaults",
        activeTarget(legacy, Operation::Copy) == L"D:\\shared" &&
        activeTarget(legacy, Operation::Move) == L"D:\\shared");

    passOrFail("the menu shows the folder name, not the whole path",
        displayName(LR"(D:\photos\精选)") == L"精选" &&
        displayName(LR"(D:\photos\精选\)") == L"精选");

    // 目标里已有同名文件时让路，绝不覆盖
    const std::vector<std::wstring> existing{ L"a.png", L"a (2).png" };
    const auto exists = [&](const std::wstring& name) {
        return std::find(existing.begin(), existing.end(), name) != existing.end();
    };
    passOrFail("a colliding name steps aside instead of overwriting",
        uniqueFileName(L"a.png", exists) == L"a (3).png" &&
        uniqueFileName(L"b.png", exists) == L"b.png");
    passOrFail("a name without an extension still gets a numbered suffix",
        uniqueFileName(L"README", exists) == L"README" &&
        uniqueFileName(L"a", [](const std::wstring& name) { return name == L"a"; }) == L"a (2)");
    // 一万个候选名全被占（几乎不可能，但不能因此死循环）：放弃并退回原名，
    // 交给上层的复制调用去报错，而不是在这里转到天荒地老。
    passOrFail("an impossible collision gives up instead of looping forever",
        uniqueFileName(L"a.png", [](const std::wstring&) { return true; }) == L"a.png");
}

void expectOperationToast() {
    using namespace OperationToast;

    passOrFail("copy, move, and recycle feedback share the operation-toast text policy",
        success(Action::Copy, L"01", UiLanguage::SIMPLIFIED) == L"已复制到 01" &&
        success(Action::Move, L"02", UiLanguage::SIMPLIFIED) == L"已移动到 02" &&
        success(Action::Recycle, L"sample.png", UiLanguage::SIMPLIFIED) ==
            L"sample.png，已移至回收站");
    passOrFail("recycle feedback includes the filename in all three UI languages",
        success(Action::Recycle, L"sample.png", UiLanguage::ENGLISH) ==
            L"sample.png moved to the Recycle Bin" &&
        success(Action::Recycle, L"sample.png", UiLanguage::TRADITIONAL) ==
            L"sample.png，已移至資源回收筒");

    const auto normal = place(800, 600, 96, 180, false);
    const auto longName = place(320, 200, 96, 2000, false);
    const auto highDpi = place(640, 400, 192, 4000, true);
    passOrFail("long filename Toasts stay centered and visible in narrow high-DPI windows",
        normal.x == 297 && normal.y == 14 && normal.width == 206 &&
        !longName.empty() && longName.x == 8 && longName.width == 304 &&
        !highDpi.empty() && highDpi.x == 16 && highDpi.width == 608 && highDpi.y == 100 &&
        place(40, 20, 96, 2000, false).empty());
    const std::wstring longText = success(Action::Recycle,
        L"sample-with-a-very-long-camera-filename-20261009.png", UiLanguage::SIMPLIFIED);
    const auto fitted = fitText(longText, 40,
        [](const std::wstring& value) { return static_cast<int>(value.size()); });
    passOrFail("long Toast text retains the filename prefix and operation-result suffix",
        fitted.size() <= 40 && fitted.starts_with(L"sample-") &&
        fitted.ends_with(L".png，已移至回收站") && fitted.find(L"…") != std::wstring::npos &&
        fitText(L"sample.png", 20,
            [](const std::wstring& value) { return static_cast<int>(value.size()); }) == L"sample.png");
}

void expectFullscreenInfoBar() {
    {ImageInfoPresentation::Model model;model.basic={{"檔案名稱","picture.png"},{"檔案大小","25 KiB"},{"解析度","100 × 200 px"}};model.fileDate="2026-10-26 10:20:30";
        passOrFail("纯文字信息固定名称大小日期分辨率顺序且支持繁体",ImageInfoPresentation::textOnlyRows(model)==std::vector<std::string>{"picture.png","25 KiB","2026-10-26 10:20:30","100 × 200 px"});}
    for(int dpi:{96,144,192,288}){const int measured=300*dpi/96;const auto r=FullscreenInfoBar::place(3840,2160,dpi,FullscreenInfoBar::measuredTextWidth(measured,dpi));
        passOrFail("高DPI标题预留完整物理宽度，不误裁倍率末尾百分号",r.width-2*FullscreenInfoBar::scaled(FullscreenInfoBar::LOGICAL_PADDING_X,dpi)>=measured+1);}
    // 信息条贴左上角，宽度跟着文字走，但最宽不超过画布一半——再长就横穿整个画面。
    const auto narrow = FullscreenInfoBar::place(1920, 1080, 96, 300);
    passOrFail("fullscreen info bar hugs the top-left corner",
        narrow.x == 12 && narrow.y == 12 && narrow.width == 320 && narrow.height == 26);
    const auto clamped = FullscreenInfoBar::place(1920, 1080, 96, 4000);
    passOrFail("a very long title is capped at three quarters of the canvas width",
        clamped.width == 1440);
    {
        // 维护者 2026-12-01：信息条末尾的倍率被省略成「100...」。放不下时只省略文件名中间，序号、尺寸、倍率完整。
        const std::wstring name = L"gpu矩阵乘计算模型心智图_2026-07-15_15-13-01.png";
        const std::wstring title = L"[05/31] " + name + L" 1514x857(1.6MB) 100%";
        const auto shortTitle = FullscreenInfoBar::shortenFileName(title, name, 12);
        passOrFail("a long file name is shortened in the middle while index, size and zoom stay whole",
            shortTitle.starts_with(L"[05/31] gpu") && shortTitle.ends_with(L".png 1514x857(1.6MB) 100%") &&
            shortTitle.find(L"\u2026") != std::wstring::npos && shortTitle.size() < title.size() &&
            FullscreenInfoBar::shortenFileName(title, name, name.size()) == title &&
            FullscreenInfoBar::shortenFileName(title, L"other.png", 5) == title);
    }
    passOrFail("the bar disappears in a window too small to hold it",
        FullscreenInfoBar::place(40, 40, 96, 300).empty());
    // 「实况」标记同在左上角，显示信息条时要整体让开一行，否则两者叠在一起。
    passOrFail("the live badge steps down only while the info bar shows",
        FullscreenInfoBar::badgeTopOffset(true, 96) == 32 &&
        FullscreenInfoBar::badgeTopOffset(false, 96) == 0 &&
        FullscreenInfoBar::badgeTopOffset(true, 192) == 64);
}

// 图片信息浮动面板（维护者 2026-12-01，参考 QuickView）：整行点复制、文件名行复制完整路径、标题右边复制全部、
// 标题栏可拖、位置记住且总能抓回来。
static ImageInfoPresentation::Model sampleInfoModel(uint32_t language) {
    return ImageInfoPresentation::build(
        "路径: D:\\照片\\2026\\IMG_0001.JPG\n大小: 3.2 MB\n分辨率: 4000x3000\n型号: Canon EOS R5\n光圈值: f/2.8\n"
        "Xmp.xmpMM.InstanceID: xmp.iid:7f3c2a90-1b2c-4d5e-8f90-0a1b2c3d4e5f",
        language, "RGB · 24bpp", "sRGB", 92);
}
static InfoPanelLayout::Content sampleInfoContent(uint32_t language, bool withHistogram) {
    ImageHistogram::Bins bins;
    for (int i = 0; i < 256; ++i) { bins.red[i] = i; bins.green[i] = 255 - i; bins.blue[i] = (i * 7) % 200; bins.luma[i] = 128 + (i % 50); }
    bins.sampled = 1000;
    auto model = sampleInfoModel(language);
    model.fileDate = "2026-12-01 10:20:30";
    return InfoPanelLayout::fromModel(model, language, L"D:\\照片\\2026\\IMG_0001.JPG", withHistogram ? &bins : nullptr);
}

void expectInfoPanel() {
    using namespace InfoPanelLayout;
    const auto content = sampleInfoContent(0, true);
    passOrFail("info panel: sections are basic, histogram, photo metadata in that order",
        content.sections.size() == 3 && content.sections[0].title == L"基本信息" &&
        content.sections[1].histogram && content.sections[1].entries.empty() && content.sections[2].title == L"照片信息");
    const auto& basic = content.sections[0].entries;
    const auto name = std::ranges::find_if(basic, [](const Entry& e) { return e.label == L"文件名"; });
    passOrFail("info panel: the file-name row shows the name but copies the full path",
        name != basic.end() && name->value == L"IMG_0001.JPG" && copyTextOf(*name) == L"D:\\照片\\2026\\IMG_0001.JPG");
    const auto size = std::ranges::find_if(basic, [](const Entry& e) { return e.label == L"文件大小"; });
    passOrFail("info panel: an ordinary row copies its own value",
        size != basic.end() && copyTextOf(*size) == L"3.2 MB");
    passOrFail("info panel: the modified time is listed with the basics",
        std::ranges::any_of(basic, [](const Entry& e) { return e.label == L"修改时间" && e.value == L"2026-12-01 10:20:30"; }));
    const auto all = copyAllText(content);
    passOrFail("info panel: copy-all lists every row as label: value and skips the histogram",
        all.find(L"文件名: IMG_0001.JPG\r\n") != std::wstring::npos && all.find(L"相机: Canon EOS R5\r\n") != std::wstring::npos &&
        all.find(L"直方图") == std::wstring::npos && all.find(L"\r\n\r\n") != std::wstring::npos);
    passOrFail("info panel: English and Traditional Chinese labels follow the UI language",
        sampleInfoContent(1, false).sections[0].title == L"Basic" && sampleInfoContent(2, false).title == L"影像資訊" &&
        sampleInfoContent(1, false).sections.size() == 2);

    // 布局与命中
    std::vector<int> heights;
    for (const auto& s : content.sections) for (std::size_t i = 0; i < s.entries.size(); ++i) heights.push_back(30);
    const auto items = stack(content, heights, 96);
    const int w = scaled(WIDTH, 96), h = 400;
    bool ordered = true;
    for (std::size_t i = 1; i < items.size(); ++i) ordered = ordered && items[i].y >= items[i - 1].y + items[i - 1].height;
    passOrFail("info panel: stacked items never overlap", ordered && contentHeight(items, 96) > items.back().y);
    const RECT close = closeButton(w, 96), copy = copyAllButton(w, 96);
    passOrFail("info panel: copy-all sits just left of close, both inside the title bar",
        copy.right <= close.left && close.right <= w && close.top >= 0 && close.bottom <= HEADER && copy.top == close.top);
    passOrFail("info panel: the title bar drags, its buttons do not",
        hitTest(items, w, h, 96, 0, 30, 20).kind == Hit::Kind::Caption &&
        hitTest(items, w, h, 96, 0, (close.left + close.right) / 2, 20).kind == Hit::Kind::Close &&
        hitTest(items, w, h, 96, 0, (copy.left + copy.right) / 2, 20).kind == Hit::Kind::CopyAll);
    const auto firstRow = std::ranges::find_if(items, [](const Item& i) { return i.kind == Item::Kind::Row; });
    const int rowY = HEADER + firstRow->y + firstRow->height / 2;
    const auto hit = hitTest(items, w, h, 96, 0, w / 2, rowY);
    passOrFail("info panel: clicking anywhere across a row hits that row (label side too)",
        hit.kind == Hit::Kind::Row && hit.item == static_cast<int>(firstRow - items.begin()) &&
        hitTest(items, w, h, 96, 0, PADDING + 4, rowY).kind == Hit::Kind::Row);
    const auto histogramItem = std::ranges::find_if(items, [](const Item& i) { return i.kind == Item::Kind::Histogram; });
    passOrFail("info panel: section titles and the histogram are not clickable rows",
        hitTest(items, w, h, 96, 0, w / 2, HEADER + items[0].y + 2).kind == Hit::Kind::None &&
        histogramItem != items.end() && hitTest(items, w, h, 96, 0, w / 2, HEADER + histogramItem->y + 10).kind == Hit::Kind::None);
    const auto scrolled = hitTest(items, w, h, 96, firstRow->height, w / 2, rowY);
    passOrFail("info panel: scrolling shifts which row is under the cursor",
        scrolled.kind == Hit::Kind::Row && scrolled.item != hit.item);
    passOrFail("info panel: scroll stays within content",
        clampScroll(-5, 500, 300) == 0 && clampScroll(900, 500, 300) == 200 && clampScroll(50, 200, 300) == 0);

    // 位置：可以挂在屏幕边上，但标题栏总能抓到
    const RECT work{ 0, 0, 1920, 1040 };
    const RECT inside = clampToWorkArea({ 100, 100, 440, 600 }, work, 96);
    const RECT farRight = clampToWorkArea({ 5000, 100, 5340, 600 }, work, 96);
    const RECT farLeft = clampToWorkArea({ -5000, -300, -4660, 200 }, work, 96);
    const RECT low = clampToWorkArea({ 100, 2000, 440, 2500 }, work, 96);
    passOrFail("info panel: a position on screen is kept as is", inside.left == 100 && inside.top == 100);
    passOrFail("info panel: off-screen positions come back with the title bar grabbable",
        farRight.left == 1920 - MIN_VISIBLE && farLeft.right == MIN_VISIBLE && farLeft.top == 0 &&
        low.top == 1040 - HEADER && farRight.right - farRight.left == 340 && low.bottom - low.top == 500);
    passOrFail("info panel: saved positions parse strictly",
        parsePosition("120,-40").has_value() && parsePosition("120,-40")->x == 120 && parsePosition("120,-40")->y == -40 &&
        !parsePosition("12").has_value() && !parsePosition("a,b").has_value() && !parsePosition("1,2x").has_value() &&
        !parsePosition("999999,0").has_value());
    {
        const auto file = std::filesystem::temp_directory_path() / L"huabang-info-panel-config.db";
        std::filesystem::remove(file);
        ConfigFile::writeLines(file.wstring(), { "reader.pair.abc=1", "Name0=Paint" });
        const bool saved = savePosition(file.wstring(), { 640, 220 }) && savePosition(file.wstring(), { 700, 230 });
        const auto lines = ConfigFile::readLines(file.wstring());
        const auto loaded = loadPosition(file.wstring());
        passOrFail("info panel: the position is saved once, other modules' lines survive",
            saved && loaded && loaded->x == 700 && loaded->y == 230 &&
            std::ranges::count_if(lines, [](const std::string& l) { return l.starts_with("infoPanel.pos="); }) == 1 &&
            std::ranges::find(lines, std::string("reader.pair.abc=1")) != lines.end() &&
            std::ranges::find(lines, std::string("Name0=Paint")) != lines.end());
        std::filesystem::remove(file);
    }
    passOrFail("info panel: the copy toast shortens long values",
        toastText(L"已复制：", L"short") == L"已复制：short" &&
        toastText(L"已复制：", std::wstring(60, L'a')).size() == 4 + 28 + 1);

    // 离屏渲染：底色不透明、按主题、文字真的画上了
    InfoPanelWindow panel;
    for (const bool dark : { false, true }) {
        const auto image = panel.renderOffscreen(content, dark, 96);
        const auto& theme = SettingsTheme::get(dark);
        const auto at = [&](int x, int y) { const auto p = image.at<cv::Vec4b>(y, x); return 0xFF000000u | (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | p[0]; };
        int textPixels = 0;
        for (int y = HEADER; y < image.rows; ++y)
            for (int x = PADDING + LABEL + GAP; x < image.cols - PADDING; ++x)
                if (ContrastRatio::between(at(x, y), theme.card) > 3.0) ++textPixels;
        passOrFail(std::string("info panel renders opaque on the ") + (dark ? "dark" : "light") + " card with readable text",
            !image.empty() && image.cols == WIDTH && at(image.cols / 2, HEADER + 3) == theme.card && textPixels > 500 &&
            ContrastRatio::between(theme.text, theme.card) >= 4.5 && ContrastRatio::between(theme.textMuted, theme.card) >= 4.5);
    }
}

// 图上浮层统一令牌（docs/规范/统一界面设计.md 第三批）：92% 深色底压在纯白、纯黑照片上，浅色字都要 ≥ 4.5:1
void expectOverlayTheme() {
    const auto over = [](uint32_t overlay, uint32_t photo) { return ImageInfoPresentation::blendBgra(photo, overlay); };
    bool readable = true;
    for (const uint32_t photo : { 0xFFFFFFFFu, 0xFF000000u, 0xFFFFE600u, 0xFF808080u })
        readable = readable && ContrastRatio::between(OverlayTheme::TEXT, over(OverlayTheme::SURFACE, photo)) >= 4.5 &&
            ContrastRatio::between(OverlayTheme::TEXT, over(OverlayTheme::SURFACE_HOVER, photo)) >= 4.5 &&
            ContrastRatio::between(OverlayTheme::TEXT, over(OverlayTheme::SUCCESS, photo)) >= 4.5;
    passOrFail("overlay text stays readable on white, black, yellow and grey photos", readable);
    passOrFail("overlay surfaces are at least 92% opaque", (OverlayTheme::SURFACE >> 24) >= 0xEB && (OverlayTheme::SUCCESS >> 24) >= 0xEB);
    passOrFail("the layer dock now takes its colors from the shared theme",
        PsdDockStyle::background(false) == SettingsTheme::Light.card && PsdDockStyle::accent(true) == SettingsTheme::Dark.accent);
}

void expectWheelInput() {
    for(uint32_t flags:{WheelInput::ALT_FLAG,WheelInput::ALT_FLAG|WheelInput::CONTROL_FLAG,
        WheelInput::ALT_FLAG|WheelInput::SHIFT_FLAG,WheelInput::ALT_FLAG|WheelInput::CONTROL_FLAG|WheelInput::SHIFT_FLAG}) {
        const auto expected=(flags&WheelInput::CONTROL_FLAG)?WheelInput::Intent::PanVertical:
            (flags&WheelInput::SHIFT_FLAG)?WheelInput::Intent::PanHorizontal:WheelInput::Intent::NextImage;
        passOrFail("滚轮优先级Ctrl大于Shift大于Alt，旧组合行为不变",WheelInput::resolveDefault(flags,-120,40).intent==expected);
    }
    for(int dpi:{96,144,192,288})for(int width:{320,800,1920}){
        const auto r=OverlayLayout::readerToggleRect(width,900,dpi),layer=OverlayLayout::layerButtonRect(width,900,dpi);
        const auto bar=OverlayLayout::toolbarRect(width,900,dpi);
        passOrFail("阅读按钮完整可见且不与图层或主工具栏重叠",r.x>=0&&r.x+r.width<=width&&r.y>=0&&
            r.y+r.height<=bar.y&&r.x+r.width<=layer.x);
    }

    constexpr int panStep = 96;
    passOrFail("ordinary wheel zooms in or out by default",
        WheelInput::resolveDefault(0, 120, panStep).intent == WheelInput::Intent::ZoomIn &&
        WheelInput::resolveDefault(0, -120, panStep).intent == WheelInput::Intent::ZoomOut);
    passOrFail("Ctrl wheel pans the image vertically by default",
        WheelInput::resolveDefault(WheelInput::CONTROL_FLAG, 120, panStep).intent == WheelInput::Intent::PanVertical &&
        WheelInput::resolveDefault(WheelInput::CONTROL_FLAG, 120, panStep).verticalDelta == panStep &&
        WheelInput::resolveDefault(WheelInput::CONTROL_FLAG, -120, panStep).verticalDelta == -panStep);
    passOrFail("Shift wheel pans the image horizontally by default",
        WheelInput::resolveDefault(WheelInput::SHIFT_FLAG, 120, panStep).intent == WheelInput::Intent::PanHorizontal &&
        WheelInput::resolveDefault(WheelInput::SHIFT_FLAG, 120, panStep).horizontalDelta == panStep &&
        WheelInput::resolveDefault(WheelInput::SHIFT_FLAG, -120, panStep).horizontalDelta == -panStep);
    passOrFail("Ctrl takes priority when Ctrl and Shift are both held",
        WheelInput::resolveDefault(WheelInput::CONTROL_FLAG | WheelInput::SHIFT_FLAG, 120, panStep).intent ==
            WheelInput::Intent::PanVertical);
    passOrFail("wheel actions can be remapped without changing direction semantics",
        WheelInput::resolve(0, 120, panStep,
            ShortcutConfig::WheelAction::SwitchImage,
            ShortcutConfig::WheelAction::PanHorizontal,
            ShortcutConfig::WheelAction::Zoom).intent == WheelInput::Intent::PreviousImage &&
        WheelInput::resolve(WheelInput::CONTROL_FLAG, -120, panStep,
            ShortcutConfig::WheelAction::SwitchImage,
            ShortcutConfig::WheelAction::PanHorizontal,
            ShortcutConfig::WheelAction::Zoom).horizontalDelta == -panStep);
    passOrFail("zero wheel delta does not enqueue an action",
        WheelInput::resolveDefault(WheelInput::CONTROL_FLAG | WheelInput::SHIFT_FLAG, 0, panStep).intent ==
            WheelInput::Intent::Default);
    for (bool horizontal : {false, true}) {
        const auto plain = WheelInput::resolveReader(0, -120, panStep, horizontal,
            ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[0], ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[1],
            ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[2]);
        const auto cross = WheelInput::resolveReader(WheelInput::SHIFT_FLAG, -120, panStep, horizontal,
            ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[0], ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[1],
            ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[2]);
        passOrFail("reading wheel follows the reading axis and Shift follows the other axis",
            plain.intent == (horizontal ? WheelInput::Intent::PanHorizontal : WheelInput::Intent::PanVertical) &&
            cross.intent == (horizontal ? WheelInput::Intent::PanVertical : WheelInput::Intent::PanHorizontal) &&
            (horizontal ? plain.horizontalDelta : plain.verticalDelta) == -panStep);
        passOrFail("reading Ctrl wheel zooms independently of orientation and single-image defaults",
            WheelInput::resolveReader(WheelInput::CONTROL_FLAG | WheelInput::SHIFT_FLAG, 120, panStep, horizontal,
                ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[0], ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[1],
                ShortcutConfig::DEFAULT_READER_WHEEL_ACTIONS[2]).intent == WheelInput::Intent::ZoomIn);
    }
}

void expectShortcutConfig() {
    std::array<uint32_t, 777> storage{};
    ShortcutConfig::initialize(storage.data(), storage.size());
    passOrFail("Alt wheel has independent defaults in viewer and reader",
        ShortcutConfig::getWheelAction(storage.data(),3)==ShortcutConfig::WheelAction::SwitchImage &&
        ShortcutConfig::getReaderWheelAction(storage.data(),3)==ShortcutConfig::WheelAction::SwitchImage);
    passOrFail("Continuous reader appends a configurable Ctrl R action",
        storage[ShortcutConfig::BINDING_BASE_INDEX+36]==ShortcutConfig::binding('R',ShortcutConfig::MODIFIER_CONTROL));
    passOrFail("copy file is appended last with Ctrl Shift C",
        static_cast<int>(ShortcutConfig::Action::Count)==38 &&
        ShortcutConfig::actionIndex(ShortcutConfig::Action::CopyFile)==37 &&
        storage[ShortcutConfig::BINDING_BASE_INDEX+37]==ShortcutConfig::binding('C',ShortcutConfig::MODIFIER_CONTROL|ShortcutConfig::MODIFIER_SHIFT));
    passOrFail("Ctrl right-click always opens the menu without changing plain right-click",
        ContextMenuPolicy::rightClickOpensMenu(0, false) &&
        ContextMenuPolicy::rightClickOpensMenu(0, true) &&
        ContextMenuPolicy::rightClickOpensMenu(1, true) &&
        !ContextMenuPolicy::rightClickOpensMenu(1, false));
    passOrFail("the fixed keyboard menu entry is exactly Shift F10",
        ContextMenuPolicy::isFixedMenuKey(0x79, false, true, false) &&
        !ContextMenuPolicy::isFixedMenuKey(0x79, false, false, false) &&
        !ContextMenuPolicy::isFixedMenuKey(0x79, true, true, false) &&
        !ContextMenuPolicy::isFixedMenuKey(0x79, false, true, true) &&
        !ContextMenuPolicy::isFixedMenuKey(0x78, false, true, false));
    const auto fixedMenuBinding = ShortcutConfig::binding(0x79, ShortcutConfig::MODIFIER_SHIFT);
    ShortcutConfig::setBinding(storage.data(), ShortcutConfig::Action::CloseViewer, fixedMenuBinding);
    passOrFail("custom actions cannot claim the fixed menu shortcut",
        !ShortcutConfig::isStoredBindingValid(fixedMenuBinding) &&
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::CloseViewer) ==
            ShortcutConfig::DEFAULT_BINDINGS[ShortcutConfig::actionIndex(ShortcutConfig::Action::CloseViewer)]);
    storage[ShortcutConfig::BINDING_BASE_INDEX +
        ShortcutConfig::actionIndex(ShortcutConfig::Action::RotateLeft)] = fixedMenuBinding;
    ShortcutConfig::initialize(storage.data(), storage.size());
    passOrFail("old conflicting bindings are sanitized without occupying the fixed menu entry",
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::RotateLeft) != fixedMenuBinding);
    passOrFail("default keyboard panning uses W up S down A left D right",
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::PanUp) == ShortcutConfig::binding('W') &&
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::PanDown) == ShortcutConfig::binding('S') &&
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::PanLeft) == ShortcutConfig::binding('A') &&
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::PanRight) == ShortcutConfig::binding('D'));
    passOrFail("shortcut storage upgrades old settings to the requested defaults",
        storage[ShortcutConfig::MAGIC_INDEX] == ShortcutConfig::STORAGE_MAGIC &&
        ShortcutConfig::getWheelAction(storage.data(), 0) == ShortcutConfig::WheelAction::Zoom &&
        ShortcutConfig::getWheelAction(storage.data(), 1) == ShortcutConfig::WheelAction::PanVertical &&
        ShortcutConfig::getWheelAction(storage.data(), 2) == ShortcutConfig::WheelAction::PanHorizontal &&
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::RenameImage) ==
            ShortcutConfig::binding(0x71));
    ShortcutConfig::setBinding(storage.data(), ShortcutConfig::Action::RenameImage,
        ShortcutConfig::binding('R', ShortcutConfig::MODIFIER_CONTROL));
    ShortcutConfig::setBinding(storage.data(), ShortcutConfig::Action::OpenFile,
        ShortcutConfig::binding('R', ShortcutConfig::MODIFIER_CONTROL));
    passOrFail("reassigning a shortcut removes the conflicting old assignment",
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::RenameImage) == 0 &&
        ShortcutConfig::matches(ShortcutConfig::getBinding(storage.data(),
            ShortcutConfig::Action::OpenFile), 'R', ShortcutConfig::MODIFIER_CONTROL));
    ShortcutConfig::setWheelAction(storage.data(), 0, ShortcutConfig::WheelAction::SwitchImage);
    ShortcutConfig::initialize(storage.data(), storage.size());
    passOrFail("valid custom keyboard and wheel mappings survive settings validation",
        ShortcutConfig::getWheelAction(storage.data(), 0) == ShortcutConfig::WheelAction::SwitchImage &&
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::OpenFile) ==
            ShortcutConfig::binding('R', ShortcutConfig::MODIFIER_CONTROL));
    ShortcutConfig::reset(storage.data(), storage.size());
    passOrFail("shortcut reset restores every keyboard and wheel default",
        ShortcutConfig::getWheelAction(storage.data(), 0) == ShortcutConfig::DEFAULT_WHEEL_ACTIONS[0] &&
        ShortcutConfig::getBinding(storage.data(), ShortcutConfig::Action::OpenFile) ==
            ShortcutConfig::DEFAULT_BINDINGS[ShortcutConfig::actionIndex(ShortcutConfig::Action::OpenFile)] &&
        ShortcutConfig::keyName(ShortcutConfig::binding(0x71), UiLanguage::SIMPLIFIED) == "F2");

    for(uint32_t version=1;version<=7;++version) for(bool conflict:{false,true}) {
        std::array<uint32_t,777> old{};ShortcutConfig::reset(old.data(),old.size());
        old[1]=version;
        // 四组不等于旧默认的值，确保迁移不能覆盖任何已有滚轮映射。
        old[2]=3;old[3]=2;old[4]=1;old[5]=3;old[6]=1;old[7]=0;
        old[8]=99;old[9]=99;old[10]=0x12345678;
        const auto key=ShortcutConfig::binding('R',ShortcutConfig::MODIFIER_CONTROL);
        old[16]=conflict?key:ShortcutConfig::binding('O',ShortcutConfig::MODIFIER_CONTROL);
        const auto before=old;ShortcutConfig::initialize(old.data(),old.size());
        bool preserved=std::equal(before.begin()+2,before.begin()+5,old.begin()+2)&&old[10]==before[10];
        if(version>=5)preserved&=std::equal(before.begin()+5,before.begin()+8,old.begin()+5);
        for(std::size_t n=0;n<ShortcutConfig::bindingCountForVersion(version);++n)preserved&=old[16+n]==before[16+n];
        passOrFail("v1-v7升级保留既有滚轮和按键，Alt独立初始化，Ctrl R冲突不抢占",
            preserved&&old[8]==3&&old[9]==3&&old[52]==(conflict?0:key)&&
            old[53]==ShortcutConfig::binding('C',ShortcutConfig::MODIFIER_CONTROL|ShortcutConfig::MODIFIER_SHIFT));
        const auto once=old;ShortcutConfig::initialize(old.data(),old.size());
        passOrFail("第二次读取不重复迁移",old==once);
    }
    {
        // v8 → v9：只给新增的「复制文件」补 Ctrl+Shift+C；用户已把这组键派给别的动作时留空、原绑定不动
        const auto copyFileKey = ShortcutConfig::binding('C', ShortcutConfig::MODIFIER_CONTROL | ShortcutConfig::MODIFIER_SHIFT);
        for (bool conflict : { false, true }) {
            std::array<uint32_t, 777> v8{}; ShortcutConfig::reset(v8.data(), v8.size());
            v8[1] = 8; v8[16 + 37] = 0xDEADu;   // v8 还没有第 38 个动作，这一格是垃圾值
            if (conflict) v8[16 + ShortcutConfig::actionIndex(ShortcutConfig::Action::OpenFile)] = copyFileKey;
            const auto before = v8;
            ShortcutConfig::initialize(v8.data(), v8.size());
            bool kept = true;
            for (std::size_t n = 0; n < 37; ++n) kept &= v8[16 + n] == before[16 + n];
            passOrFail(conflict ? "v8 upgrade leaves copy file unbound when Ctrl Shift C is already taken"
                                : "v8 upgrade gives copy file Ctrl Shift C and keeps every other binding",
                kept && v8[1] == ShortcutConfig::STORAGE_VERSION && v8[16 + 37] == (conflict ? 0u : copyFileKey));
        }
    }
    {
        auto custom=storage;ShortcutConfig::setWheelAction(custom.data(),3,ShortcutConfig::WheelAction::PanHorizontal);
        ShortcutConfig::setReaderWheelAction(custom.data(),3,ShortcutConfig::WheelAction::Zoom);
        ShortcutConfig::initialize(custom.data(),custom.size());
        passOrFail("两套Alt滚轮互不覆盖也不覆盖普通滚轮",custom[8]==2&&custom[9]==0&&custom[2]==0&&custom[5]==1);
    }
    for(bool conflict:{false,true}){
        auto legacy=storage;legacy[ShortcutConfig::VERSION_INDEX]=6;
        legacy[ShortcutConfig::BINDING_BASE_INDEX+ShortcutConfig::actionIndex(ShortcutConfig::Action::ColorPanel)]=0;
        const auto panelKey=ShortcutConfig::DEFAULT_BINDINGS[ShortcutConfig::actionIndex(ShortcutConfig::Action::ColorPanel)];
        if(conflict)ShortcutConfig::setBinding(legacy.data(),ShortcutConfig::Action::OpenFile,panelKey);
        ShortcutConfig::initialize(legacy.data(),legacy.size());
        passOrFail("v6升级颜色面板快捷键：无冲突补默认，冲突保留用户旧映射",
            ShortcutConfig::getBinding(legacy.data(),ShortcutConfig::Action::ColorPanel)==(conflict?0:panelKey)&&
            (!conflict||ShortcutConfig::getBinding(legacy.data(),ShortcutConfig::Action::OpenFile)==panelKey));
    }
    for (uint32_t oldVersion = 1; oldVersion <= 4; ++oldVersion) {
        auto legacy = storage;
        legacy[ShortcutConfig::VERSION_INDEX] = oldVersion;
        legacy[ShortcutConfig::WHEEL_BASE_INDEX] = 1;
        legacy[ShortcutConfig::WHEEL_BASE_INDEX + 1] = 0;
        legacy[ShortcutConfig::WHEEL_BASE_INDEX + 2] = 2;
        ShortcutConfig::setBinding(legacy.data(), ShortcutConfig::Action::RotateLeft, ShortcutConfig::binding('Z'));
        ShortcutConfig::initialize(legacy.data(), legacy.size());
        const auto migrated = legacy;
        ShortcutConfig::initialize(legacy.data(), legacy.size());
        passOrFail("legacy wheel defaults migrate once without changing existing keyboard bindings",
            legacy == migrated && legacy[ShortcutConfig::VERSION_INDEX] == ShortcutConfig::STORAGE_VERSION &&
            legacy[ShortcutConfig::WHEEL_BASE_INDEX] == 0 &&
            legacy[ShortcutConfig::WHEEL_BASE_INDEX + 1] == 1 &&
            legacy[ShortcutConfig::WHEEL_BASE_INDEX + 2] == 2 &&
            ShortcutConfig::getBinding(legacy.data(), ShortcutConfig::Action::RotateLeft) == ShortcutConfig::binding('Z'));
        bool customPreserved = true;
        for (uint32_t plain = 0; plain < 4; ++plain)
            for (uint32_t ctrl = 0; ctrl < 4; ++ctrl)
                for (uint32_t shift = 0; shift < 4; ++shift) {
                    if (plain == 1 && ctrl == 0 && shift == 2) continue;
                    auto custom = storage;
                    custom[ShortcutConfig::VERSION_INDEX] = oldVersion;
                    custom[ShortcutConfig::WHEEL_BASE_INDEX] = plain;
                    custom[ShortcutConfig::WHEEL_BASE_INDEX + 1] = ctrl;
                    custom[ShortcutConfig::WHEEL_BASE_INDEX + 2] = shift;
                    ShortcutConfig::initialize(custom.data(), custom.size());
                    customPreserved &= custom[ShortcutConfig::WHEEL_BASE_INDEX] == plain &&
                        custom[ShortcutConfig::WHEEL_BASE_INDEX + 1] == ctrl &&
                        custom[ShortcutConfig::WHEEL_BASE_INDEX + 2] == shift;
                }
        passOrFail("all nondefault legacy wheel combinations remain user-defined", customPreserved);
        passOrFail("legacy settings gain independent reading wheel defaults",
            legacy[ShortcutConfig::READER_WHEEL_BASE_INDEX] == 1 &&
            legacy[ShortcutConfig::READER_WHEEL_BASE_INDEX + 1] == 0 &&
            legacy[ShortcutConfig::READER_WHEEL_BASE_INDEX + 2] == 2);
    }
    auto independent = storage;
    ShortcutConfig::setReaderWheelAction(independent.data(), 0, ShortcutConfig::WheelAction::SwitchImage);
    ShortcutConfig::setWheelAction(independent.data(), 1, ShortcutConfig::WheelAction::PanHorizontal);
    ShortcutConfig::initialize(independent.data(), independent.size());
    passOrFail("reading and single-image wheel edits persist without changing one another",
        ShortcutConfig::getReaderWheelAction(independent.data(), 0) == ShortcutConfig::WheelAction::SwitchImage &&
        ShortcutConfig::getReaderWheelAction(independent.data(), 1) == ShortcutConfig::WheelAction::Zoom &&
        ShortcutConfig::getWheelAction(independent.data(), 0) == ShortcutConfig::WheelAction::Zoom &&
        ShortcutConfig::getWheelAction(independent.data(), 1) == ShortcutConfig::WheelAction::PanHorizontal);
    independent[ShortcutConfig::READER_WHEEL_BASE_INDEX + 1] = 999;
    ShortcutConfig::initialize(independent.data(), independent.size());
    passOrFail("invalid reading wheel value resets only its own slot",
        ShortcutConfig::getReaderWheelAction(independent.data(), 1) == ShortcutConfig::WheelAction::Zoom &&
        ShortcutConfig::getReaderWheelAction(independent.data(), 0) == ShortcutConfig::WheelAction::SwitchImage &&
        ShortcutConfig::getWheelAction(independent.data(), 1) == ShortcutConfig::WheelAction::PanHorizontal);
    ShortcutConfig::reset(independent.data(), independent.size());
    passOrFail("restore defaults resets both independent wheel schemes",
        ShortcutConfig::getReaderWheelAction(independent.data(), 0) == ShortcutConfig::WheelAction::PanVertical &&
        ShortcutConfig::getReaderWheelAction(independent.data(), 1) == ShortcutConfig::WheelAction::Zoom &&
        ShortcutConfig::getReaderWheelAction(independent.data(), 2) == ShortcutConfig::WheelAction::PanHorizontal &&
        ShortcutConfig::getWheelAction(independent.data(), 1) == ShortcutConfig::WheelAction::PanVertical);

    // 追加动作后升级旧配置：只补新动作，用户改过的绑定必须原样保留。整体 reset 会
    // 清空全部自定义快捷键，所以这条回归盯的就是“别把用户配置洗掉”。
    std::array<uint32_t, 777> upgraded{};
    ShortcutConfig::reset(upgraded.data(), upgraded.size());
    ShortcutConfig::setBinding(upgraded.data(), ShortcutConfig::Action::RotateLeft,
        ShortcutConfig::binding('Z'));
    upgraded[ShortcutConfig::VERSION_INDEX] = 1;
    upgraded[ShortcutConfig::BINDING_BASE_INDEX +
        ShortcutConfig::actionIndex(ShortcutConfig::Action::ZoomActual)] = 0;
    ShortcutConfig::initialize(upgraded.data(), upgraded.size());
    passOrFail("upgrading version one storage adds new actions and keeps custom bindings",
        upgraded[ShortcutConfig::VERSION_INDEX] == ShortcutConfig::STORAGE_VERSION &&
        ShortcutConfig::getBinding(upgraded.data(), ShortcutConfig::Action::ZoomActual) ==
            ShortcutConfig::binding('1') &&
        ShortcutConfig::getBinding(upgraded.data(), ShortcutConfig::Action::RotateLeft) ==
            ShortcutConfig::binding('Z') &&
        ShortcutConfig::getBinding(upgraded.data(), ShortcutConfig::Action::ZoomFit) ==
            ShortcutConfig::binding('5'));

    std::array<uint32_t, 777> contested{};
    ShortcutConfig::reset(contested.data(), contested.size());
    ShortcutConfig::setBinding(contested.data(), ShortcutConfig::Action::ToggleFullscreen,
        ShortcutConfig::binding('1'));
    contested[ShortcutConfig::VERSION_INDEX] = 1;
    ShortcutConfig::initialize(contested.data(), contested.size());
    passOrFail("upgrade leaves a new action unbound rather than stealing an assigned key",
        ShortcutConfig::getBinding(contested.data(), ShortcutConfig::Action::ZoomActual) == 0 &&
        ShortcutConfig::matches(ShortcutConfig::getBinding(contested.data(),
            ShortcutConfig::Action::ToggleFullscreen), '1', 0));

    std::array<uint32_t, 777> future{};
    ShortcutConfig::reset(future.data(), future.size());
    future[ShortcutConfig::VERSION_INDEX] = ShortcutConfig::STORAGE_VERSION + 1;
    ShortcutConfig::initialize(future.data(), future.size());
    passOrFail("storage written by a newer version falls back to defaults",
        future[ShortcutConfig::VERSION_INDEX] == ShortcutConfig::STORAGE_VERSION &&
        ShortcutConfig::getBinding(future.data(), ShortcutConfig::Action::ZoomActual) ==
            ShortcutConfig::binding('1'));

    // 「关闭图片」从「行为」里的开关变成了快捷键，默认就绑在 Esc 上。
    std::array<uint32_t, 777> closing{};
    ShortcutConfig::reset(closing.data(), closing.size());
    passOrFail("closing the image defaults to Escape",
        ShortcutConfig::matches(ShortcutConfig::getBinding(closing.data(),
            ShortcutConfig::Action::CloseImage), 0x1B /* VK_ESCAPE */, 0) &&
        ShortcutConfig::keyName(ShortcutConfig::binding(0x1B /* VK_ESCAPE */), UiLanguage::SIMPLIFIED) == "Esc");

    // 从版本 2 升级只能补第 32 个动作。按版本 1 的数量去补会把 31 号（实际大小）
    // 一起重写，用户改过的键位就没了——这条盯的就是这个回归。
    std::array<uint32_t, 777> fromVersion2{};
    ShortcutConfig::reset(fromVersion2.data(), fromVersion2.size());
    ShortcutConfig::setBinding(fromVersion2.data(), ShortcutConfig::Action::ZoomActual,
        ShortcutConfig::binding('8'));
    fromVersion2[ShortcutConfig::VERSION_INDEX] = 2;
    fromVersion2[ShortcutConfig::BINDING_BASE_INDEX +
        ShortcutConfig::actionIndex(ShortcutConfig::Action::CloseImage)] = 0;
    const uint32_t previous = ShortcutConfig::initialize(fromVersion2.data(), fromVersion2.size());
    passOrFail("upgrading version two storage adds Escape without touching custom keys",
        previous == 2 &&
        ShortcutConfig::matches(ShortcutConfig::getBinding(fromVersion2.data(),
            ShortcutConfig::Action::CloseImage), 0x1B /* VK_ESCAPE */, 0) &&
        ShortcutConfig::matches(ShortcutConfig::getBinding(fromVersion2.data(),
            ShortcutConfig::Action::ZoomActual), '8', 0));
    // 返回值是给调用方用的：只有读到旧版本才需要迁移「Esc 关闭图片」这类老开关
    std::array<uint32_t, 777> blank{};
    passOrFail("initialize reports the version it read so callers know when to migrate",
        ShortcutConfig::initialize(fromVersion2.data(), fromVersion2.size()) ==
            ShortcutConfig::STORAGE_VERSION &&
        ShortcutConfig::initialize(blank.data(), blank.size()) == 0);

    // 清空后必须留在「未设置」，不能被下一次校验悄悄填回默认键
    std::array<uint32_t, 777> cleared{};
    ShortcutConfig::reset(cleared.data(), cleared.size());
    ShortcutConfig::setBinding(cleared.data(), ShortcutConfig::Action::DeleteImage, 0);
    ShortcutConfig::initialize(cleared.data(), cleared.size());
    passOrFail("a cleared shortcut stays unassigned and never fires",
        ShortcutConfig::getBinding(cleared.data(), ShortcutConfig::Action::DeleteImage) == 0 &&
        !ShortcutConfig::matches(0, 0x2E /* VK_DELETE */, 0) &&
        ShortcutConfig::keyName(0, UiLanguage::SIMPLIFIED) == "未设置" &&
        ShortcutConfig::keyName(0, UiLanguage::ENGLISH) == "Unassigned");

    // 繁體是第三种语言，不是「中文」的别名。凡是当年写成 chinese ? 简体 : English 的
    // 地方，漏改一处就会让繁體界面掉回简体或英文，这里挑几条有代表性的钉住。
    passOrFail("traditional Chinese is a language of its own, not an alias of simplified",
        UiLanguage::pick<const char*>(UiLanguage::TRADITIONAL, "简", "en", "繁") == std::string("繁") &&
        UiLanguage::pick<const char*>(UiLanguage::SIMPLIFIED, "简", "en", "繁") == std::string("简") &&
        UiLanguage::pick<const char*>(UiLanguage::ENGLISH, "简", "en", "繁") == std::string("en") &&
        UiLanguage::isChinese(UiLanguage::TRADITIONAL) &&
        UiLanguage::isChinese(UiLanguage::SIMPLIFIED) &&
        !UiLanguage::isChinese(UiLanguage::ENGLISH) &&
        UiLanguage::clamp(99) == UiLanguage::SIMPLIFIED);

    passOrFail("shortcut key names and image info labels have their own traditional wording",
        ShortcutConfig::keyName(0, UiLanguage::TRADITIONAL) == "未設定" &&
        ShortcutConfig::keyName(ShortcutConfig::binding(0x20), UiLanguage::TRADITIONAL) == "空白鍵" &&
        ShortcutConfig::keyName(ShortcutConfig::binding(0x25), UiLanguage::TRADITIONAL) == "左方向鍵");

    // 双键、三键、四键：修饰键任意组合都要存得下、认得出、显示得对
    std::array<uint32_t, 777> combos{};
    ShortcutConfig::reset(combos.data(), combos.size());
    const uint32_t triple = ShortcutConfig::binding('S',
        ShortcutConfig::MODIFIER_CONTROL | ShortcutConfig::MODIFIER_SHIFT);
    const uint32_t quad = ShortcutConfig::binding('P',
        ShortcutConfig::MODIFIER_CONTROL | ShortcutConfig::MODIFIER_SHIFT |
        ShortcutConfig::MODIFIER_ALT);
    ShortcutConfig::setBinding(combos.data(), ShortcutConfig::Action::ExportFrames, triple);
    ShortcutConfig::setBinding(combos.data(), ShortcutConfig::Action::PrintImage, quad);
    ShortcutConfig::initialize(combos.data(), combos.size());
    passOrFail("two, three and four key combinations round-trip through storage",
        ShortcutConfig::getBinding(combos.data(), ShortcutConfig::Action::ExportFrames) == triple &&
        ShortcutConfig::getBinding(combos.data(), ShortcutConfig::Action::PrintImage) == quad &&
        ShortcutConfig::matches(quad, 'P', ShortcutConfig::MODIFIER_CONTROL |
            ShortcutConfig::MODIFIER_SHIFT | ShortcutConfig::MODIFIER_ALT) &&
        !ShortcutConfig::matches(quad, 'P', ShortcutConfig::MODIFIER_CONTROL) &&
        ShortcutConfig::keyName(triple, UiLanguage::SIMPLIFIED) == "Ctrl+Shift+S" &&
        ShortcutConfig::keyName(quad, UiLanguage::SIMPLIFIED) == "Ctrl+Shift+Alt+P");
}

void expectDrawioTextFallback(std::string_view path) {
    const auto source = readFile(path);
    const auto processed = SvgRenderer::preprocess(source);
    const auto renderer = SvgRenderer::create(source);

    const bool selectedFallback = !processed.empty() &&
        processed.find("<foreignObject") == std::string::npos &&
        processed.find("<switch") == std::string::npos &&
        processed.find("light-dark(") == std::string::npos &&
        processed.find("data-huabang-imageviewer=\"drawio-text\"") != std::string::npos &&
        std::count(processed.begin(), processed.end(), '<') > 74;
    if (!selectedFallback || !renderer) {
        std::cerr << "draw.io preprocess diagnostics: bytes=" << processed.size()
            << ", marker=" << (processed.find("data-huabang-imageviewer") != std::string::npos)
            << ", text=" << (processed.find("<text") != std::string::npos)
            << ", image=" << (processed.find("<image") != std::string::npos)
            << ", renderer=" << static_cast<bool>(renderer) << '\n';
    }
    passOrFail("draw.io foreignObject labels become native SVG text", selectedFallback);

    if (!renderer) {
        passOrFail("draw.io SVG renders fallback label pixels", false);
        return;
    }

    const auto bitmap = renderer->renderToBitmap(723, 1130);
    size_t darkTitlePixels = 0;
    if (!bitmap.empty()) {
        for (int y = 10; y < 36; ++y) {
            for (int x = 40; x < 645; ++x) {
                const size_t offset = (static_cast<size_t>(y) * bitmap.width + x) * 4;
                const int brightness = bitmap.bgra[offset] + bitmap.bgra[offset + 1] + bitmap.bgra[offset + 2];
                if (bitmap.bgra[offset + 3] > 32 && brightness < 480) {
                    ++darkTitlePixels;
                }
            }
        }
    }
    const bool lightBackground = !bitmap.empty() &&
        bitmap.bgra[0] > 240 && bitmap.bgra[1] > 240 && bitmap.bgra[2] > 240 && bitmap.bgra[3] > 240;
    passOrFail("draw.io SVG renders native label pixels", darkTitlePixels > 100);
    passOrFail("draw.io light-dark CSS uses its light fallback", lightBackground);

    const auto enlarged = renderer->renderToBitmap(1446, 2260);
    size_t nativeTextDifferences = 0;
    if (!bitmap.empty() && !enlarged.empty()) {
        for (int y = 0; y < enlarged.height; ++y) {
            for (int x = 0; x < enlarged.width; ++x) {
                const size_t largeOffset = (static_cast<size_t>(y) * enlarged.width + x) * 4;
                const size_t smallOffset = (static_cast<size_t>(y / 2) * bitmap.width + x / 2) * 4;
                for (int channel = 0; channel < 4; ++channel) {
                    nativeTextDifferences += enlarged.bgra[largeOffset + channel] != bitmap.bgra[smallOffset + channel];
                }
            }
        }
    }
    passOrFail("draw.io text is rerendered as vector content when enlarged",
        !enlarged.empty() && nativeTextDifferences > enlarged.bgra.size() / 100);
}

// ===== 图片缓存（LRU.h）=====
// 这是整个看图流程的中枢：当前图、预读、翻页、删除后失效都压在它身上。
// 它自带一个后台预读线程，线程跑的是派生类的 loader()，所以除了容量/淘汰
// 这些常规语义，还要盯住「生命周期」和「在途任务作废」两件事。

class CountingCache : public LRU<int, std::string> {
public:
    std::atomic<int> loadCount{ 0 };
    std::atomic<int> delayMs{ 0 };
    std::function<void(int)> beforeLoad;

    ~CountingCache() override { stopPreloadWorker(); }

    std::string loader(const int& key) override {
        if(beforeLoad)beforeLoad(key);
        const int wait = delayMs.load();
        if (wait > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(wait));
        ++loadCount;
        {
            std::lock_guard<std::mutex> lock(orderMutex);
            loadOrder.push_back(key);
        }
        return "v" + std::to_string(key);
    }

    std::vector<int> takeLoadOrder() {
        std::lock_guard<std::mutex> lock(orderMutex);
        return loadOrder;
    }

private:
    std::mutex orderMutex;
    std::vector<int> loadOrder;
};

// 等到谓词成立，最多等 timeoutMs。用轮询而不是固定 sleep：机器忙的时候
// 固定等待会假失败，等够了又白等。
bool waitUntil(const std::function<bool()>& ready, int timeoutMs = 3000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (ready())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return ready();
}

// 析构顺序的探针：成员的析构发生在派生类析构函数体「之后」，所以这个成员
// 看到的必须已经是「预读线程停了」的状态。谁把 stopPreloadWorker() 从派生类的
// 析构里删掉，这一条立刻变红。
struct WorkerStoppedProbe {
    std::function<bool()> workerRunning;
    bool* violated = nullptr;

    ~WorkerStoppedProbe() {
        if (workerRunning && workerRunning() && violated != nullptr)
            *violated = true;
    }
};

class ShutdownOrderCache : public LRU<int, std::string> {
public:
    explicit ShutdownOrderCache(bool* violated) {
        probe.workerRunning = [this] { return preloadWorkerRunning(); };
        probe.violated = violated;
    }

    ~ShutdownOrderCache() override { stopPreloadWorker(); }

    std::string loader(const int& key) override {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        return "v" + std::to_string(key);
    }

private:
    WorkerStoppedProbe probe;
};

void expectLruCache() {
    // 快速建/关空闲预读线程，放大「检查 stop 与进入 wait 之间丢掉通知」的竞态。
    // 停止标志曾经不在 preload_mutex 下更新，这段可在旧实现上挂住析构。
    for (int repeat = 0; repeat < 1000; ++repeat) {
        CountingCache cache;
        std::this_thread::yield();
        cache.stopPreloadWorker();
    }
    passOrFail("idle preload workers stop reliably across 1000 immediate shutdowns", true);
    // 存进去就能原样取出来
    {
        CountingCache cache;
        cache.put(1, "one");
        const auto hit = cache.tryGetPtr(1);
        passOrFail("LRU stores and returns a value", hit && *hit == "one" && cache.size() == 1);
        passOrFail("LRU reports a miss without loading", cache.tryGetPtr(2) == nullptr && cache.loadCount == 0);
    }

    // 超出容量淘汰最久没用的那个
    {
        CountingCache cache;
        cache.setCapacity(3);
        for (int key = 1; key <= 4; ++key)
            cache.put(key, "v" + std::to_string(key));
        passOrFail("LRU evicts the least recently used entry",
            cache.size() == 3 && cache.tryGetPtr(1) == nullptr && cache.tryGetPtr(4) != nullptr);
    }

    // 容量下限 3、上限 4096，越界一律回落到 3。
    // 下限不是随手定的：翻页时同时要留住「上一张、当前、下一张」，少于 3 会自己打自己。
    {
        CountingCache cache;
        cache.setCapacity(2);
        for (int key = 1; key <= 5; ++key)
            cache.put(key, "x");
        passOrFail("LRU clamps a too-small capacity up to 3", cache.size() == 3);
    }
    {
        CountingCache cache;
        cache.setCapacity(99999);
        for (int key = 1; key <= 5; ++key)
            cache.put(key, "x");
        passOrFail("LRU clamps an absurd capacity back to 3", cache.size() == 3);
    }

    // 调小容量要立刻裁掉多出来的，不能等下一次写入才裁
    {
        CountingCache cache;
        cache.setCapacity(10);
        for (int key = 1; key <= 8; ++key)
            cache.put(key, "x");
        cache.setCapacity(3);
        passOrFail("LRU trims immediately when the capacity shrinks", cache.size() == 3);
    }

    // 命中要刷新「最近使用」，否则正在看的那张图会被预读挤掉
    {
        CountingCache cache;
        cache.setCapacity(3);
        cache.put(1, "a");
        cache.put(2, "b");
        cache.put(3, "c");
        const auto refreshed = cache.getDataPtr(1);   // 1 重新变成最新
        cache.put(4, "d");                            // 该淘汰的是 2
        passOrFail("a cache hit refreshes recency",
            refreshed != nullptr && cache.tryGetPtr(1) != nullptr && cache.tryGetPtr(2) == nullptr);
    }

    // 同一个 key 再写一次是替换，不是新增
    {
        CountingCache cache;
        cache.put(7, "old");
        cache.put(7, "new");
        const auto hit = cache.tryGetPtr(7);
        passOrFail("writing the same key replaces the value", cache.size() == 1 && hit && *hit == "new");
    }

    // 缺的 key 由 getSafePtr 触发解码并等到结果
    {
        CountingCache cache;
        const auto loaded = cache.getSafePtr(42);
        passOrFail("getSafePtr loads a missing key",
            loaded && *loaded == "v42" && cache.loadCount == 1 && cache.tryGetPtr(42) != nullptr);
    }

    // 命中不该再解一次
    {
        CountingCache cache;
        cache.put(5, "cached");
        const auto hit = cache.getSafePtr(5);
        passOrFail("getSafePtr does not reload a cached key", hit && *hit == "cached" && cache.loadCount == 0);
    }

    // tryGetPtr 绝不等待：首次打开大图时主线程靠它先把窗口显示出来
    {
        CountingCache cache;
        cache.delayMs = 400;
        cache.requestPreload(3);
        const auto start = std::chrono::steady_clock::now();
        const auto missing = cache.tryGetPtr(3);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        passOrFail("tryGetPtr never waits for a decode in flight", missing == nullptr && elapsedMs < 100);
        passOrFail("the in-flight decode still lands in the cache",
            waitUntil([&] { return cache.tryGetPtr(3) != nullptr; }));
    }

    // 同一个 key 排队期间重复请求只解一次
    {
        CountingCache cache;
        cache.delayMs = 150;
        for (int repeat = 0; repeat < 5; ++repeat)
            cache.requestPreload(9);
        passOrFail("a key queued twice is decoded once",
            waitUntil([&] { return cache.tryGetPtr(9) != nullptr; }) && cache.loadCount == 1);
    }

    // 当前要显示的那张插队首：快速翻页时它不能排在旧的预读任务后面
    {
        std::mutex gateMutex;std::condition_variable gateCv;bool firstStarted=false,release=false;
        CountingCache cache;
        struct ReleaseGate {std::mutex& mutex;std::condition_variable& cv;bool& released;~ReleaseGate(){std::lock_guard lock(mutex);released=true;cv.notify_all();}} releaseGate{gateMutex,gateCv,release};
        cache.setCapacity(10);
        // sleep(30ms)不能证明工作线程已经取走1；繁忙机器可能合法地先取到99。
        // 用显式握手保证1已在途并阻塞，插入99后才释放；仍严格检查1,99,2,3顺序。
        cache.beforeLoad=[&](int key){if(key==1){std::unique_lock lock(gateMutex);firstStarted=true;gateCv.notify_all();gateCv.wait(lock,[&]{return release;});}};
        cache.requestPreloadBatch({ 1, 2, 3 });
        bool started=false;{std::unique_lock lock(gateMutex);started=gateCv.wait_for(lock,std::chrono::seconds(5),[&]{return firstStarted;});}
        cache.requestPreload(99, true);                       // 队列变成 [99, 2, 3]
        {std::lock_guard lock(gateMutex);release=true;gateCv.notify_all();}
        const bool done = waitUntil([&] { return cache.tryGetPtr(3) != nullptr; }, 5000);
        const auto order = cache.takeLoadOrder();
        if(!started||!done||order!=std::vector<int>{1,99,2,3}){std::cerr<<"LRU urgent diagnostic started="<<started<<" done="<<done<<" order=";for(int key:order)std::cerr<<key<<',';std::cerr<<'\n';}
        passOrFail("an urgent request jumps the preload queue",
            started && done && order==std::vector<int>{1,99,2,3});
    }

    // 批量预读把整批都解出来
    {
        CountingCache cache;
        cache.setCapacity(10);
        cache.requestPreloadBatch({ 11, 12, 13 });
        passOrFail("a preload batch decodes every key",
            waitUntil([&] { return cache.size() == 3; }) && cache.loadCount == 3);
    }

    // 翻页那一对：当前图要等到，下一张只预读
    {
        CountingCache cache;
        cache.setCapacity(10);
        const auto current = cache.getSafePtr(20, 21);
        passOrFail("getSafePtr returns the current image and preloads the next",
            current && *current == "v20" && waitUntil([&] { return cache.tryGetPtr(21) != nullptr; }));
    }

    // 删除/重命名之后必须失效，否则之后出现的同名文件会命中过期内容
    {
        CountingCache cache;
        cache.put(4, "stale");
        cache.erase(4);
        passOrFail("erase drops the cached entry", cache.tryGetPtr(4) == nullptr && cache.size() == 0);
    }

    // erase 还要作废在途的那次解码，否则它会把刚删掉的内容又写回来
    {
        CountingCache cache;
        cache.delayMs = 250;
        cache.requestPreload(6);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));  // 确保线程已经进了 loader
        cache.erase(6);
        std::this_thread::sleep_for(std::chrono::milliseconds(400)); // 等那次解码跑完
        passOrFail("erase invalidates a decode already in flight",
            cache.loadCount == 1 && cache.tryGetPtr(6) == nullptr);
    }

    // clear 清空缓存并丢掉排队的任务（启动那一次要靠 keepWarmCache 绕开它）
    {
        CountingCache cache;
        cache.setCapacity(10);
        cache.delayMs = 200;
        cache.put(1, "a");
        cache.requestPreloadBatch({ 31, 32, 33 });
        cache.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        passOrFail("clear empties the cache and cancels queued preloads",
            cache.size() == 0 && cache.loadCount <= 1);
    }

    // 关键的生命周期约定：预读线程跑的是派生类的 loader()，用的是派生类的成员。
    // 停线程必须发生在派生部分销毁之前，否则在途那次解码就在访问已释放的内存
    // ——打开大图后立刻退出程序曾经就是这样崩的。
    {
        bool violated = false;
        {
            ShutdownOrderCache cache(&violated);
            cache.requestPreload(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
        }
        passOrFail("the preload worker stops before the derived members die", !violated);
    }

    // 重复停线程无害：基类析构里还会再调一次
    {
        CountingCache cache;
        cache.stopPreloadWorker();
        cache.stopPreloadWorker();
        cache.put(1, "a");
        passOrFail("stopping the preload worker twice is harmless",
            !cache.preloadWorkerRunning() && cache.tryGetPtr(1) != nullptr);
    }

    // 线程停了之后排队的请求不再解码，但缓存照样可读可写
    {
        CountingCache cache;
        cache.stopPreloadWorker();
        cache.requestPreload(8);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        passOrFail("no key is decoded after the worker stops",
            cache.loadCount == 0 && cache.tryGetPtr(8) == nullptr);
    }
}

// ===== 文件关联的注册表键名（FileAssociationNaming.h）=====
// 写错一个字就是「关联了但右键里没有」或者把别人的键覆盖掉，而且出错时
// 很难从界面上看出来，所以逐条钉死。

void expectFileAssociationNaming() {
    using namespace FileAssociationNaming;

    passOrFail("extension normalization strips the dot and lowercases",
        NormalizeExtension(L".PNG") == L"png" && NormalizeExtension(L"JpEg") == L"jpeg");
    passOrFail("extension normalization strips repeated dots",
        NormalizeExtension(L"...tif") == L"tif");
    passOrFail("extension normalization tolerates an empty input",
        NormalizeExtension(L"").empty() && NormalizeExtension(L".").empty());

    passOrFail("the ProgID is per extension",
        BuildProgId(L".PNG") == L"HuabangImageViewer.ImageFile.png" &&
        BuildProgId(L"webp") == L"HuabangImageViewer.ImageFile.webp");
    passOrFail("the type name carries the extension",
        BuildTypeName(L".Jxl") == L"Huabang ImageViewer jxl 图像");
    passOrFail("the type name falls back when there is no extension",
        BuildTypeName(L"") == L"Huabang ImageViewer 图像");

    // 默认程序写在扩展名键的默认值上，「打开方式」列表读的是它下面的
    // OpenWithProgids——两回事，键名写串了就会动到用户的默认程序。
    passOrFail("the extension key lives under Software Classes",
        BuildExtensionKey(L"PNG") == L"Software\\Classes\\.png");
    passOrFail("the ProgID key lives under Software Classes",
        BuildProgIdKey(L"png") == L"Software\\Classes\\HuabangImageViewer.ImageFile.png");
    passOrFail("the open-with list hangs off the extension key",
        BuildOpenWithProgidsKey(L".png") == L"Software\\Classes\\.png\\OpenWithProgids");

    // Windows 按 exe 的文件名在 Applications 下找程序，路径不参与
    passOrFail("the application key uses the executable file name only",
        BuildApplicationKey(L"D:\\tools\\huabang-imageviewer.exe") ==
            L"Software\\Classes\\Applications\\huabang-imageviewer.exe");
    passOrFail("the application key accepts forward slashes",
        BuildApplicationKey(L"D:/tools/huabang-imageviewer.exe") ==
            L"Software\\Classes\\Applications\\huabang-imageviewer.exe");
    passOrFail("a bare executable name needs no splitting",
        BuildApplicationKey(L"huabang-imageviewer.exe") ==
            L"Software\\Classes\\Applications\\huabang-imageviewer.exe");
    passOrFail("the executable file name survives spaces in the path",
        ExecutableFileName(L"C:\\Program Files\\Ye Image\\huabang-imageviewer.exe") == L"huabang-imageviewer.exe");
}
// ===== 打印选项：旋转、纸张方向、尺寸模式（论坛 121 楼）=====
// 预览和出纸共用 layoutOnPage，算错了只有纸出来才看得见，所以每种模式和边界都钉住。
void expectPrintPageOptions() {
    using namespace PrintLayout;
    int w = 0, h = 0;
    rotatedSize(400, 200, 1, w, h);
    passOrFail("a quarter turn swaps the print size", w == 200 && h == 400);
    rotatedSize(400, 200, 2, w, h);
    passOrFail("a half turn keeps the print size", w == 400 && h == 200);
    rotatedSize(400, 200, -1, w, h);
    passOrFail("negative quarter turns wrap around", w == 200 && h == 400);

    passOrFail("automatic paper orientation follows the image",
        landscapePage(Orientation::Auto, 400, 200) && !landscapePage(Orientation::Auto, 200, 400) &&
        !landscapePage(Orientation::Auto, 300, 300));
    passOrFail("explicit paper orientation ignores the image",
        !landscapePage(Orientation::Portrait, 400, 200) && landscapePage(Orientation::Landscape, 200, 400));

    {
        const auto fit = layoutOnPage(1000, 1000, 4960, 7016, FitMode::Fit, 100);
        const int expected = static_cast<int>(std::lround(1000 * 0.9 * 4960.0 / 1000));
        passOrFail("fit page keeps the old 5% margin and the whole image",
            fit.valid && fit.destWidth == expected && fit.destHeight == expected &&
            fit.srcX == 0 && fit.srcY == 0 && fit.srcWidth == 1000 && fit.srcHeight == 1000 &&
            fit.destX == (4960 - expected + 1) / 2);
    }
    {
        const auto fill = layoutOnPage(1000, 1000, 4960, 7016, FitMode::Fill, 100);
        passOrFail("fill page covers the whole sheet",
            fill.valid && fill.destX == 0 && fill.destY == 0 && fill.destWidth == 4960 && fill.destHeight == 7016);
        passOrFail("fill page crops the overflowing side around the center",
            fill.srcHeight == 1000 && fill.srcWidth < 1000 && fill.srcWidth > 600 &&
            fill.srcX == (1000 - fill.srcWidth) / 2);
    }
    {
        const auto fit = layoutOnPage(1000, 500, 4000, 4000, FitMode::Fit, 100);
        const auto half = layoutOnPage(1000, 500, 4000, 4000, FitMode::Custom, 50);
        passOrFail("custom size is a percentage of fit page",
            half.valid && std::abs(half.destWidth * 2 - fit.destWidth) <= 1 && half.srcWidth == 1000);
        const auto big = layoutOnPage(1000, 500, 4000, 4000, FitMode::Custom, 200);
        passOrFail("custom size above the page crops instead of overflowing",
            big.valid && big.destWidth == 4000 && big.srcWidth < 1000 && big.srcHeight == 500 &&
            big.srcX + big.srcWidth <= 1000);
        passOrFail("custom percent is clamped to 10..200",
            clampPercent(1) == MIN_PERCENT && clampPercent(999) == MAX_PERCENT && clampPercent(75) == 75);
    }
    // 极端输入：每种模式下源矩形都在图内、目标矩形都在页内、边长至少 1
    bool inside = true;
    for (const auto mode : { FitMode::Fit, FitMode::Fill, FitMode::Custom })
        for (const int percent : { 10, 100, 200 })
            for (const auto& [iw, ih] : std::vector<std::pair<int, int>>{
                    {10000, 1}, {1, 10000}, {19200, 200}, {1, 1}, {4095, 4097}, {16384, 16384} })
                for (const auto& [pw, ph] : std::vector<std::pair<int, int>>{ {4960, 7016}, {200, 100}, {1, 1} }) {
                    const auto l = layoutOnPage(iw, ih, pw, ph, mode, percent);
                    inside &= l.valid && l.srcWidth >= 1 && l.srcHeight >= 1 && l.destWidth >= 1 && l.destHeight >= 1 &&
                        l.srcX >= 0 && l.srcY >= 0 && l.srcX + l.srcWidth <= iw && l.srcY + l.srcHeight <= ih &&
                        l.destX >= 0 && l.destY >= 0 && l.destX + l.destWidth <= pw && l.destY + l.destHeight <= ph;
                }
    passOrFail("every print layout stays inside both the image and the sheet", inside);
    passOrFail("print layout rejects degenerate input",
        !layoutOnPage(0, 10, 100, 100, FitMode::Fit, 100).valid &&
        !layoutOnPage(10, 10, 0, 100, FitMode::Fill, 100).valid);

    uint32_t storage[777]{};
    storage[PrintOptions::BASE - 1] = 123; storage[PrintOptions::BASE + PrintOptions::SLOTS] = 456;
    passOrFail("print options sit after background options inside reserved space",
        PrintOptions::BASE >= BackgroundOptions::BASE + BackgroundOptions::SLOTS &&
        PrintOptions::BASE + PrintOptions::SLOTS <= std::size(storage));
    PrintOptions::initialize(storage, std::size(storage));
    passOrFail("old settings get fit page, 100% and automatic paper without touching neighbors",
        storage[PrintOptions::FIT_MODE] == 0 && storage[PrintOptions::PERCENT] == 100 &&
        storage[PrintOptions::ORIENTATION] == 0 && storage[PrintOptions::BASE - 1] == 123 &&
        storage[PrintOptions::BASE + PrintOptions::SLOTS] == 456);
    storage[PrintOptions::FIT_MODE] = 2; storage[PrintOptions::PERCENT] = 60; storage[PrintOptions::ORIENTATION] = 2;
    PrintOptions::initialize(storage, std::size(storage));
    passOrFail("saved print options survive a reload",
        storage[PrintOptions::FIT_MODE] == 2 && storage[PrintOptions::PERCENT] == 60 && storage[PrintOptions::ORIENTATION] == 2);
    storage[PrintOptions::FIT_MODE] = 9; storage[PrintOptions::PERCENT] = 0xFFFFFFFFu; storage[PrintOptions::ORIENTATION] = 7;
    PrintOptions::initialize(storage, std::size(storage));
    passOrFail("corrupt print options fall back to safe values",
        storage[PrintOptions::FIT_MODE] == 0 && storage[PrintOptions::PERCENT] == 200 && storage[PrintOptions::ORIENTATION] == 0);
}

// ===== 打印路径的尺寸计算（PrintLayout.h）=====
// 打印是「做错了才知道」的功能：预览不出来没有提示，排版算歪了要等纸出来才发现。
// 这里把每种退化输入都钉住，尤其是极端长宽比——那是真出过事的一类。

void expectPrintLayout() {
    using namespace PrintLayout;

    // 普通图：按最长边贴合方形预览画布，另一边等比缩
    {
        const auto fitted = previewSize(1600, 1200, 800);
        passOrFail("preview fits the longest side to the box",
            fitted.valid && fitted.width == 800 && fitted.height == 600);
    }
    {
        const auto fitted = previewSize(1200, 1600, 800);
        passOrFail("a portrait image fits by its height",
            fitted.valid && fitted.width == 600 && fitted.height == 800);
    }
    {
        const auto fitted = previewSize(500, 500, 800);
        passOrFail("a small square is still scaled up to the box",
            fitted.valid && fitted.width == 800 && fitted.height == 800);
    }

    // 极端长宽比：短边等比算下来是 0，必须抬到 1，否则预览窗口压根建不起来，
    // 用户点「打印」什么都不发生（这正是修掉的那个缺陷）
    {
        const auto wide = previewSize(10000, 1, 800);
        passOrFail("a 10000x1 image still gets a visible preview height",
            wide.valid && wide.width == 800 && wide.height == 1);
    }
    {
        const auto tall = previewSize(1, 10000, 800);
        passOrFail("a 1x10000 image still gets a visible preview width",
            tall.valid && tall.width == 1 && tall.height == 800);
    }
    {
        const auto wide = previewSize(19200, 200, 800);
        passOrFail("a 19200x200 panorama keeps a height of at least one pixel",
            wide.valid && wide.width == 800 && wide.height >= 1 && wide.height <= 800);
    }

    // 永远不超出方形画布，否则 ROI 会越界
    for (const auto& pair : std::vector<std::pair<int, int>>{
            {10000, 1}, {1, 10000}, {19200, 200}, {200, 19200}, {8191, 8193}, {1, 1}, {3, 7} }) {
        const auto fitted = previewSize(pair.first, pair.second, 800);
        if (!fitted.valid || fitted.width < 1 || fitted.height < 1 ||
            fitted.width > 800 || fitted.height > 800) {
            passOrFail("every preview size stays inside the square canvas", false);
            break;
        }
        if (pair == std::pair<int, int>{3, 7}) {
            passOrFail("every preview size stays inside the square canvas", true);
        }
    }

    // 烂输入要明确说不行，而不是返回一个会让下游崩掉的尺寸
    passOrFail("preview rejects a degenerate image",
        !previewSize(0, 100, 800).valid && !previewSize(100, 0, 800).valid &&
        !previewSize(-5, 100, 800).valid && !previewSize(100, 100, 0).valid);

    // 页面排版：0.9 留 5% 白边，居中
    {
        const auto page = pagePlacement(1000, 1000, 4960, 7016, 0.9);
        const int expected = static_cast<int>(std::lround(1000 * 0.9 * 4960.0 / 1000));
        passOrFail("the page keeps a 5% margin on the limiting side",
            page.valid && page.width == expected && page.height == expected);
        passOrFail("the page centers the image",
            page.offsetX == (4960 - page.width + 1) / 2 &&
            page.offsetY == (7016 - page.height + 1) / 2);
    }

    // 排好的矩形必须完整落在页内——它会直接拿去建 ROI
    for (const auto& pair : std::vector<std::pair<int, int>>{
            {10000, 1}, {1, 10000}, {19200, 200}, {200, 19200},
            {16384, 16384}, {1, 1}, {4095, 4097} }) {
        const auto page = pagePlacement(pair.first, pair.second, 4960, 7016, 0.9);
        const bool inside = page.valid && page.width >= 1 && page.height >= 1 &&
            page.offsetX >= 0 && page.offsetY >= 0 &&
            page.offsetX + page.width <= 4960 && page.offsetY + page.height <= 7016;
        if (!inside) {
            passOrFail("every page placement fits inside the sheet", false);
            break;
        }
        if (pair == std::pair<int, int>{4095, 4097}) {
            passOrFail("every page placement fits inside the sheet", true);
        }
    }

    // 很小的纸张（标签打印机）也不能算出 0 边长
    {
        const auto page = pagePlacement(10000, 1, 200, 100, 0.9);
        passOrFail("a tiny sheet still gets a one-pixel-tall placement",
            page.valid && page.height == 1 && page.width >= 1 && page.width <= 200 &&
            page.offsetX + page.width <= 200 && page.offsetY + page.height <= 100);
    }

    // fillRatio 1.0 就是铺满，不留白边
    {
        const auto page = pagePlacement(100, 100, 400, 800, 1.0);
        passOrFail("a fill ratio of 1 uses the whole limiting side",
            page.valid && page.width == 400 && page.height == 400 && page.offsetX == 0);
    }

    passOrFail("page placement rejects degenerate input",
        !pagePlacement(0, 100, 400, 400, 0.9).valid &&
        !pagePlacement(100, 100, 0, 400, 0.9).valid &&
        !pagePlacement(100, 100, 400, 0, 0.9).valid &&
        !pagePlacement(100, 100, 400, 400, 0.0).valid &&
        !pagePlacement(100, 100, 400, 400, -1.0).valid);

    // 16K 上限：没超就一个像素都不动，省掉一次没必要的重采样
    {
        const auto capped = cappedSize(4000, 3000, 16384);
        passOrFail("an image under the cap is returned untouched",
            capped.valid && capped.width == 4000 && capped.height == 3000);
    }
    {
        const auto capped = cappedSize(32768, 16384, 16384);
        passOrFail("an oversized image is scaled down proportionally",
            capped.valid && capped.width == 16384 && capped.height == 8192);
    }
    {
        // 这是 limitSizeTo16K 以前会算出 0 的那种：极宽且超限
        const auto capped = cappedSize(200000, 1, 16384);
        passOrFail("capping a 200000x1 image keeps at least one row",
            capped.valid && capped.width == 16384 && capped.height == 1);
    }
    passOrFail("capping rejects degenerate input",
        !cappedSize(0, 10, 16384).valid && !cappedSize(10, 0, 16384).valid &&
        !cappedSize(10, 10, 0).valid);
}
// ===== SVG 预处理（SVGPreprocessor.h）=====
// lunaSVG 不认 <switch>，也不认 light-dark() 这类新 CSS 函数。预处理把它们
// 变成 lunaSVG 认得的形式。挑错了子元素就是「图显示成了另一种语言」或者
// 「整块内容不见了」，而这两种都不会报错，所以得逐条钉住。

void expectSvgPreprocessor() {
    SVGPreprocessor preprocessor;

    const auto process = [&preprocessor](std::string_view svg, const std::string& language) {
        return preprocessor.preprocessSVG(svg.data(), svg.size(), language);
    };

    // switch 选第一个条件匹配的子元素，没选上的要被丢掉
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><switch>)svg"
            R"svg(<text systemLanguage="zh">中文</text>)svg"
            R"svg(<text systemLanguage="en">English</text>)svg"
            R"svg(<text>fallback</text>)svg"
            R"svg(</switch></svg>)svg";

        const auto chinese = process(svg, "zh");
        const auto english = process(svg, "en");
        passOrFail("a switch keeps the branch matching the requested language",
            chinese.find("中文") != std::string::npos &&
            chinese.find("English") == std::string::npos &&
            english.find("English") != std::string::npos &&
            english.find("中文") == std::string::npos);
        passOrFail("a switch drops the untaken branches entirely",
            chinese.find("fallback") == std::string::npos &&
            chinese.find("<switch") == std::string::npos);
    }

    // 带地区的语言标签也要能对上：systemLanguage="en-GB" 对请求 "en" 算匹配
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><switch>)svg"
            R"svg(<text systemLanguage="en-GB">British</text>)svg"
            R"svg(<text>fallback</text>)svg"
            R"svg(</switch></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("a regional language tag matches the base language",
            result.find("British") != std::string::npos);
    }

    // 一个都对不上时退回没有条件属性的那一支
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><switch>)svg"
            R"svg(<text systemLanguage="ja">日本語</text>)svg"
            R"svg(<text>fallback</text>)svg"
            R"svg(</switch></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("an unconditional branch is the fallback",
            result.find("fallback") != std::string::npos &&
            result.find("日本語") == std::string::npos);
    }

    // requiredFeatures / requiredExtensions 一律不选：lunaSVG 没有这些能力，
    // 谎称支持的后果是那一支画不出来，而且不会有任何提示
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><switch>)svg"
            R"svg(<text requiredFeatures="http://example.invalid/Filter">filtered</text>)svg"
            R"svg(<text requiredExtensions="http://example.invalid/ext">extended</text>)svg"
            R"svg(<text>plain</text>)svg"
            R"svg(</switch></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("branches requiring unknown features or extensions are never taken",
            result.find("plain") != std::string::npos &&
            result.find("filtered") == std::string::npos &&
            result.find("extended") == std::string::npos);
    }

    // foreignObject 要跳过：lunaSVG 不实现它，draw.io 在它后面紧跟一份图片兜底
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><switch>)svg"
            R"svg(<foreignObject width="10" height="10"><div>html</div></foreignObject>)svg"
            R"svg(<text>svgfallback</text>)svg"
            R"svg(</switch></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("a foreignObject branch is skipped for the SVG fallback after it",
            result.find("svgfallback") != std::string::npos &&
            result.find("foreignObject") == std::string::npos);
    }

    // 嵌套的 switch 也要处理掉，外层选中的那支里面不能再留 switch
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><switch><g>)svg"
            R"svg(<switch><text systemLanguage="zh">内层中文</text><text>inner</text></switch>)svg"
            R"svg(</g></switch></svg>)svg";
        const auto result = process(svg, "zh");
        passOrFail("nested switches are resolved too",
            result.find("内层中文") != std::string::npos &&
            result.find("<switch") == std::string::npos &&
            result.find("inner") == std::string::npos);
    }

    // light-dark() 取浅色那个参数。lunaSVG 不认这个函数，整条声明会被丢掉，
    // 于是该有颜色的地方变成默认黑。
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg">)svg"
            R"svg(<rect style="fill: light-dark(#ff0000, #00ff00); stroke: blue"/></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("light-dark() collapses to its light value",
            result.find("#ff0000") != std::string::npos &&
            result.find("#00ff00") == std::string::npos &&
            result.find("light-dark") == std::string::npos &&
            result.find("stroke: blue") != std::string::npos);
    }

    // 参数里还有函数调用（嵌套括号）时也要截对
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg">)svg"
            R"svg(<rect style="fill: light-dark(rgb(255, 0, 0), rgb(0, 255, 0))"/></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("light-dark() handles nested parentheses in its arguments",
            result.find("rgb(255, 0, 0)") != std::string::npos &&
            result.find("rgb(0, 255, 0)") == std::string::npos &&
            result.find("light-dark") == std::string::npos);
    }

    // 同一个 style 里出现多次要全换掉
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg">)svg"
            R"svg(<rect style="fill: light-dark(#111, #222); stroke: light-dark(#333, #444)"/></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("every light-dark() in one style is replaced",
            result.find("#111") != std::string::npos &&
            result.find("#333") != std::string::npos &&
            result.find("light-dark") == std::string::npos);
    }

    // 嵌在子元素里的 style 也要处理，不能只看根节点
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><g><g>)svg"
            R"svg(<rect style="fill: light-dark(#abcdef, #fedcba)"/></g></g></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("light-dark() is replaced at any nesting depth",
            result.find("#abcdef") != std::string::npos &&
            result.find("light-dark") == std::string::npos);
    }

    // 没有 switch、没有 light-dark 的图要原样留着（结构不变）
    {
        constexpr std::string_view svg =
            R"svg(<svg xmlns="http://www.w3.org/2000/svg"><rect fill="red" width="4" height="4"/></svg>)svg";
        const auto result = process(svg, "en");
        passOrFail("an ordinary SVG passes through unchanged in substance",
            result.find("<rect") != std::string::npos &&
            result.find("red") != std::string::npos);
    }

    // 解析不了的内容要明确返回空，不能把半截 XML 交给 lunaSVG
    {
        constexpr std::string_view broken = "<svg><rect";
        passOrFail("unparseable SVG yields nothing rather than half a document",
            process(broken, "en").empty());
        passOrFail("empty input yields nothing", process("", "en").empty());
    }
}
// ===== 缩略图组件（HuabangThumbnailProvider.dll）=====
// 这是随程序交付的三个文件之一，之前一条自动化测试都没有：注册成功不等于
// 真能出图，而资源管理器只会默默显示一个通用图标，不报错也没日志。
//
// 这里直接 LoadLibrary 构建产物里的那份 DLL，走 DllGetClassObject →
// IInitializeWithStream → IThumbnailProvider::GetThumbnail，和资源管理器
// 调它的路子一样，但不依赖注册表、不受 shell 缩略图缓存干扰。

struct ThumbnailModule {
    HMODULE handle = nullptr;
    HRESULT(STDAPICALLTYPE* getClassObject)(REFCLSID, REFIID, void**) = nullptr;
    HRESULT(STDAPICALLTYPE* canUnloadNow)() = nullptr;

    ~ThumbnailModule() {
        if (handle)
            FreeLibrary(handle);
    }
};

bool loadThumbnailModule(const std::string& dllPath, ThumbnailModule& module) {
    module.handle = LoadLibraryA(dllPath.c_str());
    if (!module.handle)
        return false;

    module.getClassObject = reinterpret_cast<decltype(module.getClassObject)>(
        GetProcAddress(module.handle, "DllGetClassObject"));
    module.canUnloadNow = reinterpret_cast<decltype(module.canUnloadNow)>(
        GetProcAddress(module.handle, "DllCanUnloadNow"));
    return module.getClassObject != nullptr && module.canUnloadNow != nullptr;
}

// 每次都新建一个对象：Initialize 只允许调一次，复用会得到 ERROR_ALREADY_INITIALIZED
IInitializeWithStream* createThumbnailProvider(const ThumbnailModule& module) {
    IClassFactory* factory = nullptr;
    if (FAILED(module.getClassObject(HuabangThumbnailProviderGuids::CLSID_HuabangThumbnailProvider,
        IID_IClassFactory, reinterpret_cast<void**>(&factory))) || !factory) {
        return nullptr;
    }

    IInitializeWithStream* initializer = nullptr;
    const HRESULT created = factory->CreateInstance(nullptr, IID_IInitializeWithStream,
        reinterpret_cast<void**>(&initializer));
    factory->Release();
    return SUCCEEDED(created) ? initializer : nullptr;
}

struct ThumbnailResult {
    HRESULT hr = E_FAIL;
    int width = 0;
    int height = 0;
    WTS_ALPHATYPE alphaType = WTSAT_UNKNOWN;
    bool allZero = true;
    std::vector<uint8_t> pixels;   // BGRA，自上而下
};

ThumbnailResult renderThumbnail(const ThumbnailModule& module,
    const std::vector<uint8_t>& fileBytes, UINT requestedSize) {
    ThumbnailResult result;

    IInitializeWithStream* initializer = createThumbnailProvider(module);
    if (!initializer)
        return result;

    IStream* stream = SHCreateMemStream(fileBytes.data(), static_cast<UINT>(fileBytes.size()));
    if (!stream) {
        initializer->Release();
        return result;
    }

    const HRESULT initialized = initializer->Initialize(stream, STGM_READ);
    stream->Release();

    if (FAILED(initialized)) {
        result.hr = initialized;
        initializer->Release();
        return result;
    }

    IThumbnailProvider* provider = nullptr;
    if (FAILED(initializer->QueryInterface(IID_IThumbnailProvider,
        reinterpret_cast<void**>(&provider))) || !provider) {
        initializer->Release();
        return result;
    }

    HBITMAP bitmap = nullptr;
    result.hr = provider->GetThumbnail(requestedSize, &bitmap, &result.alphaType);

    if (SUCCEEDED(result.hr) && bitmap) {
        BITMAP info{};
        if (GetObjectW(bitmap, sizeof(info), &info) != 0) {
            result.width = info.bmWidth;
            result.height = info.bmHeight;

            // 全透明/全黑的位图也是「成功」，但用户看到的是一块空白，所以要查像素
            const size_t pixelBytes = static_cast<size_t>(info.bmWidthBytes) * info.bmHeight;
            result.pixels.resize(pixelBytes);
            if (pixelBytes > 0 &&
                GetBitmapBits(bitmap, static_cast<LONG>(pixelBytes), result.pixels.data()) != 0) {
                result.allZero = std::all_of(result.pixels.begin(), result.pixels.end(),
                    [](uint8_t value) { return value == 0; });
            }
            else {
                result.pixels.clear();
            }
        }
        DeleteObject(bitmap);
    }

    provider->Release();
    initializer->Release();
    return result;
}

// 独立子进程测峰值提交量，避免前面的测试把峰值抬高后掩盖整图分配。
// 同时读参考 PNG 核对像素；参考图在峰值采样之后解码，不污染内存指标。
int thumbnailMemoryProbe(const char* dll, const char* fixture, const char* reference) {
    ThumbnailModule module;
    if (!loadThumbnailModule(dll, module)) return 2;
    const auto bytes = readFile(fixture);
    PROCESS_MEMORY_COUNTERS before{ sizeof(PROCESS_MEMORY_COUNTERS) };
    PROCESS_MEMORY_COUNTERS after{ sizeof(PROCESS_MEMORY_COUNTERS) };
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &before, sizeof(before))) return 3;
    const auto started = std::chrono::steady_clock::now();
    const auto result = renderThumbnail(module, bytes, 256);
    const double elapsed = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - started).count();
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &after, sizeof(after))) return 3;
    const auto peakDelta = after.PeakPagefileUsage > before.PeakPagefileUsage ?
        after.PeakPagefileUsage - before.PeakPagefileUsage : 0;
    const auto expected = renderThumbnail(module, readFile(reference), 256);
    double meanError = 1000;
    int worstError = 255;
    if (!result.pixels.empty() && result.pixels.size() == expected.pixels.size()) {
        uint64_t total = 0;
        worstError = 0;
        for (size_t i = 0; i < result.pixels.size(); ++i) {
            const int difference = std::abs(int(result.pixels[i]) - int(expected.pixels[i]));
            total += difference;
            worstError = std::max(worstError, difference);
        }
        meanError = double(total) / result.pixels.size();
    }
    std::cout << "{\"success\":" << (SUCCEEDED(result.hr) && !result.allZero ? "true" : "false")
        << ",\"width\":" << result.width << ",\"height\":" << result.height
        << ",\"peakCommitDelta\":" << peakDelta << ",\"elapsedMs\":" << elapsed
        << ",\"meanError\":" << meanError << ",\"worstError\":" << worstError << "}\n";
    return SUCCEEDED(result.hr) && !result.allZero && result.width == expected.width &&
        result.height == expected.height && meanError <= 4.0 && worstError <= 32 ? 0 : 4;
}

// 自建的小型 CMYK ICC，不从用户文件或第三方软件提取 profile。
// 使用非恒等墨量曲线，使「忽略 ICC」明确产生像素失败。
int generateThumbnailProfile(const char* path, const char* rgbPath) {
    cmsHPROFILE profile = cmsCreateProfilePlaceholder(nullptr);
    cmsHPROFILE rgb = cmsCreate_sRGBProfile();
    cmsHPROFILE lab = cmsCreateLab4Profile(nullptr);
    cmsHTRANSFORM toLab = cmsCreateTransform(rgb, TYPE_RGB_DBL, lab, TYPE_Lab_DBL, INTENT_PERCEPTUAL, 0);
    cmsPipeline* pipeline = cmsPipelineAlloc(nullptr, 4, 3);
    cmsStage* table = cmsStageAllocCLut16bit(nullptr, 3, 4, 3, nullptr);
    bool ok = profile && rgb && lab && toLab && pipeline && table;
    if (ok) {
        cmsSetProfileVersion(profile, 2.1);
        cmsSetDeviceClass(profile, cmsSigOutputClass);
        cmsSetColorSpace(profile, cmsSigCmykData);
        cmsSetPCS(profile, cmsSigLabData);
        const auto sampler = +[](const cmsUInt16Number in[], cmsUInt16Number out[], void* cargo) -> cmsInt32Number {
            double color[3];
            for (size_t i = 0; i < 3; ++i)
                color[i] = std::pow((1.0 - in[i] / 65535.0) * (1.0 - in[3] / 65535.0), 0.7);
            cmsCIELab value{};
            cmsDoTransform(static_cast<cmsHTRANSFORM>(cargo), color, &value, 1);
            cmsFloat2LabEncodedV2(out, &value);
            return 1;
        };
        ok = cmsStageSampleCLut16bit(table, sampler, toLab, 0) != 0;
        if (ok) {
            ok = cmsPipelineInsertStage(pipeline, cmsAT_END, table) != 0;
            if (ok) table = nullptr; // pipeline 接管。
        }
        cmsMLU* description = cmsMLUalloc(nullptr, 1);
        if (description) cmsMLUsetASCII(description, "en", "US", "Huabang ImageViewer synthetic CMYK regression profile");
        ok = ok && description && cmsWriteTag(profile, cmsSigMediaWhitePointTag, cmsD50_XYZ()) &&
            cmsWriteTag(profile, cmsSigProfileDescriptionTag, description) &&
            cmsWriteTag(profile, cmsSigCopyrightTag, description) &&
            cmsWriteTag(profile, cmsSigAToB0Tag, pipeline) && cmsSaveProfileToFile(profile, path);
        if (description) cmsMLUfree(description);
    }
    if (table) cmsStageFree(table);
    if (pipeline) cmsPipelineFree(pipeline);
    if (toLab) cmsDeleteTransform(toLab);
    if (rgb) {
        ok = cmsSaveProfileToFile(rgb, rgbPath) && ok;
        cmsCloseProfile(rgb);
    }
    if (lab) cmsCloseProfile(lab);
    if (profile) cmsCloseProfile(profile);
    return ok ? 0 : 6;
}

// 已知解不出来的，连同原因。登记在这里而不是把素材从清单里删掉：
// 删掉等于以后谁都想不起这个缺口；登记着的话，哪天某个缺口被补上了，
// 测试会提醒把这一条拿掉。
struct ThumbnailKnownGap {
    std::string_view fileName;
    std::string_view reason;
};

constexpr std::array thumbnailKnownGaps{
    ThumbnailKnownGap{ "opencv-float.exr",
        "组件里没有 EXR 解码器：主程序靠 OpenCV 的 imgcodecs 解，而这个 DLL 不链 OpenCV。"
        "WIC 也不认 OpenEXR。" },
    ThumbnailKnownGap{ "exr_color.exr", "同上" },
    ThumbnailKnownGap{ "exr_alpha.exr", "同上" },
    ThumbnailKnownGap{ "common.jp2",
        "组件里没有 JPEG 2000 解码器：jasper.lib 虽然链进来了，但仓库里没有它的头文件；"
        "WIC 默认也不带 JP2 解码器。" },
};

bool isKnownThumbnailGap(const std::string& fileName, std::string_view& reason) {
    for (const auto& gap : thumbnailKnownGaps) {
        if (gap.fileName == fileName) {
            reason = gap.reason;
            return true;
        }
    }
    return false;
}

void expectThumbnailProvider(const std::string& dllPath, const std::vector<std::string>& fixtures) {
    ThumbnailModule module;
    if (!loadThumbnailModule(dllPath, module)) {
        ++failedTests;
        std::cerr << "FAIL thumbnail provider could not be loaded from " << dllPath << '\n';
        return;
    }
    passOrFail("the thumbnail provider DLL exports the COM entry points", true);

    for (const auto& fixture : fixtures) {
        const auto bytes = readFile(fixture);
        const auto name = std::filesystem::path(fixture).filename().string();
        if (bytes.empty()) {
            ++failedTests;
            std::cerr << "FAIL thumbnail fixture is missing or empty: " << fixture << '\n';
            continue;
        }

        const auto rendered = renderThumbnail(module, bytes, 256);
        // 不放大是对的：资源管理器要的是「最长边不超过 cx」，一张 8x8 的图
        // 拉成 256 只会糊。所以这里只要求不超限、不空、不是全零像素。
        const bool usable = SUCCEEDED(rendered.hr) &&
            rendered.width > 0 && rendered.height > 0 &&
            rendered.width <= 256 && rendered.height <= 256 &&
            !rendered.allZero;

        std::string_view reason;
        if (isKnownThumbnailGap(name, reason)) {
            if (usable) {
                ++failedTests;
                std::cerr << "FAIL " << name << " now renders a thumbnail; remove it from "
                    << "thumbnailKnownGaps so the gap list stays honest\n";
            }
            else {
                ++passedTests;
                std::cout << "PASS " << name << " has no thumbnail, as documented ("
                    << reason << ")\n";
            }
            continue;
        }

        if (!usable) {
            ++failedTests;
            std::cerr << "FAIL the thumbnail provider renders " << name
                << ": hr=0x" << std::hex << static_cast<unsigned>(rendered.hr) << std::dec
                << " size=" << rendered.width << 'x' << rendered.height
                << " blank=" << (rendered.allZero ? "yes" : "no") << '\n';
        }
        else {
            ++passedTests;
            std::cout << "PASS the thumbnail provider renders " << name
                << " at " << rendered.width << 'x' << rendered.height << '\n';
        }
    }

    // 「出图了」不等于「出对了」：通道顺序搞反、通道错位这类错照样「有图」。
    // 语料里几组素材是同一张源图导出的不同格式，拿其中最可信的一个当基准逐像素比。
    //
    // 比之前要先还原预乘。交出去的位图是预乘过的，而有些格式压根没有透明通道
    // （Sun raster），直接比会差出 127——第一次写这条测试就是这么误判成
    // 「解码错了」的，实际是在拿预乘值和不透明值做比较。
    {
        const auto findFixture = [&fixtures](std::string_view fileName) {
            return std::find_if(fixtures.begin(), fixtures.end(),
                [fileName](const std::string& path) {
                    return std::filesystem::path(path).filename() == fileName;
                });
        };

        const auto comparePixels = [&](std::string_view referenceName,
            const std::vector<std::string_view>& candidates, uint32_t renderSize) {
            const auto referencePath = findFixture(referenceName);
            if (referencePath == fixtures.end()) {
                ++failedTests;
                std::cerr << "FAIL " << referenceName << " was not provided as a pixel reference\n";
                return;
            }

            const auto reference = renderThumbnail(module, readFile(*referencePath), renderSize);
            for (const auto candidateName : candidates) {
                const auto candidatePath = findFixture(candidateName);
                if (candidatePath == fixtures.end()) {
                    ++failedTests;
                    std::cerr << "FAIL comparison fixture was not provided: "
                        << candidateName << '\n';
                    continue;
                }

                const auto candidate = renderThumbnail(module, readFile(*candidatePath), renderSize);
                if (reference.pixels.empty() ||
                    candidate.pixels.size() != reference.pixels.size()) {
                    ++failedTests;
                    std::cerr << "FAIL " << candidateName << " does not decode to the same size as "
                        << referenceName << '\n';
                    continue;
                }

                // 还原预乘后再比 B/G/R；全透明的像素没有颜色可比，跳过
                const auto straighten = [](int premultiplied, int alpha) {
                    return alpha <= 0 ? 0 : std::clamp(premultiplied * 255 / alpha, 0, 255);
                };

                uint64_t total = 0;
                int worst = 0;
                size_t compared = 0;
                for (size_t offset = 0; offset + 3 < reference.pixels.size(); offset += 4) {
                    const int referenceAlpha = reference.pixels[offset + 3];
                    const int candidateAlpha = candidate.pixels[offset + 3];
                    if (referenceAlpha <= 8 || candidateAlpha <= 8) {
                        continue;
                    }
                    for (int channel = 0; channel < 3; ++channel) {
                        const int difference = std::abs(
                            straighten(reference.pixels[offset + channel], referenceAlpha) -
                            straighten(candidate.pixels[offset + channel], candidateAlpha));
                        total += static_cast<uint64_t>(difference);
                        worst = std::max(worst, difference);
                        ++compared;
                    }
                }

                if (compared == 0) {
                    ++failedTests;
                    std::cerr << "FAIL " << candidateName << " had no comparable opaque pixels\n";
                    continue;
                }

                const double mean = static_cast<double>(total) / compared;
                if (mean > 2.0 || worst > 24) {
                    ++failedTests;
                    std::cerr << "FAIL " << candidateName << " does not match " << referenceName
                        << " (mean " << mean << ", worst " << worst << ")\n";
                }
                else {
                    ++passedTests;
                    std::cout << "PASS " << candidateName << " decodes to the same picture as "
                        << referenceName << " (mean " << mean << ", worst " << worst << ")\n";
                }
            }
        };

        // common.* 是同一张 160x80 参考图导出的各种格式。基准用 PNG，它走 WIC 最可信。
        comparePixels("common.png",
            { "common.tga", "common.ras", "common.sr", "common.pcx" }, 160);

        // 三张 PSD 同源（ImageMagick 比 psd_8bit 和 psd_16bit 的 RMSE 是 0），
        // 和 common.* 不是同一张图，所以单独一组。
        // 16 位那张是 RLE 压缩的，stb 解它会从第二个通道起全部错位——出图但颜色是错的，
        // 这一条就是为了盯住「出的图对不对」而不只是「有没有图」。
        comparePixels("psd_8bit.psd", { "psd_16bit.psd", "psd_alpha.psd" }, 160);
    }

    const auto& first = fixtures.front();

    // 请求一个很小的尺寸也要出图：资源管理器的「小图标」视图就是这么要的
    {
        const auto small = renderThumbnail(module, readFile(first), 32);
        passOrFail("a 32-pixel request is honoured",
            SUCCEEDED(small.hr) && small.width > 0 && small.height > 0 &&
            small.width <= 32 && small.height <= 32 && !small.allZero);
    }

    // cx 为 0 必须失败而不是除零
    passOrFail("a zero-size request is rejected", FAILED(renderThumbnail(module, readFile(first), 0).hr));

    // 没 Initialize 就 GetThumbnail 要失败
    {
        IInitializeWithStream* initializer = createThumbnailProvider(module);
        IThumbnailProvider* provider = nullptr;
        HRESULT hr = S_OK;
        if (initializer && SUCCEEDED(initializer->QueryInterface(IID_IThumbnailProvider,
            reinterpret_cast<void**>(&provider))) && provider) {
            HBITMAP bitmap = nullptr;
            WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
            hr = provider->GetThumbnail(256, &bitmap, &alpha);
            if (bitmap)
                DeleteObject(bitmap);
            provider->Release();
        }
        if (initializer)
            initializer->Release();
        passOrFail("GetThumbnail before Initialize fails instead of reading uninitialized data",
            FAILED(hr));
    }

    // 同一个对象 Initialize 两次要被拒绝（COM 契约）
    {
        const auto bytes = readFile(first);
        IInitializeWithStream* initializer = createThumbnailProvider(module);
        HRESULT second = S_OK;
        if (initializer) {
            IStream* once = SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size()));
            IStream* again = SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size()));
            if (once && again) {
                initializer->Initialize(once, STGM_READ);
                second = initializer->Initialize(again, STGM_READ);
            }
            if (once) once->Release();
            if (again) again->Release();
            initializer->Release();
        }
        passOrFail("initializing twice is refused", FAILED(second));
    }

    // 空流和坏数据都要干净地失败，不能崩、不能返回一张空图
    {
        IInitializeWithStream* initializer = createThumbnailProvider(module);
        HRESULT hr = S_OK;
        if (initializer) {
            IStream* stream = SHCreateMemStream(nullptr, 0);
            if (stream) {
                hr = initializer->Initialize(stream, STGM_READ);
                stream->Release();
            }
            initializer->Release();
        }
        passOrFail("an empty stream is refused", FAILED(hr));
    }
    {
        std::vector<uint8_t> garbage(4096);
        for (size_t index = 0; index < garbage.size(); ++index)
            garbage[index] = static_cast<uint8_t>(index * 31 + 7);
        passOrFail("random bytes fail cleanly instead of producing a blank thumbnail",
            FAILED(renderThumbnail(module, garbage, 256).hr));
    }

    // 截断的文件同样不能崩。资源管理器会对正在下载的文件调缩略图。
    {
        auto truncated = readFile(first);
        truncated.resize(truncated.size() / 3);
        const auto rendered = renderThumbnail(module, truncated, 256);
        passOrFail("a truncated file is handled without crashing",
            FAILED(rendered.hr) || (rendered.width > 0 && rendered.height > 0));
    }

    // 不认识的接口要返回 E_NOINTERFACE，而不是硬塞一个指针回去
    {
        IInitializeWithStream* initializer = createThumbnailProvider(module);
        void* unexpected = reinterpret_cast<void*>(static_cast<uintptr_t>(0xDEAD));
        HRESULT hr = S_OK;
        if (initializer) {
            hr = initializer->QueryInterface(IID_IPersistFile, &unexpected);
            initializer->Release();
        }
        passOrFail("an unsupported interface is refused and the out pointer is cleared",
            hr == E_NOINTERFACE && unexpected == nullptr);
    }

    // 所有对象都放掉之后 DllCanUnloadNow 要说「可以卸了」，否则资源管理器
    // 会一直占着这个 DLL，升级时文件被锁住
    passOrFail("the module reports it can be unloaded once every object is released",
        module.canUnloadNow() == S_OK);
}

// ===== 打印的逐像素处理（PrintAdjustments.h）=====
// 这类错只有纸出来才看得见：界面不报错，预览图又小，偏一点根本看不出来。
// 以前 100% 的对比度配 50% 的亮度会让暗部算出 NaN（pow(负数, 非整数)），
// 转成字节的结果是平台说了算的——这里把每条边界都钉住。

void expectPrintAdjustments() {
    using namespace PrintAdjustments;

    // 100 / 100 是「不增不减」，必须一个像素都不动
    {
        const double contrast = contrastFactor(100);
        const double exponent = brightnessExponent(100);
        bool identity = true;
        for (int sample = 0; sample < 256; ++sample) {
            if (adjustSample(static_cast<uint8_t>(sample), contrast, exponent) != sample) {
                identity = false;
                break;
            }
        }
        passOrFail("brightness 100 and contrast 100 leave every sample untouched", identity);
    }

    // 扫一遍全部 201x201 种滑块组合：系数要有限，曲线要单调不降。
    // 曲线不单调意味着某一段被算坏了——以前暗部会经过 pow(负数, 非整数) = NaN，
    // 虽然 NaN 转整数正好也落到 0、结果看起来没变，但那是靠运气，换平台就不一定。
    // 现在先夹到 0~255 再做伽马，整条曲线都有定义。
    {
        bool healthy = true;
        for (uint32_t brightness = 0; brightness <= 200 && healthy; ++brightness) {
            for (uint32_t contrast = 0; contrast <= 200 && healthy; ++contrast) {
                const double contrastValue = contrastFactor(contrast);
                const double exponent = brightnessExponent(brightness);
                if (!std::isfinite(contrastValue) || !std::isfinite(exponent)) {
                    healthy = false;
                    break;
                }
                uint8_t previous = adjustSample(0, contrastValue, exponent);
                for (int sample = 1; sample < 256; ++sample) {
                    const uint8_t current = adjustSample(static_cast<uint8_t>(sample),
                        contrastValue, exponent);
                    if (current < previous) {
                        healthy = false;
                        break;
                    }
                    previous = current;
                }
            }
        }
        passOrFail("every slider combination yields a finite, non-decreasing curve", healthy);
    }

    // 对比度拉满、亮度压低，这正是以前会算出 NaN 的那一格。
    // 纯黑要留在黑，纯白要留在白，中灰不能塌成 0。
    {
        const double contrast = contrastFactor(200);
        const double exponent = brightnessExponent(50);
        const uint8_t black = adjustSample(0, contrast, exponent);
        const uint8_t white = adjustSample(255, contrast, exponent);
        const uint8_t light = adjustSample(200, contrast, exponent);
        passOrFail("maximum contrast with low brightness keeps black black and white white",
            black == 0 && white == 255 && light > 0);
    }

    // 对比度为 0 时整张图塌成中灰（128 对应的那个值），这是定义行为
    {
        const double contrast = contrastFactor(0);
        const double exponent = brightnessExponent(100);
        const uint8_t dark = adjustSample(0, contrast, exponent);
        const uint8_t bright = adjustSample(255, contrast, exponent);
        passOrFail("zero contrast collapses every sample to the same value", dark == bright);
    }

    // 亮度在合法区间内单调：数值大的输入出来不会更暗
    {
        bool monotonic = true;
        for (uint32_t brightness : { 1u, 50u, 100u, 150u, 199u }) {
            const double contrast = contrastFactor(100);
            const double exponent = brightnessExponent(brightness);
            for (int sample = 1; sample < 256 && monotonic; ++sample) {
                if (adjustSample(static_cast<uint8_t>(sample), contrast, exponent) <
                    adjustSample(static_cast<uint8_t>(sample - 1), contrast, exponent)) {
                    monotonic = false;
                }
            }
        }
        passOrFail("the brightness curve never makes a lighter sample darker", monotonic);
    }

    // 亮度越高整体越亮
    {
        const double contrast = contrastFactor(100);
        const uint8_t dim = adjustSample(128, contrast, brightnessExponent(50));
        const uint8_t normal = adjustSample(128, contrast, brightnessExponent(100));
        const uint8_t bright = adjustSample(128, contrast, brightnessExponent(150));
        passOrFail("raising the brightness slider brightens mid gray", dim < normal && normal < bright);
    }

    // 越界参数按文档回落（亮度夹到 1~199，对比度夹到 0~200），不能除零也不能爆
    passOrFail("out-of-range sliders fall back to the clamped ends",
        brightnessExponent(0) == brightnessExponent(1) &&
        brightnessExponent(1000) == brightnessExponent(199) &&
        contrastFactor(1000) == contrastFactor(200));

    // 整块像素：alpha 不能被动
    {
        std::vector<uint8_t> pixels{
            10, 20, 30, 77,
            200, 210, 220, 88
        };
        applyBrightnessContrast(pixels.data(), 2, 1, 4, 8, 180, 160);
        passOrFail("brightness and contrast leave the alpha channel alone",
            pixels[3] == 77 && pixels[7] == 88);
    }

    // 带步长（Mat 的 ROI 或者有行填充）时不能越过行尾去改别人的数据
    {
        constexpr int width = 2;
        constexpr int height = 2;
        constexpr size_t stride = 10;      // 每行 6 字节有效 + 4 字节填充
        std::vector<uint8_t> pixels(stride * height, 0xAA);
        applyBrightnessContrast(pixels.data(), width, height, 3, stride, 1, 200);
        bool paddingIntact = true;
        for (int y = 0; y < height; ++y) {
            for (size_t offset = width * 3; offset < stride; ++offset) {
                if (pixels[y * stride + offset] != 0xAA) {
                    paddingIntact = false;
                }
            }
        }
        passOrFail("row padding is not touched", paddingIntact);
    }

    // 烂输入不能崩
    {
        std::vector<uint8_t> pixels(12, 128);
        applyBrightnessContrast(nullptr, 2, 2, 3, 6, 100, 100);
        applyBrightnessContrast(pixels.data(), 0, 2, 3, 6, 100, 100);
        applyBrightnessContrast(pixels.data(), 2, 0, 3, 6, 100, 100);
        applyBrightnessContrast(pixels.data(), 2, 2, 1, 2, 100, 100);   // 单通道不处理
        passOrFail("degenerate buffers are ignored instead of crashing", pixels[0] == 128);
    }

    // 反相
    {
        std::vector<uint8_t> pixels{ 0, 128, 255, 40 };
        invertColors(pixels.data(), 1, 1, 4, 4);
        passOrFail("inverting flips BGR and keeps alpha",
            pixels[0] == 255 && pixels[1] == 127 && pixels[2] == 0 && pixels[3] == 40);
    }
    {
        std::vector<uint8_t> pixels{ 1, 2, 3 };
        invertColors(pixels.data(), 1, 1, 3, 3);
        invertColors(pixels.data(), 1, 1, 3, 3);
        passOrFail("inverting twice returns the original",
            pixels[0] == 1 && pixels[1] == 2 && pixels[2] == 3);
    }

    // 抖动：输出只能是 0 或 255
    {
        constexpr int width = 32;
        constexpr int height = 32;
        std::vector<uint8_t> gray(static_cast<size_t>(width) * height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                gray[static_cast<size_t>(y) * width + x] = static_cast<uint8_t>(x * 255 / (width - 1));

        floydSteinbergDither(gray.data(), width, height, width);
        const bool binary = std::all_of(gray.begin(), gray.end(),
            [](uint8_t value) { return value == 0 || value == 255; });
        passOrFail("dithering leaves only pure black and pure white", binary);
    }

    // 抖动要保住整体明暗：一张 50% 灰应当出来大约一半黑一半白
    {
        constexpr int width = 64;
        constexpr int height = 64;
        std::vector<uint8_t> gray(static_cast<size_t>(width) * height, 128);
        floydSteinbergDither(gray.data(), width, height, width);
        const size_t white = static_cast<size_t>(std::count(gray.begin(), gray.end(), 255));
        const double ratio = static_cast<double>(white) / gray.size();
        passOrFail("dithering a 50% gray keeps about half the dots white",
            ratio > 0.35 && ratio < 0.65);
    }

    // 纯黑和纯白不该被抖出噪点
    {
        constexpr int width = 16;
        constexpr int height = 16;
        std::vector<uint8_t> black(static_cast<size_t>(width) * height, 0);
        std::vector<uint8_t> white(static_cast<size_t>(width) * height, 255);
        floydSteinbergDither(black.data(), width, height, width);
        floydSteinbergDither(white.data(), width, height, width);
        passOrFail("dithering a flat black or white image adds no speckles",
            std::all_of(black.begin(), black.end(), [](uint8_t v) { return v == 0; }) &&
            std::all_of(white.begin(), white.end(), [](uint8_t v) { return v == 255; }));
    }

    // 抖动也要尊重步长，不能踩到行填充
    {
        constexpr int width = 8;
        constexpr int height = 8;
        constexpr size_t stride = 12;
        std::vector<uint8_t> gray(stride * height, 0x5A);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                gray[y * stride + x] = 128;

        floydSteinbergDither(gray.data(), width, height, stride);
        bool paddingIntact = true;
        for (int y = 0; y < height; ++y)
            for (size_t offset = width; offset < stride; ++offset)
                if (gray[y * stride + offset] != 0x5A)
                    paddingIntact = false;
        passOrFail("dithering respects the row stride", paddingIntact);
    }

    // 单像素、单行、单列都不能越界
    {
        std::vector<uint8_t> one{ 130 };
        floydSteinbergDither(one.data(), 1, 1, 1);
        std::vector<uint8_t> row(5, 130);
        floydSteinbergDither(row.data(), 5, 1, 5);
        std::vector<uint8_t> column(5, 130);
        floydSteinbergDither(column.data(), 1, 5, 1);
        floydSteinbergDither(nullptr, 4, 4, 4);
        passOrFail("dithering handles single pixels, rows, and columns",
            one[0] == 255 &&
            std::all_of(row.begin(), row.end(), [](uint8_t v) { return v == 0 || v == 255; }) &&
            std::all_of(column.begin(), column.end(), [](uint8_t v) { return v == 0 || v == 255; }));
    }
}
// ===== EXIF 的分数值（RationalText.h）=====
// EXIF 里曝光时间、光圈、焦距、曝光补偿全是「分子/分母」存的。折错了不会崩，
// 只会在信息面板上显示一个错数字——而那种错没人会专门去核。

void expectRationalText() {
    using RationalText::fromFraction;

    // 常见的几种真实值
    passOrFail("a shutter speed folds to two decimals", fromFraction("1/125") == "0.01");
    passOrFail("an f-number folds to two decimals", fromFraction("28/10") == "2.80");
    passOrFail("a focal length folds to two decimals", fromFraction("240/10") == "24");
    passOrFail("a whole number drops the decimal point", fromFraction("100/1") == "100");
    passOrFail("one third keeps two decimals", fromFraction("1/3") == "0.33");
    passOrFail("zero over anything is zero", fromFraction("0/5") == "0");

    // 负值：曝光补偿常常是负的，负号只能作用一次
    passOrFail("a negative exposure bias keeps its sign", fromFraction("-1/2") == "-0.50");
    passOrFail("a negative whole number drops the decimal point", fromFraction("-6/2") == "-3");
    // -1/1000 折完正好是 -0.00，去掉小数部分会剩一个「-0」，那不是人会写的数
    passOrFail("a tiny negative value does not print as minus zero",
        fromFraction("-1/1000") == "0");

    // 分母为 0 当作 1：相机写出坏值时宁可显示分子，也不要崩或者显示 inf
    passOrFail("a zero denominator falls back to the numerator", fromFraction("7/0") == "7");

    // 格式不对就返回空串，让上层原样显示原始值
    passOrFail("an empty string yields nothing", fromFraction("").empty());
    passOrFail("a lone minus sign yields nothing", fromFraction("-").empty());
    passOrFail("a plain number without a slash yields nothing", fromFraction("125").empty());
    passOrFail("two slashes yield nothing", fromFraction("1/2/3").empty());
    passOrFail("a slash with nothing before it yields nothing",
        fromFraction("/125").empty() && fromFraction("-/125").empty());
    passOrFail("a slash with nothing after it yields nothing", fromFraction("125/").empty());
    passOrFail("letters and spaces yield nothing",
        fromFraction("1/12a").empty() && fromFraction("1 / 2").empty() &&
        fromFraction("f/2.8").empty());
    passOrFail("a negative denominator yields nothing", fromFraction("1/-2").empty());
    passOrFail("a plus sign yields nothing", fromFraction("+1/2").empty());

    // 位数多到 long long 装不下时返回空串，不能给出一个截断的数
    passOrFail("an out-of-range value yields nothing rather than a truncated number",
        fromFraction("99999999999999999999999/1").empty());

    // 很大但装得下的值要算对
    passOrFail("a large in-range value still folds",
        fromFraction("1000000/8") == "125000");
}
}

void expectAssociationRegistration() {
    const std::wstring sandboxKey = L"Software\\HuabangImageViewerTests\\Association-" +
        std::to_wstring(GetCurrentProcessId());
    HKEY sandbox = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, sandboxKey.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS,
        nullptr, &sandbox, nullptr) != ERROR_SUCCESS) {
        passOrFail("association registry sandbox can be created", false); return;
    }
    const auto overridden = RegOverridePredefKey(HKEY_CURRENT_USER, sandbox);
    if (overridden != ERROR_SUCCESS) {
        RegCloseKey(sandbox); RegistryWriter::deleteKey(HKEY_CURRENT_USER,sandboxKey);
        passOrFail("association registry sandbox can be activated", false); return;
    }
    // 所有生产注册操作只落在此进程的沙箱，绝不触碰用户默认应用。
    FileAssociationManager manager(L"C:\\HuabangViewer Association Test\\huabang-imageviewer.exe");
    RegistryWriter::setString(HKEY_CURRENT_USER,L"Software\\Classes\\.png",L"",L"Other.Image");
    RegistryWriter::setString(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.png\\UserChoice",L"ProgId",L"Other.Image");
    const auto registered = manager.ManageFileAssociations({L"png",L"jpg"},{});
    passOrFail("association registers capabilities and quoted open commands without overriding user defaults",
        registered.associationSucceeded && registered.defaultSelectionRequired &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,L"Software\\RegisteredApplications",L"HuabangImageViewer") == L"Software\\HuabangImageViewer\\Capabilities" &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,L"Software\\HuabangImageViewer\\Capabilities\\FileAssociations",L".png") == FileAssociationNaming::BuildProgId(L"png") &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,FileAssociationNaming::BuildProgIdKey(L"png")+L"\\shell\\open\\command",L"") == L"\"C:\\HuabangViewer Association Test\\huabang-imageviewer.exe\" \"%1\"" &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,L"Software\\Classes\\.png",L"") == L"Other.Image" &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.png\\UserChoice",L"ProgId") == L"Other.Image");
    const auto removed = manager.ManageFileAssociations({}, {L"png",L"jpg"});
    passOrFail("unregistering cleans our capabilities but preserves another app and UserChoice",
        removed.associationSucceeded && !removed.defaultSelectionRequired &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,L"Software\\HuabangImageViewer\\Capabilities\\FileAssociations",L".png").empty() &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,L"Software\\Classes\\.png",L"") == L"Other.Image" &&
        RegistryWriter::queryString(HKEY_CURRENT_USER,L"Software\\Classes\\.jpg",L"").empty());
    RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);
    RegCloseKey(sandbox);
    passOrFail("association registry sandbox is removed after tests", RegistryWriter::deleteKey(HKEY_CURRENT_USER,sandboxKey));
}

// 改名迁移（YeImageViewer → Huabang ImageViewer，见 LegacyRegistration.h）：全部在本进程的注册表沙箱和临时目录里做。
void expectLegacyMigration() {
    {
        const auto dir = std::filesystem::temp_directory_path() / (L"HuabangLegacyFiles-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::remove_all(dir); std::filesystem::create_directories(dir);
        std::ofstream(dir / L"YeImageViewer.db", std::ios::binary) << "old-settings";
        std::ofstream(dir / L"YeImageViewer.color-picker.ini", std::ios::binary) << "YeImageViewer.ColorPicker 5\n";
        const int moved = LegacyRegistration::migrateSettingFiles(dir);
        std::ifstream settings(dir / L"huabang-imageviewer.db", std::ios::binary); std::string content; std::getline(settings, content); settings.close();
        passOrFail("legacy settings and picker files are renamed to the new names with their content",
            moved == 2 && content == "old-settings" && std::filesystem::exists(dir / L"huabang-imageviewer.color-picker.ini") &&
            !std::filesystem::exists(dir / L"YeImageViewer.db") && !std::filesystem::exists(dir / L"YeImageViewer.color-picker.ini"));
        std::ofstream(dir / L"YeImageViewer.db", std::ios::binary) << "stale";
        passOrFail("an existing new settings file is never overwritten by a leftover old one",
            LegacyRegistration::migrateSettingFiles(dir) == 0 && std::filesystem::exists(dir / L"YeImageViewer.db"));
        std::filesystem::remove_all(dir);
    }
    const std::wstring sandboxKey = L"Software\\HuabangImageViewerTests\\Legacy-" + std::to_wstring(GetCurrentProcessId());
    HKEY sandbox = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, sandboxKey.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &sandbox, nullptr) != ERROR_SUCCESS ||
        RegOverridePredefKey(HKEY_CURRENT_USER, sandbox) != ERROR_SUCCESS) {
        if (sandbox) RegCloseKey(sandbox);
        passOrFail("legacy registry sandbox can be activated", false); return;
    }
    const auto q = [](const std::wstring& key, const wchar_t* name) { return RegistryWriter::queryString(HKEY_CURRENT_USER, key, name ? name : L""); };
    const std::wstring oldCommand = L"\"C:\\Old Viewer\\YeImageViewer.exe\" \"%1\"";
    RegistryWriter::setString(HKEY_CURRENT_USER, L"Software\\YeImageViewer\\Capabilities\\FileAssociations", L".png", L"YeImageViewer.ImageFile.png");
    RegistryWriter::setString(HKEY_CURRENT_USER, L"Software\\Classes\\YeImageViewer.ImageFile.png", L"", L"YeImageViewer png 图像");
    RegistryWriter::setString(HKEY_CURRENT_USER, L"Software\\Classes\\YeImageViewer.ImageFile.png\\shell\\open\\command", L"", oldCommand);
    RegistryWriter::setString(HKEY_CURRENT_USER, L"Software\\Classes\\.png", L"", L"YeImageViewer.ImageFile.png");
    RegistryWriter::setString(HKEY_CURRENT_USER, L"Software\\Classes\\.png\\OpenWithProgids", L"YeImageViewer.ImageFile.png", L"");
    RegistryWriter::setString(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\YeImageViewer.exe\\shell\\open\\command", L"", oldCommand);
    RegistryWriter::setString(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"YeImageViewer", L"Software\\YeImageViewer\\Capabilities");

    const auto elsewhere = LegacyRegistration::migrateRegistry(L"C:\\Temp Copy\\huabang-imageviewer.exe");
    passOrFail("a copy running from another folder (tests, USB) never touches the old registration",
        !elsewhere.ran && LegacyRegistration::keyExists(HKEY_CURRENT_USER, L"Software\\YeImageViewer") &&
        q(L"Software\\Classes\\YeImageViewer.ImageFile.png\\shell\\open\\command", nullptr) == oldCommand);

    const auto migrated = LegacyRegistration::migrateRegistry(L"C:\\Old Viewer\\huabang-imageviewer.exe");
    const std::wstring newCommand = L"\"C:\\Old Viewer\\huabang-imageviewer.exe\" \"%1\"";
    passOrFail("in-place upgrade re-registers old associations under the new names",
        migrated.ran && migrated.extensions == 1 && migrated.associationsOk &&
        q(L"Software\\Classes\\.png", nullptr) == FileAssociationNaming::BuildProgId(L"png") &&
        q(FileAssociationNaming::BuildProgIdKey(L"png") + L"\\shell\\open\\command", nullptr) == newCommand &&
        q(L"Software\\RegisteredApplications", L"HuabangImageViewer") == L"Software\\HuabangImageViewer\\Capabilities");
    passOrFail("the old ProgId stays (UserChoice may point at it) but now opens the new exe",
        q(L"Software\\Classes\\YeImageViewer.ImageFile.png\\shell\\open\\command", nullptr) == newCommand);
    passOrFail("old application entries are cleaned up and migration runs only once",
        !LegacyRegistration::keyExists(HKEY_CURRENT_USER, L"Software\\YeImageViewer") &&
        !LegacyRegistration::keyExists(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\YeImageViewer.exe") &&
        q(L"Software\\RegisteredApplications", L"YeImageViewer").empty() &&
        q(L"Software\\Classes\\.png\\OpenWithProgids", L"YeImageViewer.ImageFile.png").empty() &&
        !LegacyRegistration::migrateRegistry(L"C:\\Old Viewer\\huabang-imageviewer.exe").ran);
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    RegCloseKey(sandbox);
    passOrFail("legacy registry sandbox is removed after tests", RegistryWriter::deleteKey(HKEY_CURRENT_USER, sandboxKey));
}

void expectPanPolicies() {
    std::array<uint32_t,777> oldActual{};
    ViewingOptions::initialize(oldActual.data(), oldActual.size(), true, true);
    passOrFail("legacy preferred actual size migrates to the shared default scaling rule", oldActual[ViewingOptions::SCALE] == 1);
    const auto handSource = readFile((std::filesystem::path(__FILE__).parent_path().parent_path() /
        "HuabangImageViewer/file/icons/hand.svg").string());
    const auto handRenderer = SvgRenderer::create(handSource);
    passOrFail("hand icon uses the existing SVG rendering pipeline", handRenderer && !handRenderer->renderToBitmap(80,80).empty());
    // 拖动全自动（v1.39.1）：加速上限只看图片超出视口的倍数，不再读任何设置。
    passOrFail("automatic drag never accelerates an image that barely overflows",
        PanPolicy::maximumGain(0.5) == 1 && PanPolicy::maximumGain(1) == 1 && PanPolicy::maximumGain(1.5) == 1);
    passOrFail("automatic drag ceiling grows with overflow and is capped",
        PanPolicy::maximumGain(3) == 2.5 && PanPolicy::maximumGain(6) == 5.5 &&
        PanPolicy::maximumGain(100) == 8 && PanPolicy::maximumGain(std::nan("")) == 1);
    PanPolicy::Gesture gesture;
    const auto fine = gesture.move(100, -100, .001, 96, 10, true);
    passOrFail("Shift drag is a quarter-speed precision move", fine.x == 25 && fine.y == -25);
    gesture.reset();
    int accumulated = 0;
    for (int i=0; i<100; ++i) accumulated += gesture.move(1, 0, .01, 96, 10, true).x;
    passOrFail("precision preserves subpixel residual instead of losing one-pixel moves", accumulated == 25);
    gesture.reset();
    const auto first = gesture.move(100,0,.1,96,1,false);
    const auto held = gesture.move(100,0,.1,96,1,true);
    const auto last = gesture.move(100,0,.1,96,1,false);
    passOrFail("Shift changes only subsequent gesture increments without jumps", first.x == 100 && held.x == 25 && last.x == 100);
    for (const double overflow : {1.0, 1.4, 2.0, 4.0, 10.0, 50.0}) {
        gesture.reset();
        int slow=0;
        for (int i=0; i<1000; ++i) slow += gesture.move(1,0,.025,96,overflow,false).x;
        passOrFail("slow long-distance drag stays strictly one-to-one for every image size", slow == 1000);
        gesture.reset();
        const auto coalesced = gesture.move(50, 0, 2, 96, overflow, false);
        passOrFail("coalesced slow pointer input must not be interpreted as fast movement", coalesced.x == 50);
        const auto stationary = gesture.move(0,0,.05,96,overflow,false);
        passOrFail("stationary pointer never creates motion", stationary.x == 0 && stationary.y == 0);
    }
    auto fastDrag = [&](double overflow) {
        gesture.reset(); int total = 0;
        for (int i=0; i<20; ++i) total += gesture.move(20,0,.02,96,overflow,false).x;
        return total;
    };
    const int barely = fastDrag(1.3), medium = fastDrag(3), huge = fastDrag(20);
    passOrFail("fast drag on an image barely larger than the window stays one-to-one", barely == 400);
    passOrFail("fast drag accelerates more the further the image overflows", 400 < medium && medium < huge);
    const auto reverse = gesture.move(-20,0,.02,96,20,false);
    const auto decelerate = gesture.move(1,0,.1,96,20,false);
    passOrFail("reversal and slow-down immediately reduce acceleration", reverse.x >= -21 && decelerate.x <= 2);
    gesture.reset();
    const auto locked = gesture.move(100,100,.01,96,20,false,false,true);
    passOrFail("non-overflow axis remains locked during accelerated drag", locked.x == 0 && locked.y >= 100);
    passOrFail("drag boundaries use viewport overflow rather than image half-size",
        PanPolicy::limit(300,800) == 0 && PanPolicy::limit(1200,800) == 200);
    for (int dpi : {96,144,192}) for (int width : {620,1280,3840}) {
        const auto flip = OverlayLayout::flipVerticalRect(width,720,dpi);
        const auto picker = OverlayLayout::screenPickerRect(width,720,dpi);
        const auto previous = OverlayLayout::toolbarPreviousRect(width,720,dpi);
        const auto toolbar = OverlayLayout::toolbarRect(width,720,dpi);
        const int separator = toolbar.x + OverlayLayout::scaled(OverlayLayout::BASE_TOOLBAR_PADDING +
            OverlayLayout::TOOLBAR_SEPARATORS[1], OverlayLayout::toolbarScale(width,dpi));
        passOrFail("toolbar no longer reserves a hand button between the picker and navigation",
            flip.x+flip.width <= picker.x && picker.x+picker.width <= separator && separator < previous.x &&
            previous.x - (picker.x+picker.width) <= OverlayLayout::scaled(24, OverlayLayout::toolbarScale(width,dpi)));
    }
}

void expectKineticPan() {
    for (uint32_t level = 0; level < 9; ++level) {
        std::array<uint32_t, 777> old{};
        old[PanOptions::BASE] = PanOptions::MAGIC; old[PanOptions::BASE + 1] = 1;
        old[PanOptions::SENSITIVITY] = level; old[PanOptions::MODE] = 1; old[PanOptions::FIXED] = 11;
        old[KineticOptions::BASE] = KineticOptions::MAGIC; old[KineticOptions::BASE + 1] = 1;
        old[KineticOptions::SENSITIVITY] = level; old[KineticOptions::ENABLED] = 1; old[700] = 123;
        PanOptions::initialize(old.data(), old.size()); KineticOptions::initialize(old.data(), old.size());
        passOrFail("legacy sensitivity numbers and independent settings are preserved without remapping",
            old[PanOptions::SENSITIVITY] == level && old[KineticOptions::SENSITIVITY] == level &&
            old[PanOptions::FIXED] == 11 && old[KineticOptions::ENABLED] == 1 && old[700] == 123);
    }
    KeyboardPanMotion::Motion fastFrames, slowFrames;
    double fastDistance = 0, slowDistance = 0;
    for (int i=0;i<120;++i) fastDistance += fastFrames.move({0,-1},1.0/120,800).y;
    for (int i=0;i<30;++i) slowDistance += slowFrames.move({0,-1},1.0/30,800).y;
    passOrFail("continuous keyboard pan has the same distance at 30 and 120 FPS",
        fastDistance < -700 && std::abs(fastDistance-slowDistance) <= 1);
    fastFrames.reset();
    const auto stalled = fastFrames.move({0,-1},10,800);
    passOrFail("keyboard pan does not jump after a scheduling stall", std::abs(stalled.y) < 40);
    fastFrames.reset(); const auto diagonal = fastFrames.move({1,1},.05,800);
    slowFrames.reset(); const auto straight = slowFrames.move({1,0},.05,800);
    passOrFail("diagonal keyboard pan is normalized rather than accelerated", std::hypot(diagonal.x,diagonal.y) <= straight.x + 1);
    passOrFail("opposite held pan keys cancel immediately", fastFrames.move({0,0},.05,800).x == 0);
    KineticPan::Motion extended;
    extended.start({0,-1200},19,800,600);
    passOrFail("level twenty extends the legacy strength range instead of repartitioning nine levels",
        std::abs(extended.duration()-1.605) < 1e-6);
    std::array<uint32_t, 777> settings{};
    settings[PanOptions::FIXED] = 11; settings[700] = 123;
    KineticOptions::initialize(settings.data(), settings.size());
    passOrFail("inertia defaults off at sensitivity five without touching drag or foreign settings",
        settings[KineticOptions::ENABLED] == 0 && settings[KineticOptions::SENSITIVITY] == 4 &&
        settings[PanOptions::FIXED] == 11 && settings[700] == 123);
    settings[KineticOptions::ENABLED] = 1; settings[KineticOptions::SENSITIVITY] = 8;
    KineticOptions::initialize(settings.data(), settings.size());
    passOrFail("valid independent inertia settings survive validation",
        settings[KineticOptions::ENABLED] == 1 && settings[KineticOptions::SENSITIVITY] == 8);
    settings[KineticOptions::SENSITIVITY] = 99;
    KineticOptions::initialize(settings.data(), settings.size());
    passOrFail("corrupted inertia sensitivity returns to the safe fifth level", settings[KineticOptions::SENSITIVITY] == 4);
    settings[KineticOptions::BASE] = 0;
    KineticOptions::initialize(settings.data(), settings.size());
    passOrFail("legacy or corrupted inertia storage is initialized disabled", settings[KineticOptions::ENABLED] == 0);

    KineticPan::Samples samples;
    for (int i=1; i<=8; ++i) samples.add(1+i*.02,.02,{0,-20},{0,-40},false);
    const auto velocity = samples.release(1.16,96);
    passOrFail("recent fast release uses actual image velocity without multiplying drag gain again",
        std::abs(velocity.y+2000) < 1e-6 && velocity.x == 0);
    passOrFail("paused release never inherits stale movement", samples.release(1.3,96).y == 0);
    samples.add(1.24,.08,{0,-1},{0,-1},false);
    passOrFail("a clearly slowed final segment suppresses stale fast-history inertia", samples.release(1.24,96).y == 0);
    samples.reset();
    for (int i=1; i<=8; ++i) samples.add(1+i*.02,.02,{0,-1},{0,-9},false);
    passOrFail("slow pointer remains non-inertial even at fixed nine-times image movement", samples.release(1.16,96).y == 0);
    samples.reset();
    for (int i=1; i<=8; ++i) samples.add(1+i*.02,.02,{0,-20},{0,-40},i==4);
    passOrFail("any precision segment suppresses inertia for that gesture", samples.release(1.16,96).y == 0);
    samples.reset();
    for (int i=1; i<=8; ++i) samples.add(1+i*.02,.02,{0,-20},{0,0},false);
    passOrFail("blocked image movement cannot produce imaginary release velocity", samples.release(1.16,96).y == 0);
    samples.reset();
    for (int i=1; i<=8; ++i) samples.add(1+i*.02,.02,{0,-20},{0,-40},false);
    samples.add(1.18,.02,{0,20},{0,20},false);
    passOrFail("release direction follows the final reversal instead of the old drag", samples.release(1.18,96).y > 0);
    samples.reset();
    for (int i=1; i<=1000; ++i) samples.add(1+i*.002,.002,{0,-2},{0,-2},false);
    passOrFail("fixed-capacity sampling stays correct through thousands of messages",
        std::abs(samples.release(3,96).y+1000) < 1e-5);

    double previousDuration=0, previousDistance=0;
    for (uint32_t level=0; level<20; ++level) {
        KineticPan::Motion motion;
        const bool started = motion.start({0,-1200},level,800,600);
        const double duration = motion.duration();
        const auto first = motion.at(duration/4);
        const auto middle = motion.at(duration/2);
        const auto third = motion.at(duration*3/4);
        const auto end = motion.at(duration);
        passOrFail("all twenty inertia sensitivities have increasing finite duration and distance",
            started && duration > previousDuration && -end.y > previousDistance && !motion.active());
        passOrFail("inertia smoothly decelerates with zero terminal velocity rather than easing in again",
            -first.y > -(middle.y-first.y) && -(middle.y-first.y) > -(third.y-middle.y) &&
            -(third.y-middle.y) > -(end.y-third.y) && std::abs(end.y+1200*duration/3) < 1e-6);
        previousDuration=duration; previousDistance=-end.y;
    }
    KineticPan::Motion sixty, thirty;
    sixty.start({0,-1200},4,800,600); thirty.start({0,-1200},4,800,600);
    KineticPan::Vector end60{}, end30{};
    for (int i=0;i<=60;++i) end60=sixty.at(sixty.duration()*i/60);
    for (int i=0;i<=30;++i) end30=thirty.at(thirty.duration()*i/30);
    passOrFail("inertial endpoint is independent of render frame rate", std::abs(end60.y-end30.y)<1e-6);
    KineticPan::Motion bounded;
    bounded.start({0,-1e9},8,800,600);
    passOrFail("inertia has a viewport-relative safety cap for high drag multipliers",
        bounded.velocity().x == 0 && bounded.velocity().y == -3600 && -bounded.at(bounded.duration()).y <= 1600);
    bounded.start({100,200},4,800,600); bounded.stop();
    passOrFail("explicit interruption stops the animation immediately", !bounded.active() && bounded.at(.1).y == 0);
    passOrFail("invalid or empty release cannot start an animation", !bounded.start({},4,800,600) && !bounded.start({1,2},4,0,600));
    samples.reset();
    for (int i=1; i<=8; ++i) samples.add(1+i*.02,.02,{0,-6},{0,-6},false);
    passOrFail("release speed threshold uses logical DPI-normalized mouse distance",
        samples.release(1.16,96).y < 0 && samples.release(1.16,192).y == 0);
    samples.add(1.18,.02,{0,std::numeric_limits<double>::quiet_NaN()},{0,20},false);
    passOrFail("invalid samples cannot leak non-finite movement into rendering", samples.release(1.18,96).y == 0);
    bounded.start({0,200},4,800,600);
    bounded.at(std::numeric_limits<double>::quiet_NaN());
    passOrFail("invalid animation time stops instead of producing unsafe coordinates", !bounded.active());
    samples.reset(); samples.add(1.2,.2,{0,-200},{0,-200},false);
    passOrFail("coalesced fast input keeps its real velocity despite a low render cadence",
        std::abs(samples.release(1.2,96).y+1000) < 1e-6);
}

int main(int argc, char* argv[]) {
    if(argc==3&&std::string_view(argv[1])=="--gdi-batch-probe")return runGdiBatchProbe(std::string_view(argv[2])=="flush");
    if(argc==4&&std::string_view(argv[1])=="--corner-close-probe")return runCornerCloseProbe(argv[2],argv[3]);
    if(argc==4&&std::string_view(argv[1])=="--presentation-scale-probe")return runCornerCloseProbe(argv[2],argv[3],true);
    if(argc==4&&std::string_view(argv[1])=="--picker-window-probe")return runPickerWindowProbe(argv[2],argv[3]);
    if(argc==3&&std::string_view(argv[1])=="--color-navigation-probe")return runColorNavigationProbe(argv[2]);
    if(argc==4&&std::string_view(argv[1])=="--presentation-stale-hover-probe")return runCornerCloseProbe(argv[2],argv[3],true,true);
    if(argc==3&&std::string_view(argv[1])=="--generate-tools-fixtures") {
        generateToolFixtures(argv[2]);
        const auto target=std::filesystem::path(argv[2])/L"visibility-stack.psd";
        if(!std::filesystem::exists(target))ImageExport::writeNew(target,makeVisibilityPsd());
        return 0;
    }
    if(argc==3&&std::string_view(argv[1])=="--info-panel-render") {
        // 浅/深色 × 三语 × 两种 DPI 渲染面板，给人眼核对（docs/规范/统一界面设计.md 第一批第 2 项）
        InfoPanelWindow panel;std::vector<uchar> png;
        for(const uint32_t language:{0u,1u,2u})for(const bool dark:{false,true})for(const int dpi:{96,144}){
            const auto image=panel.renderOffscreen(sampleInfoContent(language,true),dark,dpi,language);
            cv::imencode(".png",image,png);
            const auto name=std::format("info-panel-{}-{}-{}.png",language==0?"zh":language==1?"en":"tw",dark?"dark":"light",dpi);
            std::ofstream(std::filesystem::path(argv[2])/name,std::ios::binary).write(reinterpret_cast<const char*>(png.data()),png.size());
        }
        return 0;
    }
    if(argc==2&&std::string_view(argv[1])=="--picker-core-selftest") {
        expectPickerCore();std::cout<<passedTests<<" passed, "<<failedTests<<" failed\n";return failedTests?2:0;
    }
    if(argc==2&&std::string_view(argv[1])=="--background-selftest") {
        expectBackgroundRendering();std::cout<<passedTests<<" passed, "<<failedTests<<" failed\n";return failedTests?2:0;
    }
    if(argc==4&&std::string_view(argv[1])=="--background-window-probe")
        return runBackgroundWindowProbe(std::filesystem::path(ColorLibrary::wide(argv[2])),
            std::filesystem::path(ColorLibrary::wide(argv[3])));
    if(argc==2&&std::string_view(argv[1])=="--color-library-selftest") {expectColorLibrary();std::cout<<passedTests<<" passed, "<<failedTests<<" failed\n";return failedTests?2:0;}
    if(argc==2&&std::string_view(argv[1])=="--color-flow-selftest") {expectColorFlow();std::cout<<passedTests<<" passed, "<<failedTests<<" failed\n";return failedTests?2:0;}
    if(argc==2&&std::string_view(argv[1])=="--lru-selftest") {expectLruCache();std::cout<<passedTests<<" passed, "<<failedTests<<" failed\n";return failedTests?2:0;}
    if(argc==4&&std::string_view(argv[1])=="--color-library-writer") {try{ColorLibrary::Store store(std::filesystem::path(ColorLibrary::wide(argv[2])));for(int i=0;i<50;++i)store.record({uint8_t(i),1,2},"editor",std::string(argv[3])+std::to_string(i));return 0;}catch(...){return 2;}}
    if(argc==2&&std::string_view(argv[1])=="--toolbar-layout-constants") {
        const auto toolbar=OverlayLayout::toolbarRect(4096,2160);
        const auto offset=[&](const auto& rect){return rect.x-toolbar.x-OverlayLayout::BASE_TOOLBAR_PADDING;};
        const auto fullscreen=OverlayLayout::fullscreenRect(4096,2160),minus=OverlayLayout::zoomOutRect(4096,2160);
        const int bareX=(fullscreen.x+fullscreen.width+minus.x)/2;
        if(OverlayLayout::hitTest(4096,2160,bareX,fullscreen.y+fullscreen.height/2)!=OverlayLayout::Hit::Toolbar)return 2;
        std::cout<<"{\"width\":"<<OverlayLayout::BASE_TOOLBAR_WIDTH
            <<",\"fitOffset\":"<<offset(OverlayLayout::fitImageRect(4096,2160))
            <<",\"playOffset\":"<<offset(OverlayLayout::toolbarPlayPauseRect(4096,2160))
            <<",\"nextOffset\":"<<offset(OverlayLayout::toolbarNextRect(4096,2160))
            <<",\"zoomTextOffset\":"<<offset(OverlayLayout::zoomTextRect(4096,2160))
            <<",\"bareOffset\":"<<bareX-toolbar.x-OverlayLayout::BASE_TOOLBAR_PADDING<<"}\n";
        return 0;
    }
    if(argc==2&&std::string_view(argv[1])=="--photocraft-selftest") {expectPhotocraftBackend();return failedTests?2:0;}
    if(argc==2&&std::string_view(argv[1])=="--recompose-selftest") {expectPsdRecompose();expectPsdRecomposeParser();expectPhotocraftBackend();return failedTests?2:0;}
    if(argc==2&&std::string_view(argv[1])=="--psd-composite-selftest") {expectPsdComposites();return failedTests?2:0;}
    std::cout << std::unitbuf;
    // 缩略图组件内部会用到 COM 对象，和资源管理器一样先把 COM 起起来
    const HRESULT comReady = CoInitializeEx(nullptr,
        COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    if (argc == 4 && std::string_view(argv[1]) == "--generate-thumbnail-profile") {
        const int result = generateThumbnailProfile(argv[2], argv[3]);
        if (SUCCEEDED(comReady)) CoUninitialize();
        return result;
    }

    if (argc == 5 && std::string_view(argv[1]) == "--thumbnail-memory-probe") {
        const int result = SUCCEEDED(comReady) ? thumbnailMemoryProbe(argv[2], argv[3], argv[4]) : 5;
        if (SUCCEEDED(comReady)) CoUninitialize();
        return result;
    }

    expectVideoSize("no motion-photo metadata", "Exif.Image.Make: DJI", 0);
    expectVideoSize("legacy offset followed by metadata", "Xmp.GCamera.MicroVideoOffset: 12345\nExif.Image.Make: DJI", 12345);
    expectVideoSize("legacy offset at end", "Xmp.GCamera.MicroVideoOffset: 12345", 12345);
    expectVideoSize("container length followed by metadata",
        "Item:Semantic: MotionPhoto\nItem:Length: 23947349\nExif.Photo.UserComment: oplus_8388608", 23947349);
    expectVideoSize("container length at end", "Item:Semantic: MotionPhoto\nItem:Length: 23947349", 23947349);
    expectVideoSize("missing length value", "Item:Semantic: MotionPhoto\nItem:Length: ", 0);
    expectVideoSize("non-numeric length", "Item:Semantic: MotionPhoto\nItem:Length: unknown", 0);
    expectVideoSize("overflowing length", "Item:Semantic: MotionPhoto\nItem:Length: 999999999999999999999999999999", 0);
    expectHdrChannelOrder();
    expectPsdComposites();
    expectImageTools();
    expectPsdRecompose();
    expectPsdRecomposeParser();
    expectPhotocraftBackend();
    passOrFail("元数据大值在格式化之前限量", !MetadataTextPolicy::summarize(65536) && MetadataTextPolicy::summarize(65537));
    expectBilinearEnlargement();
    expectBackgroundRendering();
    expectColorFlow();
    expectOverlayLayout();
    expectPickerCore();
    expectColorLibrary();
    expectZoomCommands();
    expectZoomPolicy();
    expectCloseFadePolicy();
    expectImmersiveTransition();
    expectImageInvert();
    expectLayerHint();
    expectLegacyMigration();
    expectJpegPreview();
    expectTooltipPolicy();
    expectZoomEditPolicy();
    expectSlideshowPolicy();
    expectJpegQuality();
    expectColorSpaceName();
    expectImageHistogram();
    expectHistogramFromPixels();
    expectInfoPanelFields();
    expectInfoPanelOpacity();
    expectLoadingBadge();
    expectDecodeEstimate();
    expectImageViewTransform();
    expectViewerOptions();
    expectViewingPolicies();
    expectPanPolicies();
    expectKineticPan();
    expectAssociationRegistration();
    expectInitialWindowLayout();
    expectPresentationLayout();
    expectMonitorPlacement();
    expectEscapeBehavior();
    expectSettingsPage();
    expectClipboardFile();
    expectZoomAnimation();
    expectHomeScreenLayout();
    expectTextRendering();
    expectImageInfoPresentation();
    expectWindowTitlePresentation();
    expectFileTargetConfig();
    expectOperationToast();
    expectFullscreenInfoBar();
    expectInfoPanel();
    expectOverlayTheme();
    expectWheelInput();
    expectShortcutConfig();
    expectLivePhotoOptions();
    expectMotionTiming();
    expectLivePhotoBadge();
    expectExternalEditorConfig();
    expectRotationPersistence();
    expectRenamePolicy();
    expectFileAssociationNaming();
    expectPrintLayout();
    expectPrintPageOptions();
    expectPrintAdjustments();
    expectRationalText();
    expectExifValueFormat();
    expectSvgPreprocessor();
    expectLruCache();
    if (argc >= 2) {
        expectRealHdrChannelOrder(argv[1]);
    }
    else {
        ++failedTests;
        std::cerr << "FAIL real HDR fixture path was not provided\n";
    }
    if (argc >= 4) {
        expectSvgRerendersAtDisplayResolution(argv[2]);
        expectDrawioTextFallback(argv[3]);
    }
    else {
        failedTests += 4;
        std::cerr << "FAIL SVG regression fixture paths were not provided\n";
    }
    if (argc >= 23) {
        expectToolbarIcons({ argv[4], argv[5], argv[6], argv[7], argv[8], argv[9],
            argv[10], argv[11], argv[12], argv[13], argv[14], argv[15], argv[16],
            argv[17], argv[18], argv[19], argv[20], argv[21], argv[22] });
    }
    else {
        ++failedTests;
        std::cerr << "FAIL toolbar icon paths were not provided\n";
    }
    if (argc >= 26) {
        expectApplicationIcons({ argv[23], argv[24], argv[25] });
    }
    else {
        ++failedTests;
        std::cerr << "FAIL application icon paths were not provided\n";
    }

    if (argc >= 28) {
        std::vector<std::string> thumbnailFixtures;
        for (int index = 27; index < argc; ++index)
            thumbnailFixtures.emplace_back(argv[index]);
        expectThumbnailProvider(argv[26], thumbnailFixtures);
    }
    else {
        ++failedTests;
        std::cerr << "FAIL thumbnail provider DLL and fixture paths were not provided\n";
    }

    if (SUCCEEDED(comReady))
        CoUninitialize();

    std::cout << passedTests << " passed, " << failedTests << " failed\n";
    return failedTests == 0 ? 0 : 1;
}
