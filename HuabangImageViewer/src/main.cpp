#include "jarkUtils.h"

#include "TextDrawer.h"
#include "lcms2.h"
#include "PngFastDecode.h"
#include "StartupTrace.h"
#include "ImageDatabase.h"
#include "ImageInterpolation.h"
#include "ImageViewTransform.h"
#include "RightDragZoom.h"
#include "TransformSavePrompt.h"
#include "SvgRenderer.h"
#include "Printer.h"
#include "Setting.h"
#include "RotationStore.h"
#include "InitialWindowLayout.h"
#include "PresentationLayout.h"
#include "BackgroundPolicy.h"
#include "ImageInfoPresentation.h"
#include "WindowTitlePresentation.h"
#include "WheelInput.h"
#include "RenamePolicy.h"
#include "SlideshowPolicy.h"
#include "LoadingBadge.h"
#include "JpegQuality.h"
#include "ColorSpaceName.h"
#include "ImageHistogram.h"
#include "LiveAudioPlayer.h"
#include "LivePhotoBadge.h"
#include "FullscreenInfoBar.h"
#include "MotionTiming.h"
#include "ZoomPolicy.h"
#include "CloseFadePolicy.h"
#include "ImmersiveTransition.h"
#include "ImageInvert.h"
#include "ZoomEditPolicy.h"
#include "ToolbarCommand.h"
#include "OpenWithRegistrar.h"
#include "OperationToast.h"
#include "TextInputDialog.h"
#include "LongImagePolicy.h"
#include "ReadingPolicy.h"
#include "ReadingConfig.h"
#include "ContinuousZoom.h"
#include "ZoomAnimation.h"
#include "ClipboardFile.h"
#include "AnimationControls.h"
#include "ImageResampling.h"
#include "ReadingLayout.h"
#include "KeyboardPanMotion.h"
#include "RegistryTestSandbox.h"
#include "HintLayout.h"
#include "TooltipPolicy.h"
#include "ImageExport.h"
#include "ImageExportJob.h"
#include "ScreenColorWindow.h"
#include "ScreenPickerSession.h"
#include "PsdLayersWindow.h"
#include "PsdDock.h"
#include "LegacyRegistration.h"
#include "LayerHint.h"
#include "PsdCapability.h"
#include <future>

#include "D3D11App.h"
#include <ppl.h>
#include <concrt.h>
#include <shellapi.h>
#include <optional>

#pragma comment(lib, "Shell32.lib")

/* TODO
1. 在鼠标光标位置缩放
1. 给系统提供缩略图缓存支持
1. 缩放策略加个线性插值
1. LunaSVG库支持度较差，考虑更换
1. 考虑加个按时间日期排序
1. 导出实况的视频
*/

std::wstring_view appName = L"Huabang ImageViewer";
std::wstring_view appVersion = L"v1.41.0";
constinit int appVersionCode = 14100; // 主版本*10000 + 次版本*100 + 修订版本

std::wstring_view RepositoryLink = L"https://github.com/yakoye/Huabang-ImageViewer";



struct CurImageParameter {
    static constexpr int64_t ZOOM_BASE = (1 << 16); // 100%缩放
    inline static const auto ZOOM_LIST = ZoomPolicy::buildLevels(ZOOM_BASE);

    int64_t zoomTarget;     // 设定的缩放比例
    int64_t zoomCur;        // 动画播放过程的缩放比例，动画完毕后的值等于zoomTarget
    int curFrameIdx;        // 小于0则单张静态图像，否则为动画当前帧索引
    int curFrameIdxMax;     // 若是动画则为帧数量
    int curFrameDelay;      // 当前帧延迟
    Cood slideCur, slideTarget;
    std::shared_ptr<ImageAsset> imageAssetPtr;

    vector<int64_t> zoomList;
    int zoomIndex = 0;
    int zoomIndexFix = 0;
    int zoomIndex100percent = 0;
    // 用户是否手动调过缩放。调过之后拖拽一律作用在图片上，不再改成拖窗口——
    // 「没有可平移余量就拖窗口」那个便利只适用于用户还没接管缩放的时候。
    bool zoomUserAdjusted = false;
    bool viewingTemporaryZoom = false;
    bool isAnimationPause = false;
    bool flipHorizontal = false;
    bool flipVertical = false;
    int width = 0;    // 正在画的那张 Mat 的尺寸，几何计算都按它来
    int height = 0;
    // 显示预览图时，真图的尺寸（标题要显示真图的尺寸，不是缩略图的）。0 表示不是预览。
    int sourceWidth = 0;
    int sourceHeight = 0;
    // 缩略图像素 → 真图像素的倍数。zoomCur 是相对缩略图的，报给用户要除以它，
    // 否则标题上会先显示 73% 再跳到 8%，而画面其实一动没动。
    double previewToSource = 1.0;
    int rotation = 0; // 旋转： 0正常， 1逆90度， 2：180度， 3顺90度

    CurImageParameter() {
        Init();
    }

    // forceFitWindow: 模糊预览专用。预览图最大只有 1024 像素，通常比窗口小，
    // 按常规规则会以 1:1 缩在窗口中央，等真图（远大于窗口）到手改成适应窗口，
    // 画面会突然铺开。强制按窗口适配后，预览与真图的取景一致，只是清晰度不同。
    void Init(int winWidth = 0, int winHeight = 0, int initialRotation = 0,
        bool preventUpscale = false, bool forceFitWindow = false) {
        // 换图就重新开始：上一张图上手动调过缩放，不该影响下一张的拖拽行为
        zoomUserAdjusted = false;
        viewingTemporaryZoom = false;

        curFrameIdx = 0;
        curFrameDelay = 0;

        slideCur = 0;
        slideTarget = 0;
        rotation = initialRotation & 3;
        isAnimationPause = false;
        flipHorizontal = false;
        flipVertical = false;

        if (imageAssetPtr) {
            // 帧索引上界只取决于实际帧数：实况图播完会临时切成 Still，之后又会切回
            // Animated，若此处按 format 计算，切回后上界会残留错误值导致 frames 越界。
            curFrameIdxMax = imageAssetPtr->frames.empty() ?
                0 : (int)imageAssetPtr->frames.size() - 1;

            if (imageAssetPtr->format == ImageFormat::Animated && !imageAssetPtr->frames.empty()) {
                width = imageAssetPtr->frames[0].cols;
                height = imageAssetPtr->frames[0].rows;
            }
            else if (imageAssetPtr->svgRenderer) {
                width = std::max(1, (int)std::lround(imageAssetPtr->svgRenderer->width()));
                height = std::max(1, (int)std::lround(imageAssetPtr->svgRenderer->height()));
            }
            else {
                width = imageAssetPtr->primaryFrame.cols;
                height = imageAssetPtr->primaryFrame.rows;
            }

            // 预览图的像素尺寸和真图无关，缩放要按真图尺寸算，否则换成真图时画面会跳。
            // 算完再按两者的比例折算回缩略图的像素——curPar.width/height 必须始终是
            // 正在画的那张 Mat 的尺寸，drawCanvas 和实况标记的几何都依赖它。
            sourceWidth = imageAssetPtr->sourceWidth;
            sourceHeight = imageAssetPtr->sourceHeight;
            const bool usingPreviewSize =
                sourceWidth > 0 && sourceHeight > 0 && width > 0 && height > 0;
            const int logicalWidth = usingPreviewSize ? sourceWidth : width;
            const int logicalHeight = usingPreviewSize ? sourceHeight : height;

            //适应显示窗口宽高的缩放比例
            const int displayWidth = (rotation == 0 || rotation == 2) ? logicalWidth : logicalHeight;
            const int displayHeight = (rotation == 0 || rotation == 2) ? logicalHeight : logicalWidth;
            // 解码失败或空图时 displayWidth/displayHeight 可能为 0，直接相除会整数除零崩溃
            // 解码失败或空图时 displayWidth/displayHeight 可能为 0，直接相除会整数除零崩溃。
            // 仅在这一种情况下回落，其余路径保持原有取值，避免影响窗口尺寸未就绪时的缩放行为。
            int64_t zoomFitWindow = (displayWidth > 0 && displayHeight > 0) ?
                std::min(winWidth * ZOOM_BASE / displayWidth, winHeight * ZOOM_BASE / displayHeight) :
                ZOOM_BASE;
            zoomTarget = (displayHeight > winHeight || displayWidth > winWidth || forceFitWindow) ?
                zoomFitWindow :
                ((preventUpscale || GlobalVar::settingParameter.isOneToOnePreferred) ? ZOOM_BASE : zoomFitWindow);

            // 折算：缩略图要画在真图将要占据的那个矩形里
            previewToSource = 1.0;
            if (usingPreviewSize) {
                previewToSource = static_cast<double>(logicalWidth) / width;
                zoomTarget = ZoomPolicy::previewZoom(zoomTarget, logicalWidth, width);
                zoomFitWindow = ZoomPolicy::previewZoom(zoomFitWindow, logicalWidth, width);
            }
            zoomCur = zoomTarget;

            zoomList = std::vector<int64_t>(ZOOM_LIST.begin(), ZOOM_LIST.end());
            if (!std::ranges::binary_search(ZOOM_LIST, zoomFitWindow) || 
                zoomFitWindow < ZOOM_LIST.front() || 
                zoomFitWindow > ZOOM_LIST.back())
                zoomList.emplace_back(zoomFitWindow);
            std::sort(zoomList.begin(), zoomList.end());
            auto it = std::find(zoomList.begin(), zoomList.end(), zoomTarget);
            zoomIndex = (it != zoomList.end()) ? (int)std::distance(zoomList.begin(), it) : (int)(ZOOM_LIST.size() / 2);

            it = std::find(zoomList.begin(), zoomList.end(), zoomFitWindow);
            zoomIndexFix = (it != zoomList.end()) ? (int)std::distance(zoomList.begin(), it) : zoomIndex;
            it = std::find(zoomList.begin(), zoomList.end(), ZOOM_BASE);
            zoomIndex100percent = (it != zoomList.end()) ? (int)std::distance(zoomList.begin(), it) : zoomIndex;
        }
        else {
            curFrameIdxMax = 0;
            width = 0;
            height = 0;
            sourceWidth = 0;
            sourceHeight = 0;
            previewToSource = 1.0;

            zoomList = std::vector<int64_t>(ZOOM_LIST.begin(), ZOOM_LIST.end());
            zoomIndex = (int)(ZOOM_LIST.size() / 2);
            zoomIndexFix = zoomIndex;
            zoomIndex100percent = zoomIndex;
            zoomTarget = ZOOM_BASE;
            zoomCur = ZOOM_BASE;
        }
    }

    void updateZoomList(int winWidth = 0, int winHeight = 0) {
        if (winHeight <= 0 || winWidth <= 0 || width <= 0 || height <= 0 || imageAssetPtr == nullptr)
            return;

        //适应显示窗口宽高的缩放比例
        int64_t zoomFitWindow = (rotation == 0 || rotation == 2)?
            std::min(winWidth * ZOOM_BASE / width, winHeight * ZOOM_BASE / height):
            std::min(winWidth * ZOOM_BASE / height, winHeight * ZOOM_BASE / width);

        zoomList = std::vector<int64_t>(ZOOM_LIST.begin(), ZOOM_LIST.end());
        if (!std::ranges::binary_search(ZOOM_LIST, zoomFitWindow) ||
            zoomFitWindow < ZOOM_LIST.front() ||
            zoomFitWindow > ZOOM_LIST.back())
            zoomList.emplace_back(zoomFitWindow);
        else {
            if (zoomIndex >= zoomList.size())
                zoomIndex = (int)zoomList.size() - 1;
        }
        std::sort(zoomList.begin(), zoomList.end());

        auto it = std::find(zoomList.begin(), zoomList.end(), zoomFitWindow);
        zoomIndexFix = (it != zoomList.end()) ? (int)std::distance(zoomList.begin(), it) : zoomIndex;
        it = std::find(zoomList.begin(), zoomList.end(), ZOOM_BASE);
        zoomIndex100percent = (it != zoomList.end()) ? (int)std::distance(zoomList.begin(), it) : zoomIndex;
        selectZoomTarget(zoomTarget);
    }

    void setZoom(int64_t zoom) {
        zoomTarget = zoomCur = std::max<int64_t>(1, zoom);
        zoomList = std::vector<int64_t>(ZOOM_LIST.begin(), ZOOM_LIST.end());
        if (!std::ranges::binary_search(ZOOM_LIST, zoomTarget))
            zoomList.emplace_back(zoomTarget);
        std::sort(zoomList.begin(), zoomList.end());

        auto it = std::find(zoomList.begin(), zoomList.end(), zoomTarget);
        zoomIndex = (it != zoomList.end()) ? (int)std::distance(zoomList.begin(), it) : 0;
        zoomIndexFix = zoomIndex;
        it = std::find(zoomList.begin(), zoomList.end(), ZOOM_BASE);
        zoomIndex100percent = (it != zoomList.end()) ?
            (int)std::distance(zoomList.begin(), it) : zoomIndex;
    }

    void selectZoomTarget(int64_t zoom) {
        zoomTarget = std::max<int64_t>(1, zoom);
        if (!std::ranges::binary_search(zoomList, zoomTarget)) {
            zoomList.emplace_back(zoomTarget);
            std::sort(zoomList.begin(), zoomList.end());
        }
        const auto it = std::find(zoomList.begin(), zoomList.end(), zoomTarget);
        zoomIndex = (it != zoomList.end()) ?
            static_cast<int>(std::distance(zoomList.begin(), it)) : zoomIndex;
    }

    // 「适合窗口」的缩放比例：按当前窗口和当前旋转当场算出来。
    // 以前是记一个 zoomIndexFix 索引，但 zoomList 会在别处被重建（setZoom、
    // updateZoomList 都会重建并重新排序），索引跟着指偏；而 setZoom 里还有一句
    // zoomIndexFix = zoomIndex，等于把「适合窗口」的目标改成了当前缩放。
    // 实测把窗口拉扁后点「适合窗口」，19% 跳成 100%，整张图反而被切掉。
    // 报给用户看的缩放百分比。显示预览图时 zoomCur 是相对缩略图像素的，
    // 要折回真图口径，否则换成真图那一刻百分比会跳，而画面其实没动。
    int displayZoomPercent() const {
        return ZoomPolicy::reportedPercent(zoomCur, previewToSource, ZOOM_BASE);
    }

    // 规则本身在 ZoomPolicy.h，那边有配套的用例；这里只做转发，免得两处走偏。
    int64_t fitWindowZoom(int windowWidth, int windowHeight) const {
        return ZoomPolicy::fitWindowZoomRotated(width, height, rotation,
            windowWidth, windowHeight, ZOOM_BASE,
            ViewingOptions::enabled(GlobalVar::settingParameter.reserve, ViewingOptions::UPSCALE));
    }

    void slideTargetRotateLeft() {
        slideTarget = { slideTarget.y, -slideTarget.x };
        slideCur = slideTarget;
    }

    void slideTargetRotateRight() {
        slideTarget = { -slideTarget.y, slideTarget.x };
        slideCur = slideTarget;
    }
};


class ExtraUIRes {
public:
    cv::Mat mainRes, leftArrow, rightArrow, leftRotate, rightRotate,
        flipHorizontal, flipVertical, hand, fitWindow, fitImage, actualSize, fullscreen,
        favorite, copy, deleteImage, setting, zoomOut, zoomIn,
        play, pause, screenPicker,
        presentationClose, animationBarPlaying, animationBarPausing;

    // 按基准尺寸的 ICON_SUPERSAMPLE 倍渲染，绘制时一律 INTER_AREA 缩小。高 DPI 下
    // 工具栏按比例放大，若按基准尺寸渲染再拉大，图标边缘会糊。
    static cv::Mat loadSvgIcon(int resourceId, int size = OverlayLayout::BASE_ICON_SIZE) {
        const auto rc = jarkUtils::GetResource(resourceId, L"SVG");
        if (!rc.ptr || rc.size == 0)
            return {};
        const auto renderer = SvgRenderer::create(std::span<const uint8_t>(
            static_cast<const uint8_t*>(rc.ptr), rc.size));
        if (!renderer)
            return {};
        const int renderSize = size * OverlayLayout::ICON_SUPERSAMPLE;
        auto bitmap = renderer->renderToBitmap(renderSize, renderSize);
        if (bitmap.empty())
            return {};
        return cv::Mat(bitmap.height, bitmap.width, CV_8UC4, bitmap.bgra.data()).clone();
    }

    ExtraUIRes() {
        rcFileInfo rc;

        rc = jarkUtils::GetResource(IDB_PNG_MAIN_RES, L"PNG");
        mainRes = cv::imdecode(cv::Mat(1, (int)rc.size, CV_8UC1, (uint8_t*)rc.ptr), cv::IMREAD_UNCHANGED);

        leftArrow = loadSvgIcon(IDR_SVG_PREVIOUS_ICON, OverlayLayout::BASE_ICON_SIZE);
        rightArrow = loadSvgIcon(IDR_SVG_NEXT_ICON, OverlayLayout::BASE_ICON_SIZE);
        leftRotate = loadSvgIcon(IDR_SVG_ROTATE_LEFT_ICON, OverlayLayout::BASE_ICON_SIZE);
        rightRotate = loadSvgIcon(IDR_SVG_ROTATE_RIGHT_ICON, OverlayLayout::BASE_ICON_SIZE);
        flipHorizontal = loadSvgIcon(IDR_SVG_FLIP_HORIZONTAL_ICON, OverlayLayout::BASE_ICON_SIZE);
        flipVertical = loadSvgIcon(IDR_SVG_FLIP_VERTICAL_ICON, OverlayLayout::BASE_ICON_SIZE);
        hand = loadSvgIcon(IDR_SVG_HAND_ICON, OverlayLayout::BASE_ICON_SIZE);
        screenPicker = loadSvgIcon(IDR_SVG_PICKER_ICON, OverlayLayout::BASE_ICON_SIZE);
        fitWindow = loadSvgIcon(IDR_SVG_FIT_WINDOW_ICON, OverlayLayout::BASE_ICON_SIZE);
        actualSize = loadSvgIcon(IDR_SVG_ACTUAL_SIZE_ICON, OverlayLayout::BASE_ICON_SIZE);
        fitImage = loadSvgIcon(IDR_SVG_FIT_IMAGE_ICON, OverlayLayout::BASE_ICON_SIZE);
        fullscreen = loadSvgIcon(IDR_SVG_FULLSCREEN_ICON, OverlayLayout::BASE_ICON_SIZE);
        favorite = loadSvgIcon(IDR_SVG_FAVORITE_ICON, OverlayLayout::BASE_ICON_SIZE);
        copy = loadSvgIcon(IDR_SVG_COPY_ICON, OverlayLayout::BASE_ICON_SIZE);
        deleteImage = loadSvgIcon(IDR_SVG_DELETE_ICON, OverlayLayout::BASE_ICON_SIZE);
        setting = loadSvgIcon(IDR_SVG_SETTINGS_ICON, OverlayLayout::BASE_ICON_SIZE);
        zoomOut = loadSvgIcon(IDR_SVG_ZOOM_OUT_ICON, OverlayLayout::BASE_ICON_SIZE);
        zoomIn = loadSvgIcon(IDR_SVG_ZOOM_IN_ICON, OverlayLayout::BASE_ICON_SIZE);
        play = loadSvgIcon(IDR_SVG_PLAY_ICON, OverlayLayout::BASE_ICON_SIZE);
        pause = loadSvgIcon(IDR_SVG_PAUSE_ICON, OverlayLayout::BASE_ICON_SIZE);
        presentationClose = loadSvgIcon(IDR_SVG_CLOSE_ICON, OverlayLayout::PRESENTATION_CLOSE_SIZE);

        animationBarPlaying = mainRes({ 0, 100, 200, 50 });
        animationBarPausing = mainRes({ 0, 150, 200, 50 });
    }
    ~ExtraUIRes() {}
};

// 「打开设置」路径的诊断计数（交互探针输出）：请求、分支、线程是否起来。
static std::atomic<int> probeSettingRequests{0}, probeSettingLaunches{0},
    probeSettingActivations{0}, probeSettingThreads{0}, probeSettingDeferred{0};

class HuabangImageViewerApp : public D3D11App {
public:
    static inline bool isLowZoom = false;

    // 导出帧在后台线程写文件。进程退出会直接终止这些线程，未落盘的内容会丢失，
    // 因此记录在执行的任务数，退出前等它们写完。
    static inline std::atomic<int> activeExportTasks{ 0 };

    // 在线程体开头构造，无论正常结束还是抛出都会把计数减回去
    struct ExportTaskScope {
        ~ExportTaskScope() { --activeExportTasks; }
    };

    OperateQueue operateQueue;

    CursorPos cursorPos = CursorPos::centerArea;
    CursorPos cursorPosLast = CursorPos::centerArea;
    ShowExtraUI extraUIFlag = ShowExtraUI::none;
    bool mouseIsPressing = false;
    PanPolicy::Gesture panGesture;
    PanPolicy::Delta lastPanDelta{};
    int panMoveCount = 0;
    std::array<int64_t, 7> panTransformKey{};
    std::chrono::steady_clock::time_point panTimestamp{};
    KineticPan::Samples kineticSamples;
    KineticPan::Motion kineticMotion;
    KineticPan::Vector kineticLastOffset{}, panSampleMouse{}, kineticLastVelocity{};
    Cood kineticImageAnchor{};
    double panSampleTime = 0, panSampleSeconds = 0;
    bool panSamplePrecision = false, panPrecisionUsed = false;
    uint64_t kineticStarts = 0;
    uint64_t panReleases = 0;
    double kineticReleaseY = 0, kineticReleaseReaderOffset = 0;
    std::chrono::steady_clock::time_point kineticStartedAt{};
    bool ctrlIsPressing = false;
    bool rightClickMenuRequested = false;
    RightDragZoom::Gesture rightZoom;
    Cood rightZoomSlide;
    std::wstring fittedGeometryPath;
    std::wstring displayedImagePath;
    std::unordered_map<std::wstring, int64_t> rememberedImageZoom;
    std::chrono::steady_clock::time_point lastBoundaryToast{};
    WPARAM heldZoomKey = 0;
    std::array<WPARAM, 4> heldPanKeys{};
    std::array<Cood, 4> heldPanDirections{};
    KeyboardPanMotion::Motion keyboardMotion;
    std::chrono::steady_clock::time_point keyboardPanSince{}, keyboardPanTick{};
    int heldZoomDirection = 0;
    int64_t heldZoomStart = 0;
    std::chrono::steady_clock::time_point heldZoomSince{};
    bool frameDragging = false;
    std::chrono::steady_clock::time_point frameControlsUntil{};
    mutable cv::Mat qualityCache;
    mutable const uint8_t* qualitySource = nullptr;
    mutable int64_t qualityZoom = 0;
    ReadingConfig readingConfig;
    ReadingLayout::Layout readerLayout;
    std::vector<ReadingLayout::Size> readerSizes;
    struct ReaderTile {
        cv::Mat image;
        int width = 0, height = 0, cropX = 0, cropY = 0, rotation = 0;
        uint32_t quality = 0;
        const uint8_t* source = nullptr;
        bool loading = false;
        bool flipHorizontal = false, flipVertical = false;
    };
    std::unordered_map<int, ReaderTile> readerTiles;
    std::string readerCollection;
    int readerShift = 0, readerAnchor = -1, readerEnlargedGroup = -1;
    double readerOffset = 0, readerCross = 0, readerEnlargement = 1;
    bool readerDirty = true, readerWaiting = false, readerScrolling = false;
    bool applyingViewingSettings = false, configuredWindowReady = false;
    bool lockWasApplied = false;
    uint32_t lastExplicitScale = 0;
    std::wstring interactionProbePath;
    std::string interactionProbeLast;
    uint64_t probeWheelCount = 0;
    uint64_t probeRightZoomReleases = 0;
    bool readerToggleHovered = false;
    int probeWheelIntent = 0;
    uint64_t probePressCount = 0;
    int probePressRoute = 0, probePressX = 0, probePressY = 0;
    int probeActualX = 0, probeActualY = 0;
    bool smoothShift = false;
    // 缩放 / 平移动画轨道（ZoomAnimation.h，维护者 2026-12-01 照 Picasa 定的手感）：缩放在对数空间、平移按像素，
    // 可叠加——动画进行中再滚一格、再点一下，画面和速度都连续，不会像「每次从当前值重新起一段」那样顿一下。
    ZoomAnimation::Track zoomTrack, panXTrack, panYTrack;
    int64_t trackedZoomTarget = 0;
    Cood trackedSlideTarget{};
    double nextZoomSeconds = ZoomAnimation::STEP_SECONDS;   // 下一段缩放动画的时长：滚轮 0.6 秒，其余 0.4 秒
    double nextPanSeconds = ZoomAnimation::STEP_SECONDS;
    // 缩放锚点：鼠标（滚轮）或窗口中心（按钮）下的那个图片像素，整段动画里每帧按当前倍率重算平移，让它钉住不动。
    // 原来只在开始时算好终点平移、再和倍率各自插值，中途锚点会漂。
    struct ZoomAnchorFrame {
        bool active = false;
        double screenX = 0, screenY = 0, sourceX = 0, sourceY = 0;
        Cood slideTarget{};   // 锚点算出的终点平移；别处改了 slideTarget（拖动等）就放弃锚点
    } zoomAnchorFrame;
    std::chrono::steady_clock::time_point lastWheelZoomAt{};
    const std::chrono::steady_clock::time_point animationClockOrigin = std::chrono::steady_clock::now();
    double animationNow() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - animationClockOrigin).count();
    }
    bool slideshowPlaying = false;
    bool showExif = false;
    bool zoomTextEditing = false;
    bool zoomEditReplaceSelection = false;
    std::string zoomEditText;
    // 缩放动作的第一个参数：1 表示以光标为锚点（滚轮），0 表示以窗口中心为锚点
    // （工具栏按钮、快捷键）。工具栏浮在图片上，用光标当锚点会变成绕按钮缩放。
    static constexpr int ZOOM_ANCHOR_CURSOR = 1;

    // 当前标题栏文字，全屏信息条直接显示它
    std::wstring currentTitleText;

    Cood mousePos, mousePressPos;
    ImageDatabase imgDB;
    RotationStore rotationStore;
    std::unordered_set<std::wstring> favoritePaths;
    bool presentationMode = false;
    bool wasMaximized = false;
    bool framedWindowAnchored = false;
    bool restoringFrameWithoutZoom = false;
    bool presentationClickCandidate = false;
    // 真图仍在后台解码时，这里记着它的路径，主循环据此轮询接手。
    wstring pendingImagePath;
    wstring startupImagePath;
    // 复制、移动、无确认删除等非模态操作统一走顶部 Toast；不另开窗口，也不打断按键流。
    wstring toastMessage;
    std::chrono::steady_clock::time_point toastUntil{};
    int toastTextCanvasWidth = 0;
    int toastTextDpi = 0;
    int toastTextWidth = 0;
    std::string toastText;
    std::future<std::pair<bool, std::wstring>> exportTask;
    bool transformHintPending=false,exportReplacing=false;
    TransformSavePrompt::Press savePromptPress;
    std::wstring replacingSource;
    std::wstring exportSource;
    int exportRotation=0;bool exportHorizontal=false,exportVertical=false;
    struct BakedView {std::wstring path;int64_t zoom;Cood slide;};
    std::optional<BakedView> bakedReload;
    PsdDock psdDock;
    PsdCapability psdCapability;
    bool colorMenuRequested=false;
    bool dockPress = false;
    bool dockResizing = false;
    int imageViewportWidth() const { return psdDock.opened() ? psdDock.contentWidth() : winWidth; }
    std::chrono::steady_clock::time_point loadingStartedAt{};
    // 模糊预览是否已经顶上去了，避免每帧重复替换
    bool pendingPreviewShown = false;
    // 实况照片按时间轴播放：画面按帧时间戳取，声音从同一时刻起播，两者不会越走越偏。
    struct LivePlayback {
        bool active = false;
        bool withSound = false;
        std::chrono::steady_clock::time_point start{};
        int64_t pausedAtMs = -1;   // >= 0 表示暂停在时间轴的这一毫秒
    } livePlayback;
    LiveAudioPlayer liveAudio;
    // 「实况」标记的位置在绘制时算出，鼠标命中靠它；悬停状态用来只在移入的那一刻触发播放
    LivePhotoBadge::Rect liveBadgeRect;
    // 「含 N 个图层 · 点击查看」淡提示（LayerHint.h）：同一个文件本次运行只提示一次。
    std::wstring layerHintPath;
    std::chrono::steady_clock::time_point layerHintStart{};
    std::unordered_set<std::wstring> layerHintShown;
    LayerHint::Rect layerHintRect{};
    bool layerHintHovered = false;
    int layerHintDrawnOpacity = 0;
    bool liveBadgeHovered = false;
    bool windowDragActive = false;
    POINT windowDragCursorStart{};
    RECT windowDragWindowStart{};
    bool presentationCloseClickCandidate = false;
    DWORD presentationWindowedStyle = 0;
    DWORD presentationWindowedExtendedStyle = 0;
    WINDOWPLACEMENT presentationWindowedPlacement{ .length = sizeof(WINDOWPLACEMENT) };
    bool presentationPlacementValid = false;
    Cood presentationPressPos;
    PresentationLayout::Result presentationLayout;

    int curFileIdx = -1;         // 文件在路径列表的索引
    vector<wstring> imgFileList; // 工作目录下所有图像文件路径

    TextDrawer textDrawer;       // 给Mat绘制文字
    const ImageAsset* imageInfoAssetCache = nullptr;
    uint32_t imageInfoLanguageCache = UINT32_MAX;
    ImageInfoPresentation::Model imageInfoModelCache;
    // 直方图跟着信息模型一起按图缓存，切图时一并失效
    ImageHistogram::Bins imageInfoHistogramCache;
    bool imageInfoHistogramReady = false;
    cv::Rect imageInfoPanelRect;
    cv::Rect imageInfoCloseRect;
    int imageInfoScrollOffset = 0;
    int imageInfoContentHeight = 0;
    int imageInfoViewportHeight = 0;
    CurImageParameter curPar;
    ExtraUIRes extraUIRes;
    std::chrono::steady_clock::time_point lastClickTimestamp{}, lastWinResizeTimestamp{},
        slideshowNextAt{}, zoomIndicatorStartedAt{};
    Cood lastClickPosition{};
    bool lastClickDragged = true;

    explicit HuabangImageViewerApp(bool openImageOnCursorMonitor = false)
        : D3D11App(openImageOnCursorMonitor) {
        m_wndCaption = std::format(L"{} {}", appName, appVersion);
        // 旋转记录写在设置文件的文本区里（见 ConfigFile.h），不再单开一份文件。
        const std::filesystem::path rotationPath(GlobalVar::settingPath);
        const auto legacyRotationPath = std::filesystem::path(rotationPath)
            .replace_filename(L"YeImageViewer.rotations.db");
        if (std::filesystem::exists(legacyRotationPath)) {
            // 旧版本留下的二进制记录：读一次、转写到设置文件、删掉旧文件
            RotationStore legacy;
            legacy.setStoragePath(rotationPath);
            if (legacy.loadLegacyBinary(legacyRotationPath) && legacy.size() > 0)
                legacy.save();
            DeleteFileW(legacyRotationPath.c_str());
        }
        rotationStore.setStoragePath(rotationPath);
        rotationStore.load();
        readingConfig.load(GlobalVar::settingPath);
        lockWasApplied = viewingLocked();
        lastExplicitScale = GlobalVar::settingParameter.reserve[ViewingOptions::SCALE];
        const DWORD probeLength = GetEnvironmentVariableW(L"HUABANG_IMAGEVIEWER_INTERACTION_PROBE", nullptr, 0);
        if (probeLength > 1 && probeLength < 32768) {
            interactionProbePath.resize(probeLength);
            GetEnvironmentVariableW(L"HUABANG_IMAGEVIEWER_INTERACTION_PROBE", interactionProbePath.data(), probeLength);
            interactionProbePath.resize(probeLength - 1);
        }

        textDrawer.setSize(TextRenderingPolicy::LOGICAL_FONT_SIZE);
    }

    ~HuabangImageViewerApp() {
    }

    bool hasCurrentImagePath() const {
        return curFileIdx >= 0 && curFileIdx < static_cast<int>(imgFileList.size()) &&
            imgFileList[curFileIdx] != m_wndCaption;
    }

    void openImageFromDialog() {
        std::wstring filePath = jarkUtils::SelectFile(m_hWnd);
        if (!filePath.empty()) {
            initOpenFile(filePath);
            operateQueue.push({ ActionENUM::refresh });
        }
        // A modal file dialog can consume the key-up message.
        ctrlIsPressing = false;
    }

    bool launchCurrentImageInExternalEditor(
        const ExternalEditorConfig::Entry& editor) {
        if (!hasCurrentImagePath())
            return false;

        std::error_code error;
        if (editor.path.empty() ||
            !std::filesystem::is_regular_file(editor.path, error)) {
            ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 0 });
            return false;
        }

        const std::wstring parameters = ExternalEditorConfig::quoteImageArgument(
            imgFileList[curFileIdx]);
        const std::wstring workingDirectory =
            std::filesystem::path(editor.path).parent_path().wstring();
        const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(m_hWnd, L"open",
            editor.path.c_str(), parameters.c_str(),
            workingDirectory.empty() ? nullptr : workingDirectory.c_str(), SW_SHOWNORMAL));
        if (result <= 32) {
            const std::wstring message = std::format(L"{}: {}", getUIStringW(60), result);
            MessageBoxW(m_hWnd, message.c_str(), getUIStringW(14), MB_OK | MB_ICONERROR);
            return false;
        }
        return true;
    }

    void chooseExternalEditorAndOpenCurrentImage() {
        const std::wstring selected = jarkUtils::SelectExecutable(m_hWnd);
        if (selected.empty())
            return;

        const std::wstring automaticName = ExternalEditorConfig::defaultName(selected);
        const bool chinese = isChineseUI();
        auto requestedName = TextInputDialog::show(m_hWnd, automaticName,
            trW(L"设置编辑应用", L"Configure editor", L"設定編輯應用程式"),
            trW(L"显示名称（留空则使用程序名称）：", L"Display name (leave blank to use the application name):", L"顯示名稱（留空則使用程式名稱）："));
        if (!requestedName)
            return;
        const std::wstring displayName = ExternalEditorConfig::resolvedName(
            *requestedName, selected);
        ExternalEditorConfig::Entry editor{ displayName, selected };
        if (!ExternalEditorConfig::add(GlobalVar::externalEditors, editor)) {
            MessageBoxW(m_hWnd,
                trW(L"最多可以设置 10 个外部图片编辑器。", L"You can configure up to 10 external image editors.", L"最多可以設定 10 個外部圖片編輯器。"),
                getUIStringW(15), MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (!ExternalEditorConfig::save(GlobalVar::externalEditorsPath,
            GlobalVar::externalEditors)) {
            MessageBoxW(m_hWnd,
                trW(L"无法保存外部编辑器设置。", L"Unable to save the external editor settings.", L"無法儲存外部編輯器設定。"),
                getUIStringW(14), MB_OK | MB_ICONERROR);
            return;
        }
        launchCurrentImageInExternalEditor(editor);
    }

    void scheduleSlideshowNext() {
        slideshowNextAt = std::chrono::steady_clock::now() +
            std::chrono::milliseconds(SlideshowPolicy::intervalMs(GlobalVar::settingParameter.pptTimeout));
    }

    void stopSlideshow() {
        slideshowPlaying = false;
        slideshowNextAt = {};
    }

    void showZoomIndicator() {
        zoomIndicatorStartedAt = std::chrono::steady_clock::now();
    }

    void beginZoomTextEdit() {
        zoomTextEditing = true;
        zoomEditReplaceSelection = true;
        zoomEditText = std::to_string(
            ZoomPolicy::displayPercent(curPar.zoomCur, CurImageParameter::ZOOM_BASE));
        extraUIFlag = ShowExtraUI::bottomToolbar;
        operateQueue.push({ ActionENUM::refresh });
    }

    void cancelZoomTextEdit() {
        zoomTextEditing = false;
        zoomEditReplaceSelection = false;
        zoomEditText.clear();
        operateQueue.push({ ActionENUM::refresh });
    }

    void commitZoomTextEdit() {
        const auto percent = ZoomEditPolicy::parsePercent(zoomEditText);
        zoomTextEditing = false;
        zoomEditReplaceSelection = false;
        zoomEditText.clear();
        if (percent)
            operateQueue.push({ ActionENUM::zoomPercent, *percent });
        else
            operateQueue.push({ ActionENUM::refresh });
    }

    const wchar_t* renameValidationMessage(RenamePolicy::ValidationError error) const {
        switch (error) {
        case RenamePolicy::ValidationError::Empty: return getUIStringW(50);
        case RenamePolicy::ValidationError::InvalidCharacter: return getUIStringW(51);
        case RenamePolicy::ValidationError::TrailingDotOrSpace: return getUIStringW(52);
        case RenamePolicy::ValidationError::ReservedName: return getUIStringW(53);
        case RenamePolicy::ValidationError::TooLong: return getUIStringW(54);
        default: return getUIStringW(14);
        }
    }

    // 弹文件夹选择框。第一次按「复制到 / 移动到」时用它问一次位置，
    // 之后就记住了，不再打扰；想换位置走右键菜单。
    std::wstring pickTargetFolder() {
        IFileOpenDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&dialog))) || !dialog)
            return {};

        std::wstring result;
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options)))
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
        const bool chinese = isChineseUI();
        dialog->SetTitle(trW(L"选择目标文件夹", L"Choose target folder", L"選擇目標資料夾"));
        if (SUCCEEDED(dialog->Show(m_hWnd))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                PWSTR rawPath = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)) && rawPath) {
                    result.assign(rawPath);
                    CoTaskMemFree(rawPath);
                }
                item->Release();
            }
        }
        dialog->Release();
        return result;
    }

    void saveFileTargets() {
        FileTargetConfig::save(GlobalVar::externalEditorsPath, GlobalVar::fileTargets);
    }

    // 把当前图片复制或移动到指定目标。
    // 目标不存在就建（含中间层级）；重名不覆盖，按资源管理器的习惯让到 a (2).png。
    void copyOrMoveCurrentImage(const std::wstring& target, bool move) {
        if (target.empty() || !hasCurrentImagePath())
            return;
        const bool chinese = isChineseUI();
        const std::filesystem::path source(imgFileList[curFileIdx]);

        std::error_code error;
        std::filesystem::create_directories(target, error);
        if (!std::filesystem::is_directory(target, error)) {
            const std::wstring message =
                trW(L"无法创建目标文件夹：\n", L"Cannot create the target folder:\n",
                    L"無法建立目標資料夾：\n") + target;
            MessageBoxW(m_hWnd, message.c_str(), getUIStringW(14), MB_OK | MB_ICONWARNING);
            return;
        }

        const std::filesystem::path targetDirectory(target);
        const std::wstring fileName = FileTargetConfig::uniqueFileName(
            source.filename().wstring(),
            [&](const std::wstring& candidate) {
                std::error_code probe;
                return std::filesystem::exists(targetDirectory / candidate, probe);
            });
        const std::filesystem::path destination = targetDirectory / fileName;

        // 同一个文件复制到自己头上没有意义，直接挡掉
        if (std::filesystem::equivalent(source, destination, error))
            return;

        const BOOL ok = move ?
            MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_COPY_ALLOWED) :
            CopyFileW(source.c_str(), destination.c_str(), TRUE);
        if (!ok) {
            const auto code = GetLastError();
            MessageBoxW(m_hWnd,
                std::format(L"{} 0x{:08X}",
                    move ? trW(L"移动失败", L"Move failed", L"移動失敗")
                         : trW(L"复制失败", L"Copy failed", L"複製失敗"), code).c_str(),
                getUIStringW(14), MB_OK | MB_ICONWARNING);
            return;
        }

        const std::wstring folder = FileTargetConfig::displayName(target);
        showToast(OperationToast::success(
            move ? OperationToast::Action::Move : OperationToast::Action::Copy,
            folder, GlobalVar::settingParameter.UI_LANG));

        // 移动之后源文件已经不在了，把它从浏览列表里摘掉并显示下一张。
        // 这里不能复用 deleteImg：那条路径开头就要求文件还在，移动完正好不在，
        // 于是磁盘上文件搬走了、界面却毫无反应。
        if (move)
            operateQueue.push({ ActionENUM::dropImgFromList });
    }

    // 目标为空时先问一次位置；问到了就记下来当当前目标。
    void copyOrMoveToCurrentTarget(bool move) {
        const auto operation = move ? FileTargetConfig::Operation::Move :
            FileTargetConfig::Operation::Copy;
        if (!FileTargetConfig::hasTarget(GlobalVar::fileTargets, operation)) {
            const auto picked = pickTargetFolder();
            if (picked.empty())
                return;
            FileTargetConfig::addTarget(GlobalVar::fileTargets, picked, operation);
            saveFileTargets();
        }
        copyOrMoveCurrentImage(
            FileTargetConfig::activeTarget(GlobalVar::fileTargets, operation), move);
    }

    void chooseTargetAndRun(bool move) {
        const auto picked = pickTargetFolder();
        if (picked.empty())
            return;
        FileTargetConfig::addTarget(GlobalVar::fileTargets, picked,
            move ? FileTargetConfig::Operation::Move : FileTargetConfig::Operation::Copy);
        saveFileTargets();
        copyOrMoveCurrentImage(picked, move);
    }

    // 当前文件已经不在原来的位置了——删掉了，或者被「移动到指定位置」搬走了。
    // 把它从浏览列表里摘掉，清掉缓存和旋转记录，再显示下一张。
    // 抽出来是因为「移动」这条路径不能走 deleteImg：那边开头就有
    // 「文件不存在则直接返回」的判断，而移动完成后源文件正好已经不存在了，
    // 结果就是文件在磁盘上搬走了、界面上却一点反应都没有。
    void removeCurrentImageEntry() {
        resetReader();
        if (imgFileList.empty() || curFileIdx < 0 || curFileIdx >= (int)imgFileList.size())
            return;

        const std::wstring gone = imgFileList[curFileIdx];
        rotationStore.erase(gone);
        rotationStore.save();

        // 缓存必须同步失效，否则之后出现的同名文件会显示旧内容
        imgDB.erase(gone);
        imgDB.erasePreview(gone);

        imgFileList.erase(imgFileList.begin() + curFileIdx);

        if (imgFileList.empty()) {
            imgFileList.emplace_back(m_wndCaption);
            curFileIdx = 0;
            imgDB.put(m_wndCaption, { ImageFormat::Still,
                homeMat(), {}, {}, getUIString(32) });
        }
        else if (curFileIdx >= (int)imgFileList.size()) {
            curFileIdx = (int)imgFileList.size() - 1;
        }

        switchToImage(curFileIdx, neighborIndexAfter(curFileIdx));
        if (!hasCurrentImagePath())
            applyHomeWindowSize();
    }

    // 非模态操作反馈统一走这个入口：不打断快捷键流，也不用让用户
    // 再去资源管理器确认复制、移动或删除到底有没有成功。
    void showToast(std::wstring text, int milliseconds = OperationToast::DURATION_MS) {
        toastMessage = std::move(text);
        toastTextCanvasWidth = 0;
        toastUntil = std::chrono::steady_clock::now() +
            std::chrono::milliseconds(milliseconds);
        operateQueue.push({ ActionENUM::refresh });
    }

    void renameCurrentImage() {
        if (!hasCurrentImagePath())
            return;

        const std::filesystem::path source(imgFileList[curFileIdx]);
        std::error_code sourceError;
        if (!std::filesystem::is_regular_file(source, sourceError))
            return;

        std::wstring candidate = source.stem().wstring();
        while (true) {
            auto requestedName = TextInputDialog::show(m_hWnd, candidate,
                getUIStringW(48), getUIStringW(49));
            if (!requestedName)
                return;

            candidate = RenamePolicy::trim(*requestedName);
            const auto renameResult = RenamePolicy::renameFile(source, candidate);
            if (renameResult.error == RenamePolicy::OperationError::InvalidName) {
                MessageBoxW(m_hWnd, renameValidationMessage(renameResult.validation), getUIStringW(48),
                    MB_OK | MB_ICONWARNING);
                continue;
            }
            if (renameResult.error == RenamePolicy::OperationError::NoChange)
                return;
            if (renameResult.error == RenamePolicy::OperationError::AlreadyExists) {
                MessageBoxW(m_hWnd, getUIStringW(55), getUIStringW(48),
                    MB_OK | MB_ICONWARNING);
                continue;
            }
            if (renameResult.error == RenamePolicy::OperationError::SystemError) {
                const auto message = std::format(
                    L"{} 0x{:08X}", getUIStringW(56), renameResult.systemError);
                MessageBoxW(m_hWnd, message.c_str(), getUIStringW(48), MB_OK | MB_ICONERROR);
                continue;
            }

            const auto sourceText = source.wstring();
            const auto targetText = renameResult.target.wstring();
            const auto savedRotation = rotationStore.getTransform(sourceText);
            rotationStore.erase(sourceText);
            rotationStore.setTransform(targetText, savedRotation);
            rotationStore.save();

            if (favoritePaths.erase(sourceText) > 0)
                favoritePaths.insert(targetText);

            initOpenFile(targetText);
            operateQueue.push({ ActionENUM::refresh });
            return;
        }
    }

    bool requireCurrentPixels() {
        if (pendingImagePath.empty() && curPar.imageAssetPtr && !curPar.imageAssetPtr->isLoading) return true;
        showToast(trW(L"图片仍在加载，请稍后重试", L"Image is still loading; please retry", L"圖片仍在載入，請稍後重試"));
        return false;
    }

    void copyCurrentImageInfo() {
        if (!hasCurrentImagePath() || !requireCurrentPixels()) return;
        if (jarkUtils::copyToClipboard(jarkUtils::utf8ToWstring(curPar.imageAssetPtr->exifInfo)))
            showToast(std::format(L"{} {}", trW(L"已复制图像信息：", L"Copied image information:",
                L"已複製圖像資訊："), std::filesystem::path(imgFileList[curFileIdx]).filename().wstring()));
    }

    void showBrowseBoundary(bool last) {
        stopSlideshow();
        const auto now = std::chrono::steady_clock::now();
        if (now - lastBoundaryToast < std::chrono::milliseconds(900)) return;
        lastBoundaryToast = now;
        showToast(last ? trW(L"已到最后一张", L"Last image reached", L"已到最後一張") :
            trW(L"已到第一张", L"First image reached", L"已到第一張"));
    }

    void rememberViewingRule(std::size_t slot, uint32_t value) {
        if (slot == ViewingOptions::SCALE) lastExplicitScale = value;
        if (viewingLocked() && !applyingViewingSettings) {
            GlobalVar::settingParameter.reserve[slot] = value;
            if (slot == ViewingOptions::SCALE) GlobalVar::settingParameter.isOneToOnePreferred = value == 1;
        }
    }

    bool readingEnabled() const {
        return hasCurrentImagePath() && ViewingOptions::enabled(
            GlobalVar::settingParameter.reserve, ViewingOptions::READING);
    }

    bool readerHorizontal() const { return GlobalVar::settingParameter.reserve[ViewingOptions::AXIS] != 0; }
    bool readerDouble() const { return GlobalVar::settingParameter.reserve[ViewingOptions::DOUBLE_PAGE] != 0; }
    int readerViewportExtent() const { return readerHorizontal() ? winWidth : std::max(1, winHeight - 52); }

    void resetReader() {
        readerLayout = {};
        readerSizes.clear(); readerTiles.clear(); readerCollection.clear();
        readerOffset = readerCross = 0; readerEnlargement = 1;
        readerAnchor = readerEnlargedGroup = -1;
        readerDirty = true; readerWaiting = false;
    }

    void prepareReader() {
        if (!readingEnabled()) return;
        if (readerSizes.size() != imgFileList.size()) {
            readerSizes.assign(imgFileList.size(), {});
            readerTiles.clear(); readerDirty = true;
        }
        std::wstring folder = std::filesystem::path(imgFileList[curFileIdx]).parent_path().lexically_normal().wstring();
        std::transform(folder.begin(), folder.end(), folder.begin(), std::towlower);
        const auto collection = jarkUtils::wstringToUtf8(folder);
        if (readerCollection != collection) {
            readerCollection = collection;
            readerShift = readingConfig.pairing(collection);
            readerAnchor = curFileIdx;
            readerDirty = true;
        }
        if (!readerDirty) return;
        const int oldGroup = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
        const double oldOffset = oldGroup < static_cast<int>(readerLayout.groups.size()) ?
            readerLayout.groups[oldGroup].offset : readerOffset;
        const auto* settings = GlobalVar::settingParameter.reserve;
        std::vector<double> scales(ReadingPolicy::groupCount(static_cast<int>(imgFileList.size()), readerDouble(), readerShift), 0);
        for (int g = 0; g < static_cast<int>(scales.size()); ++g) {
            const auto pages = ReadingPolicy::pages(g, static_cast<int>(imgFileList.size()), readerDouble(), readerShift);
            for (int page : pages) if (page >= 0) {
                if (settings[ViewingOptions::SCALE] == 2) {
                    const auto found = rememberedImageZoom.find(imgFileList[page]);
                    const int64_t zoom = found == rememberedImageZoom.end() ?
                        readingConfig.zoom(jarkUtils::wstringToUtf8(imgFileList[page])) : found->second;
                    if (zoom > 0 && scales[g] == 0) scales[g] = double(zoom) / curPar.ZOOM_BASE;
                }
                if (settings[ViewingOptions::LONG_IMAGE] == 0 &&
                    LongImagePolicy::isLong(static_cast<int>(readerSizes[page].width),
                        static_cast<int>(readerSizes[page].height), std::max(1, winHeight - 52))) scales[g] = 1;
            }
        }
        readerLayout = ReadingLayout::build(readerSizes, winWidth, std::max(1, winHeight - 52),
            readerHorizontal(), readerDouble(), readerShift, settings[ViewingOptions::UPSCALE] != 0,
            settings[ViewingOptions::SCALE] == 1, readerEnlargedGroup, readerEnlargement, 16, scales);
        const int group = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
        if (group < static_cast<int>(readerLayout.groups.size())) {
            if (readerAnchor >= 0) readerOffset = readerLayout.groups[group].offset;
            else readerOffset += readerLayout.groups[group].offset - oldOffset;
        }
        readerOffset = ReadingLayout::clampOffset(readerOffset, readerLayout.total, readerViewportExtent());
        readerAnchor = -1; readerDirty = false;
    }

    int readerNeighbor(int page, int direction) const {
        if (readerLayout.groups.empty()) return page;
        const int group = ReadingPolicy::groupForPage(page, readerDouble(), readerShift);
        const int next = std::clamp(group + direction, 0, static_cast<int>(readerLayout.groups.size()) - 1);
        if (next == group) return page;
        const auto pages = ReadingPolicy::pages(next, static_cast<int>(imgFileList.size()), readerDouble(), readerShift);
        return pages[0] >= 0 ? pages[0] : pages[1];
    }

    void focusReaderPage(int page) {
        if (page < 0 || page >= static_cast<int>(imgFileList.size()) || page == curFileIdx) return;
        readerScrolling = true;
        switchToImage(page, page);
        readerScrolling = false;
        readerEnlargement = 1; readerEnlargedGroup = -1; readerCross = 0;
        readerDirty = true;
        operateQueue.push({ActionENUM::refresh});
    }

    void scrollReader(double delta) {
        prepareReader();
        readerOffset = ReadingLayout::clampOffset(readerOffset + delta, readerLayout.total, readerViewportExtent());
        const int group = readerLayout.groupAt(readerOffset + readerViewportExtent() / 2.0);
        if (group >= 0) {
            const auto pages = ReadingPolicy::pages(group, static_cast<int>(imgFileList.size()), readerDouble(), readerShift);
            if (curFileIdx != pages[0] && curFileIdx != pages[1]) focusReaderPage(pages[0] >= 0 ? pages[0] : pages[1]);
        }
        operateQueue.push({ActionENUM::refresh});
    }

    void applyReaderZoom(int64_t oldZoom, ActionENUM action) {
        if (!readingEnabled()) return;
        if (action == ActionENUM::zoomFit || action == ActionENUM::zoomActual) {
            readerEnlargement = 1; readerEnlargedGroup = -1;
            // 不锁定时这些命令只影响当前组，不能改默认缩放规则。
            if (!viewingLocked() && action == ActionENUM::zoomActual) {
                prepareReader();
                const int group = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
                if (group < static_cast<int>(readerLayout.groups.size())) {
                    readerEnlargedGroup = group;
                    readerEnlargement = 1 / readerLayout.groups[group].scale;
                }
            }
            readerDirty = true;
        }
        else if (oldZoom > 0 && curPar.zoomTarget != oldZoom &&
            (heldZoomKey || action == ActionENUM::zoomIn || action == ActionENUM::zoomOut || action == ActionENUM::zoomPercent)) {
            prepareReader();
            const int group = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
            if (group < 0 || group >= static_cast<int>(readerLayout.groups.size())) return;
            const double currentEnlargement = readerEnlargedGroup == group ? readerEnlargement : 1;
            const double targetScale = double(curPar.zoomTarget) / curPar.ZOOM_BASE /
                (curPar.previewToSource > 0 ? curPar.previewToSource : 1);
            readerEnlargement = ReadingLayout::enlargementForScale(
                readerLayout.groups[group].scale, currentEnlargement, targetScale);
            readerEnlargedGroup = group;
            readerDirty = true;
        }
    }

    void placeReaderPage(bool right) {
        prepareReader();
        readerShift = ReadingPolicy::shiftForPage(curFileIdx, right);
        readingConfig.setPairing(readerCollection, readerShift);
        if (!readingConfig.save()) showToast(trW(L"未能保存双页配对", L"Could not save page pairing", L"未能儲存雙頁配對"));
        readerEnlargement = 1; readerEnlargedGroup = -1;
        readerAnchor = curFileIdx; readerDirty = true; readerTiles.clear();
        prepareReader();
        operateQueue.push({ActionENUM::refresh});
    }

    bool handleReaderClick(int x, int y) {
        if (!readingEnabled()) return false;
        prepareReader();
        if (y >= winHeight - 44) {
            const int button = std::clamp((x - 8) * 7 / std::max(1, winWidth - 16), 0, 6);
            auto* options = GlobalVar::settingParameter.reserve;
            if (button == 0) options[ViewingOptions::DOUBLE_PAGE] ^= 1;
            else if (button == 1) options[ViewingOptions::AXIS] ^= 1;
            else if (button == 2 || button == 3) { if (readerDouble()) placeReaderPage(button == 3); return true; }
            else if (button == 4 || button == 5) {
                const int page = readerNeighbor(curFileIdx, button == 4 ? -1 : 1);
                if (page == curFileIdx) showBrowseBoundary(button == 5);
                else switchToImage(page, page);
                return true;
            }
            else { OnContextMenuCommand(WPARAM(ContextMenu::readerToggle)); return true; }
            readerAnchor = curFileIdx; readerDirty = true; readerTiles.clear();
            readerEnlargement = 1; readerEnlargedGroup = -1; readerCross = 0;
            applyViewingScale(true);
            operateQueue.push({ActionENUM::refresh});
            return true;
        }
        for (const auto& group : readerLayout.groups) {
            if (group.offset + group.extent < readerOffset || group.offset > readerOffset + readerViewportExtent()) continue;
            for (const auto& page : group.pages) {
                const double px = page.x - (readerHorizontal() ? readerOffset : 0) + (readerHorizontal() ? 0 : readerCross);
                const double py = page.y - (readerHorizontal() ? 0 : readerOffset) + (readerHorizontal() ? readerCross : 0);
                if (page.index >= 0 && x >= px && x < px + page.width && y >= py && y < py + page.height) {
                    focusReaderPage(page.index);
                    break;
                }
            }
        }
        // 阅读画布上的点击不会关闭沉浸；仍允许随后拖动阅读画布。
        presentationClickCandidate = false; mouseIsPressing = true;
        beginImagePan();
        mousePressPos = {x, y};
        return true;
    }

    void beginHeldZoom(WPARAM key, int direction) {
        if (heldZoomKey == key) return;
        curPar.selectZoomTarget(curPar.zoomTarget);
        heldZoomKey = key;
        heldZoomDirection = direction;
        heldZoomStart = 0;
        heldZoomSince = std::chrono::steady_clock::now();
        operateQueue.push({direction > 0 ? ActionENUM::zoomIn : ActionENUM::zoomOut});
    }

    void updateHeldZoom() {
        if (!heldZoomKey) return;
        if (GetForegroundWindow() != m_hWnd) { heldZoomKey = 0; return; }
        if (!heldZoomStart) heldZoomStart = curPar.zoomTarget;
        const double elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - heldZoomSince).count();
        if (elapsed < ContinuousZoom::START_DELAY_MS) return;
        const auto zoom = ContinuousZoom::at(heldZoomStart, heldZoomDirection, elapsed, curPar.ZOOM_BASE);
        if (zoom == curPar.zoomTarget) return;
        const double ratio = static_cast<double>(zoom) / std::max<int64_t>(1, curPar.zoomCur);
        curPar.slideTarget = Cood{static_cast<int>(std::lround(curPar.slideCur.x * ratio)),
            static_cast<int>(std::lround(curPar.slideCur.y * ratio))};
        // 连续缩放每帧变化，不能把每一帧都加入离散档位表。
        curPar.zoomTarget = zoom;
        curPar.zoomCur = zoom;
        curPar.slideCur = curPar.slideTarget;
        curPar.zoomUserAdjusted = true;
        smoothShift = false;
        curPar.viewingTemporaryZoom = true;
        showZoomIndicator();
    }

    bool frameControlsVisible() const {
        if (!curPar.imageAssetPtr || curPar.imageAssetPtr->isLoading ||
            curPar.imageAssetPtr->frames.size() < 2) return false;
        const auto setting = GlobalVar::settingParameter.reserve[ViewingOptions::FRAMES];
        return setting != 0 && (setting == 2 || curPar.isAnimationPause || frameDragging ||
            extraUIFlag == ShowExtraUI::animationBar || std::chrono::steady_clock::now() < frameControlsUntil);
    }

    void seekAnimationFrame(int frame) {
        if (curPar.imageAssetPtr->frames.empty()) return;
        if (!curPar.isAnimationPause) toggleAnimationPause();
        curPar.curFrameIdx = std::clamp(frame, 0, curPar.curFrameIdxMax);
        frameControlsUntil = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        operateQueue.push({ActionENUM::refresh});
    }

    void seekFrameAt(int x) {
        const auto rect = AnimationControls::bar(winWidth, overlayDpi());
        const int padding = 12 * overlayDpi() / 96;
        seekAnimationFrame(AnimationControls::frameAt(x, rect.x + padding,
            rect.width - padding * 2 - 80 * overlayDpi() / 96, curPar.curFrameIdxMax + 1));
    }

    RECT readerFrostRect{};  // 连续阅读这一帧实际画出来的页面范围的并集（毛玻璃层只铺这里）

    void drawReadingCanvas(cv::Mat& canvas) {
        readerFrostRect = {};
        prepareReader();
        fillCanvasBackground(canvas);
        readerWaiting = false;
        if (readerLayout.groups.empty()) return;
        const int extent = readerViewportExtent();
        const int first = readerLayout.groupAt(readerOffset);
        const int last = readerLayout.groupAt(readerOffset + extent);
        std::unordered_map<int, std::shared_ptr<ImageAsset>> resolved;
        const auto sourceFor = [&](int page, bool force = false) {
            auto asset = page == curFileIdx && displayedImagePath == imgFileList[page] ?
                curPar.imageAssetPtr : imgDB.tryGetPtr(imgFileList[page]);
            if (!asset || asset->isLoading) {
                if (!force && readerTiles.contains(page) && !readerTiles[page].image.empty() && !readerTiles[page].loading &&
                    page != curFileIdx && readerSizes[page].width > 0) return std::shared_ptr<ImageAsset>{};
                auto full = imgDB.tryGetOrRequest(imgFileList[page], imgFileList[page]);
                if (full) asset = full;
                else if (!asset) asset = imgDB.tryMakePreviewAsset(imgFileList[page]);
            }
            if (asset && (asset->primaryFrame.empty() && asset->frames.empty())) asset.reset();
            if (asset && asset->isLoading && asset->sourceWidth <= 0) asset.reset();
            return asset;
        };
        for (int g = first; g <= last; ++g) for (const auto& page : readerLayout.groups[g].pages) {
            if (page.index < 0) continue;
            auto asset = sourceFor(page.index);
            if ((!asset && !readerTiles.contains(page.index)) || (asset && asset->isLoading)) readerWaiting = true;
            if (asset) {
                resolved[page.index] = asset;
                const cv::Mat& frame = page.index == curFileIdx && asset->format == ImageFormat::Animated && !asset->frames.empty() ?
                    asset->frames.front() : (asset->primaryFrame.empty() ? asset->frames.front() : asset->primaryFrame);
                const auto transform = page.index == curFileIdx ? RotationStore::Transform{curPar.rotation, curPar.flipHorizontal, curPar.flipVertical} : rememberedTransform(imgFileList[page.index]);
                const int rotation = transform.rotation;
                const int w = asset->sourceWidth > 0 ? asset->sourceWidth : frame.cols;
                const int h = asset->sourceHeight > 0 ? asset->sourceHeight : frame.rows;
                const ReadingLayout::Size size = (rotation & 1) ? ReadingLayout::Size{double(h), double(w)} :
                    ReadingLayout::Size{double(w), double(h)};
                if (readerSizes[page.index].width != size.width || readerSizes[page.index].height != size.height) {
                    readerSizes[page.index] = size; readerDirty = true;
                }
            }
        }
        prepareReader();
        const int visibleFirst = readerLayout.groupAt(readerOffset);
        const int visibleLast = readerLayout.groupAt(readerOffset + extent);
        std::unordered_set<int> visiblePages;
        const auto quality = GlobalVar::settingParameter.reserve[ViewingOptions::QUALITY];
        for (int g = visibleFirst; g <= visibleLast; ++g) for (const auto& page : readerLayout.groups[g].pages) {
            if (page.index < 0) continue;
            visiblePages.insert(page.index);
            const int x = static_cast<int>(std::lround(page.x - (readerHorizontal() ? readerOffset : 0) +
                (readerHorizontal() ? 0 : readerCross)));
            const int y = static_cast<int>(std::lround(page.y - (readerHorizontal() ? 0 : readerOffset) +
                (readerHorizontal() ? readerCross : 0)));
            const int w = std::max(1, static_cast<int>(std::lround(page.width)));
            const int h = std::max(1, static_cast<int>(std::lround(page.height)));
            const cv::Rect target = cv::Rect{x, y, w, h} & cv::Rect{0, 0, canvas.cols, std::max(1, canvas.rows - 52)};
            if (target.empty()) continue;
            {
                const RECT pageRect{ target.x, target.y, target.x + target.width, target.y + target.height };
                RECT merged{};
                UnionRect(&merged, &readerFrostRect, &pageRect);
                readerFrostRect = merged;
            }
            auto& tile = readerTiles[page.index];
            auto asset = resolved.contains(page.index) ? resolved[page.index] : sourceFor(page.index);
            const auto transform = page.index == curFileIdx ? RotationStore::Transform{curPar.rotation, curPar.flipHorizontal, curPar.flipVertical} : rememberedTransform(imgFileList[page.index]);
            const int rotation = transform.rotation;
            const bool flipH = transform.horizontal;
            const bool flipV = transform.vertical;
            const bool cached = !tile.image.empty() && tile.cropX == target.x - x && tile.cropY == target.y - y &&
                tile.width == w && tile.height == h && tile.rotation == rotation && tile.quality == quality &&
                tile.flipHorizontal == flipH && tile.flipVertical == flipV &&
                tile.image.cols == target.width && tile.image.rows == target.height;
            if (!asset && !cached) asset = sourceFor(page.index, true);
            if (!asset) {
                if (cached) {
                    for (int row = 0; row < target.height; ++row) {
                        auto* out = canvas.ptr<uint32_t>(target.y + row);
                        const auto* in = tile.image.ptr<uint32_t>(row);
                        for (int col = 0; col < target.width; ++col) { intUnion pixel; pixel.u32 = in[col];
                            out[target.x + col] = compositeSrcPx4(pixel, target.x + col, target.y + row); }
                    }
                }
                else { readerWaiting = true;
                    textDrawer.putAlignCenter(canvas, target, tr("正在加载", "Loading", "正在載入"), 0xFFAAAAAA); }
                continue;
            }
            if (asset->isLoading) readerWaiting = true;
            const cv::Mat& frame = page.index == curFileIdx && !asset->frames.empty() &&
                asset->format == ImageFormat::Animated ? asset->frames[std::clamp(curPar.curFrameIdx, 0,
                    static_cast<int>(asset->frames.size()) - 1)] :
                (asset->primaryFrame.empty() ? asset->frames.front() : asset->primaryFrame);
            if (frame.empty() || (frame.channels() != 1 && frame.channels() != 3 && frame.channels() != 4)) continue;
            if (tile.source != frame.data || tile.width != w || tile.height != h || tile.rotation != rotation ||
                tile.cropX != target.x - x || tile.cropY != target.y - y || tile.quality != quality ||
                tile.flipHorizontal != flipH || tile.flipVertical != flipV ||
                tile.image.cols != target.width || tile.image.rows != target.height) {
                tile.image.create(target.height, target.width, CV_8UC4);
                const double sx = double((rotation & 1) ? frame.rows : frame.cols) / w;
                const double sy = double((rotation & 1) ? frame.cols : frame.rows) / h;
                concurrency::parallel_for(0, target.height, [&](int row) {
                    auto* out = tile.image.ptr<uint32_t>(row);
                    for (int col = 0; col < target.width; ++col) {
                        const auto point = ImageViewTransform::forSourceImage(
                            (target.x - x + col + 0.5) * sx - 0.5,
                            (target.y - y + row + 0.5) * sy - 0.5,
                            frame.cols, frame.rows, rotation, flipH, flipV);
                        if (quality == 0 && (sx > 1 || sy > 1))
                            out[col] = ImageResampling::areaBgra(frame.ptr(), frame.cols, frame.rows,
                                frame.step, frame.channels(), point.x + 0.5 - sx / 2, point.y + 0.5 - sy / 2,
                                point.x + 0.5 + sx / 2, point.y + 0.5 + sy / 2);
                        else if (quality == 2) {
                            const int px = std::clamp(static_cast<int>(std::lround(point.x)), 0, frame.cols - 1);
                            const int py = std::clamp(static_cast<int>(std::lround(point.y)), 0, frame.rows - 1);
                            out[col] = ImageResampling::areaBgra(frame.ptr(), frame.cols, frame.rows, frame.step,
                                frame.channels(), px, py, px + 1, py + 1);
                        }
                        else out[col] = ImageInterpolation::sampleBilinearBgra(frame.ptr(), frame.cols, frame.rows,
                            frame.step, frame.channels(), static_cast<float>(point.x), static_cast<float>(point.y));
                    }
                });
                tile.source = frame.data; tile.width = w; tile.height = h; tile.rotation = rotation;
                tile.cropX = target.x - x; tile.cropY = target.y - y; tile.quality = quality;
                tile.flipHorizontal = flipH; tile.flipVertical = flipV;
            }
            tile.loading = asset->isLoading;
            for (int row = 0; row < target.height; ++row) {
                auto* out = canvas.ptr<uint32_t>(target.y + row);
                const auto* in = tile.image.ptr<uint32_t>(row);
                for (int col = 0; col < target.width; ++col) { intUnion pixel; pixel.u32 = in[col];
                    out[target.x + col] = compositeSrcPx4(pixel, target.x + col, target.y + row); }
            }
            if (page.index == curFileIdx) cv::rectangle(canvas, target, jarkUtils::to_cv_scalar(0xFF62B8FF), 1);
        }
        std::erase_if(readerTiles, [&](const auto& entry) { return !visiblePages.contains(entry.first); });
        const int activeGroup = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
        if (activeGroup < static_cast<int>(readerLayout.groups.size())) {
            const auto scale = readerLayout.groups[activeGroup].scale;
            const auto zoom = std::max<int64_t>(1, static_cast<int64_t>(std::llround(scale * curPar.ZOOM_BASE)));
            const auto displayZoom = curPar.sourceWidth > 0 ? ZoomPolicy::previewZoom(zoom, curPar.sourceWidth, curPar.width) : zoom;
            if (curPar.zoomTarget != displayZoom) { curPar.setZoom(displayZoom); operateQueue.push({ActionENUM::refresh}); }
        }
        if (visibleLast + 1 < static_cast<int>(readerLayout.groups.size()))
            for (const auto& page : readerLayout.groups[visibleLast + 1].pages)
                if (page.index >= 0) imgDB.requestPreload(imgFileList[page.index]);
    }

    void drawReaderControls(cv::Mat& canvas) {
        if (!readingEnabled()) return;
        const int width = std::max(1, (canvas.cols - 16) / 7);
        const int y = canvas.rows - 44;
        auto surface = roundedSurface(canvas.cols - 16, 36, 6, 0xEF1B202Au, 0xFF526077u);
        jarkUtils::overlayImg(canvas, surface, 8, y);
        const char* labels[] = {readerDouble() ? tr("双页", "Double", "雙頁") : tr("单页", "Single", "單頁"),
            readerHorizontal() ? tr("横向", "Horizontal", "橫向") : tr("纵向", "Vertical", "縱向"),
            tr("放左", "Left", "放左"), tr("放右", "Right", "放右"),
            tr("上一组", "Previous", "上一組"), tr("下一组", "Next", "下一組"),
            tr("退出阅读", "Exit reader", "退出閱讀")};
        for (int i = 0; i < 7; ++i) textDrawer.putAlignCenter(canvas,
            {8 + width * i, y, width, 36}, labels[i], 0xFFF0F3F8);
    }

    // 当前显示的是模糊预览（而不是 1×1 空占位、也不是真图）
    bool showingPreview() const {
        return curPar.imageAssetPtr && curPar.imageAssetPtr->isLoading &&
            curPar.imageAssetPtr->primaryFrame.cols > 1;
    }

    bool viewingLocked() const {
        return ViewingOptions::enabled(GlobalVar::settingParameter.reserve, ViewingOptions::LOCK);
    }

    std::pair<int, int> sourceDisplaySize() const {
        const int width = curPar.sourceWidth > 0 ? curPar.sourceWidth : curPar.width;
        const int height = curPar.sourceHeight > 0 ? curPar.sourceHeight : curPar.height;
        return (curPar.rotation & 1) ? std::pair{height, width} : std::pair{width, height};
    }

    bool currentIsLongImage() const {
        const auto [width, height] = sourceDisplaySize();
        return hasCurrentImagePath() && LongImagePolicy::isLong(width, height, winHeight);
    }

    void constrainLongImage() {
        if (!currentIsLongImage() || !ViewingOptions::enabled(
            GlobalVar::settingParameter.reserve, ViewingOptions::CENTER_LONG)) return;
        const int height = (curPar.rotation & 1) ? curPar.width : curPar.height;
        const int width = (curPar.rotation & 1) ? curPar.height : curPar.width;
        if (width * double(curPar.zoomTarget) / curPar.ZOOM_BASE <= winWidth)
            curPar.slideTarget.x = 0;
        if (width * double(curPar.zoomCur) / curPar.ZOOM_BASE <= winWidth)
            curPar.slideCur.x = 0;
        curPar.slideTarget.y = LongImagePolicy::clampVertical(curPar.slideTarget.y,
            height, winHeight, curPar.zoomTarget, curPar.ZOOM_BASE);
        curPar.slideCur.y = LongImagePolicy::clampVertical(curPar.slideCur.y,
            height, winHeight, curPar.zoomCur, curPar.ZOOM_BASE);
    }

    void constrainPanAfterTransform() {
        if (readingEnabled() || !hasCurrentImagePath()) return;
        const std::array<int64_t, 7> key{imageViewportWidth(), winHeight, curPar.width, curPar.height,
            curPar.rotation, curPar.zoomCur, curPar.zoomTarget};
        if (key == panTransformKey) return;
        panTransformKey = key;
        stopKinetic();
        const int width = (curPar.rotation & 1) ? curPar.height : curPar.width;
        const int height = (curPar.rotation & 1) ? curPar.width : curPar.height;
        const auto constrain = [&](Cood& slide, int64_t zoom) {
            const int xLimit = static_cast<int>(PanPolicy::limit(
                width * double(zoom) / curPar.ZOOM_BASE, imageViewportWidth()));
            const int yLimit = static_cast<int>(PanPolicy::limit(
                height * double(zoom) / curPar.ZOOM_BASE, winHeight));
            slide.x = std::clamp(slide.x, -xLimit, xLimit);
            slide.y = std::clamp(slide.y, -yLimit, yLimit);
        };
        // 只在几何变化时重新限位；不改动已配置的滚轮／快捷键平移策略。
        constrain(curPar.slideTarget, curPar.zoomTarget);
        constrain(curPar.slideCur, curPar.zoomCur);
        panGesture.reset();
    }

    void applyViewingScale(bool force = false) {
        if (!hasCurrentImagePath() || curPar.width <= 1 || curPar.height <= 1) return;
        const auto* options = GlobalVar::settingParameter.reserve;
        const bool longImage = currentIsLongImage();
        const bool originalLong = longImage && options[ViewingOptions::LONG_IMAGE] ==
            static_cast<uint32_t>(ViewingOptions::LongImage::OriginalTop);
        if (!force && !viewingLocked() && !longImage) return;
        const auto [width, height] = sourceDisplaySize();
        int64_t zoom = curPar.ZOOM_BASE;
        const auto rule = static_cast<ViewingOptions::Scale>(options[ViewingOptions::SCALE]);
        if (!originalLong && (longImage || rule == ViewingOptions::Scale::Fit))
            zoom = ZoomPolicy::fitWindowZoom(width, height, fitBox().width, fitBox().height,
                curPar.ZOOM_BASE, options[ViewingOptions::UPSCALE] != 0);
        else if (!originalLong && rule == ViewingOptions::Scale::Remember) {
            const auto found = rememberedImageZoom.find(imgFileList[curFileIdx]);
            const int64_t saved = readingConfig.zoom(jarkUtils::wstringToUtf8(imgFileList[curFileIdx]));
            zoom = found == rememberedImageZoom.end() && saved <= 0 ?
                ZoomPolicy::fitWindowZoom(width, height, fitBox().width, fitBox().height, curPar.ZOOM_BASE,
                    options[ViewingOptions::UPSCALE] != 0) :
                (found == rememberedImageZoom.end() ? saved : found->second);
        }
        curPar.setZoom(curPar.sourceWidth > 0 ?
            ZoomPolicy::previewZoom(zoom, curPar.sourceWidth, curPar.width) : zoom);
        curPar.viewingTemporaryZoom = false;
        curPar.slideCur = curPar.slideTarget = Cood{};
        if (originalLong) {
            const int drawnHeight = (curPar.rotation & 1) ? curPar.width : curPar.height;
            curPar.slideCur.y = curPar.slideTarget.y = LongImagePolicy::verticalLimit(
                drawnHeight, winHeight, curPar.zoomCur, curPar.ZOOM_BASE);
        }
        constrainLongImage();
    }

    RotationStore::Transform rememberedTransform(std::wstring_view path) const {
        const auto mode = GlobalVar::settingParameter.reserve[ViewingOptions::TRANSFORM_MEMORY];
        if (!mode) return {};
        auto value = rotationStore.getTransform(path);
        if (mode == 1) value.horizontal = value.vertical = false;
        return value;
    }

    void initCurrentImageParameters(bool preserveTransform = false) {
        const bool isRealImage = hasCurrentImagePath();
        const auto saved = preserveTransform ? RotationStore::Transform{curPar.rotation, curPar.flipHorizontal, curPar.flipVertical} :
            (isRealImage ? rememberedTransform(imgFileList[curFileIdx]) : RotationStore::Transform{});
        // The functional home page is native-DPI text. Never enlarge its
        // already rasterized glyphs when the user resizes the window.
        curPar.Init(winWidth, winHeight, saved.rotation, true, showingPreview());
        curPar.flipHorizontal = saved.horizontal; curPar.flipVertical = saved.vertical;
        if (presentationMode)
            applyPresentationImageLayout();
        else if (framedWindowAnchored)
            applyAnchoredWindowImageLayout();
        applyViewingScale(true);
    }

    void persistCurrentRotation() {
        if (!hasCurrentImagePath())
            return;
        const auto mode = GlobalVar::settingParameter.reserve[ViewingOptions::TRANSFORM_MEMORY];
        if (!mode) return;
        auto value = rotationStore.getTransform(imgFileList[curFileIdx]);
        value.rotation = curPar.rotation;
        if (mode == 2) { value.horizontal = curPar.flipHorizontal; value.vertical = curPar.flipVertical; }
        rotationStore.setTransform(imgFileList[curFileIdx], value);
        rotationStore.save();
    }

    void applyDefaultWindowSize() {
        MONITORINFO monitorInfo{ .cbSize = sizeof(MONITORINFO) };
        if (!GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitorInfo))
            return;
        const int workWidth = monitorInfo.rcWork.right - monitorInfo.rcWork.left;
        const int workHeight = monitorInfo.rcWork.bottom - monitorInfo.rcWork.top;
        const auto layout = InitialWindowLayout::calculate(
            1, 1, workWidth, workHeight);

        RECT outerRect{ 0, 0, layout.clientWidth, layout.clientHeight };
        const auto style = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_STYLE));
        const auto extendedStyle = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE));
        if (!AdjustWindowRectExForDpi(&outerRect, style, FALSE, extendedStyle, GetDpiForWindow(m_hWnd)))
            AdjustWindowRectEx(&outerRect, style, FALSE, extendedStyle);

        const int outerWidth = outerRect.right - outerRect.left;
        const int outerHeight = outerRect.bottom - outerRect.top;
        const int x = monitorInfo.rcWork.left + (workWidth - outerWidth) / 2;
        const int y = monitorInfo.rcWork.top + (workHeight - outerHeight) / 2;
        SetWindowPos(m_hWnd, nullptr, x, y, outerWidth, outerHeight,
            SWP_NOACTIVATE | SWP_NOZORDER);
    }

    // 按设置里的打开方式决定初始窗口形态。沉浸预览是默认；另外两种都留在带边框的
    // 普通窗口里，区别只是窗口尺寸从哪来。
    void applyConfiguredOpenMode() {
        struct RestoreFlag { bool& flag; ~RestoreFlag() { flag = false; } } restore{applyingViewingSettings};
        applyingViewingSettings = true;
        configuredWindowReady = true;
        const auto* options = GlobalVar::settingParameter.reserve;
        const auto shape = static_cast<ViewingOptions::Shape>(options[ViewingOptions::SHAPE]);
        if (!hasCurrentImagePath()) return;
        if (shape == ViewingOptions::Shape::Immersive) {
            enterPresentationMode();
            applyViewingScale(true);
            return;
        }
        if (shape == ViewingOptions::Shape::Fullscreen) {
            if (presentationMode) exitPresentationMode();
            if (!jarkUtils::IsFullScreen(m_hWnd)) toggleSystemFullscreen();
            applyViewingScale(true);
            return;
        }
        if (presentationMode) exitPresentationMode();
        if (jarkUtils::IsFullScreen(m_hWnd)) toggleSystemFullscreen();
        framedWindowAnchored = false;
        if (options[ViewingOptions::WINDOW] == static_cast<uint32_t>(ViewingOptions::Window::MatchImage)
            && !curPar.imageAssetPtr->isLoading && !readingEnabled() &&
            !(currentIsLongImage() && options[ViewingOptions::LONG_IMAGE] == 0)) {
            applyImageFittedWindowSize();
            fittedGeometryPath = imgFileList[curFileIdx];
        }
        else applyViewingScale(true);
        operateQueue.push({ ActionENUM::refresh });
    }

    // 把窗口撑成贴合图片，并把缩放定成同一个比例，四边零留白。
    //
    // 必须在动窗口之前就把锚定关掉：下面 SetWindowPos 会同步派发 WM_SIZE，
    // 而锚定那条路径（applyAnchoredWindowImageLayout）会按工作区重算缩放，
    // 把这里刚算好的覆盖掉——窗口变了、画面没跟上，于是四周露出一圈背景。
    void applyImageFittedWindowSize() {
        if (presentationMode || jarkUtils::IsFullScreen(m_hWnd)) return;
        framedWindowAnchored = false;

        MONITORINFO monitorInfo{ .cbSize = sizeof(MONITORINFO) };
        if (!GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitorInfo))
            return;
        const bool upright = curPar.rotation == 0 || curPar.rotation == 2;
        const int imageWidth = upright ? curPar.width : curPar.height;
        const int imageHeight = upright ? curPar.height : curPar.width;
        if (imageWidth <= 0 || imageHeight <= 0)
            return;

        const int workWidth = monitorInfo.rcWork.right - monitorInfo.rcWork.left;
        const int workHeight = monitorInfo.rcWork.bottom - monitorInfo.rcWork.top;
        const auto layout = InitialWindowLayout::calculateFitImage(
            imageWidth, imageHeight, (std::max)(1,workWidth-psdDock.sidebarWidth()), workHeight);
        if (layout.clientWidth <= 0 || layout.clientHeight <= 0)
            return;

        // 窗口撑到贴合图片之后，缩放必须跟着一起定。只改窗口不改缩放的话，
        // 画面还停在上一个比例上，窗口却按新比例放大了，四周就露出一圈背景
        // （透明背景下是棋盘格）——这正是之前「适应图片」看着不贴合的原因。
        // layout.scale 的含义就是「图片按这个比例显示时，客户区正好等于图片」。
        const int64_t fittedZoom = std::max<int64_t>(1,
            static_cast<int64_t>(std::llround(layout.scale * CurImageParameter::ZOOM_BASE)));
        curPar.selectZoomTarget(fittedZoom);
        curPar.zoomCur = fittedZoom;
        curPar.zoomUserAdjusted = true;
        // 贴合之后图片正好占满客户区，任何平移都会把边缘推出去
        curPar.slideTarget = Cood{};
        curPar.slideCur = Cood{};


        RECT outerRect{ 0, 0, layout.clientWidth+psdDock.sidebarWidth(), layout.clientHeight };
        const auto style = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_STYLE));
        const auto extendedStyle = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE));
        if (!AdjustWindowRectExForDpi(&outerRect, style, FALSE, extendedStyle, GetDpiForWindow(m_hWnd)))
            AdjustWindowRectEx(&outerRect, style, FALSE, extendedStyle);

        const int outerWidth = outerRect.right - outerRect.left;
        const int outerHeight = outerRect.bottom - outerRect.top;
        const int x = monitorInfo.rcWork.left + (workWidth - outerWidth) / 2;
        const int y = monitorInfo.rcWork.top + (workHeight - outerHeight) / 2;
        SetWindowPos(m_hWnd, nullptr, x, y, outerWidth, outerHeight,
            SWP_NOACTIVATE | SWP_NOZORDER);
    }

    void applyHomeWindowSize() {
        MONITORINFO monitorInfo{ .cbSize = sizeof(MONITORINFO) };
        if (!GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST),
            &monitorInfo)) {
            return;
        }
        const UINT dpi = GetDpiForWindow(m_hWnd);
        const auto homeCanvas = HomeScreenLayout::nativeCanvas(
            static_cast<int>(dpi));
        const int maxClientWidth = (monitorInfo.rcWork.right - monitorInfo.rcWork.left) * 9 / 10;
        const int maxClientHeight = (monitorInfo.rcWork.bottom - monitorInfo.rcWork.top) * 9 / 10;
        const double shrink = std::min({ 1.0, double(maxClientWidth) / std::max(1, homeCanvas.width),
            double(maxClientHeight) / std::max(1, homeCanvas.height) });
        RECT outerRect{ 0, 0,
            int(homeCanvas.width * shrink), int(homeCanvas.height * shrink) };
        const auto style = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_STYLE));
        const auto extendedStyle = static_cast<DWORD>(
            GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE));
        if (!AdjustWindowRectExForDpi(&outerRect, style, FALSE, extendedStyle, dpi))
            AdjustWindowRectEx(&outerRect, style, FALSE, extendedStyle);
        const int outerWidth = outerRect.right - outerRect.left;
        const int outerHeight = outerRect.bottom - outerRect.top;
        const int workWidth = monitorInfo.rcWork.right - monitorInfo.rcWork.left;
        const int workHeight = monitorInfo.rcWork.bottom - monitorInfo.rcWork.top;
        SetWindowPos(m_hWnd, nullptr,
            monitorInfo.rcWork.left + (workWidth - outerWidth) / 2,
            monitorInfo.rcWork.top + (workHeight - outerHeight) / 2,
            outerWidth, outerHeight, SWP_NOACTIVATE | SWP_NOZORDER);
    }

    PresentationLayout::Result calculatePresentationLayout() const {
        if (!hasCurrentImagePath() || curPar.width <= 0 || curPar.height <= 0)
            return {};
        return PresentationLayout::calculate(
            curPar.width, curPar.height, winWidth, winHeight,
            static_cast<int>(GetDpiForWindow(m_hWnd)),
            curPar.rotation == 1 || curPar.rotation == 3);
    }

    void applyPresentationImageLayout() {
        if (!presentationMode)
            return;
        if (viewingLocked() || currentIsLongImage()) {
            applyViewingScale(true);
            return;
        }
        presentationLayout = calculatePresentationLayout();
        if (presentationLayout.renderedWidth <= 0 || presentationLayout.renderedHeight <= 0)
            return;

        curPar.setZoom(static_cast<int64_t>(std::lround(
            presentationLayout.scale * curPar.ZOOM_BASE)));
        curPar.slideCur = curPar.slideTarget = {
            presentationLayout.initialSlideX,
            presentationLayout.initialSlideY,
        };
    }

    void applyAnchoredWindowImageLayout() {
        if (!framedWindowAnchored || !hasCurrentImagePath())
            return;

        MONITORINFO monitorInfo{ .cbSize = sizeof(MONITORINFO) };
        if (!GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitorInfo))
            return;
        const auto layout = PresentationLayout::calculate(
            curPar.width, curPar.height,
            monitorInfo.rcWork.right - monitorInfo.rcWork.left,
            monitorInfo.rcWork.bottom - monitorInfo.rcWork.top,
            static_cast<int>(GetDpiForWindow(m_hWnd)),
            curPar.rotation == 1 || curPar.rotation == 3);
        if (layout.renderedWidth <= 0 || layout.renderedHeight <= 0)
            return;

        curPar.setZoom(static_cast<int64_t>(std::lround(
            layout.scale * curPar.ZOOM_BASE)));
        curPar.slideCur = curPar.slideTarget = {
            0,
            PresentationLayout::topAlignedSlide(layout.renderedHeight, winHeight),
        };
    }

    RECT currentImageRect() const {
        if (curPar.width <= 0 || curPar.height <= 0)
            return {};
        const int displayWidth = (curPar.rotation == 0 || curPar.rotation == 2) ?
            curPar.width : curPar.height;
        const int displayHeight = (curPar.rotation == 0 || curPar.rotation == 2) ?
            curPar.height : curPar.width;
        const int renderedWidth = static_cast<int>(std::lround(
            static_cast<double>(displayWidth) * curPar.zoomCur / curPar.ZOOM_BASE));
        const int renderedHeight = static_cast<int>(std::lround(
            static_cast<double>(displayHeight) * curPar.zoomCur / curPar.ZOOM_BASE));
        const int left = curPar.slideCur.x + static_cast<int>(std::lround(
            (imageViewportWidth() - renderedWidth) / 2.0));
        const int top = curPar.slideCur.y + static_cast<int>(std::lround(
            (winHeight - renderedHeight) / 2.0));
        return { left, top, left + renderedWidth, top + renderedHeight };
    }

    bool isPointInsideCurrentImage(int x, int y) const {
        const auto rect = currentImageRect();
        return rect.left <= x && x < rect.right && rect.top <= y && y < rect.bottom;
    }

    bool isHomeOpenButtonAt(int x, int y) const {
        if (hasCurrentImagePath() || curPar.rotation != 0)
            return false;
        const auto rect = currentImageRect();
        return HomeScreenLayout::hitOpenButton(
            { rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top }, x, y);
    }

    // 首页图：先把版本行交给图片库（版本号只在本文件定义），再取按当前 DPI 画好的首页
    cv::Mat homeMat() {
        if (imgDB.homeVersionLine.empty())
            imgDB.homeVersionLine = std::format("{}  ·  {}  ·  {}", jarkUtils::wstringToUtf8(appVersion), BuildInfo::commitId(), BuildInfo::buildTime());
        return imgDB.getHomeMat(GetDpiForWindow(m_hWnd));
    }

    bool isHomeAssociationButtonAt(int x, int y) const {
        if (hasCurrentImagePath() || curPar.rotation != 0)
            return false;
        const auto rect = currentImageRect();
        return HomeScreenLayout::hitAssociationButton(
            { rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top }, x, y);
    }

    bool isHomeSettingsButtonAt(int x, int y) const {
        if (hasCurrentImagePath() || curPar.rotation != 0)
            return false;
        const auto rect = currentImageRect();
        return HomeScreenLayout::hitSettingsButton(
            { rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top }, x, y);
    }

    // 「适应窗口」用的区域：沉浸显示四周留白（ZoomPolicy::immersiveFitBox），其余形态就是视口。
    ZoomPolicy::FitBox fitBox() const {
        return presentationMode ? ZoomPolicy::immersiveFitBox(imageViewportWidth(), winHeight) :
            ZoomPolicy::FitBox{imageViewportWidth(), winHeight};
    }

    void fitExpandedView() {
        if (!hasCurrentImagePath() || applyingViewingSettings || readingEnabled() ||
            !GlobalVar::settingParameter.reserve[ViewingOptions::FIT_ON_EXPAND]) return;
        const auto [width, height] = sourceDisplaySize();
        const auto zoom = ZoomPolicy::fitWindowZoom(width, height, fitBox().width, fitBox().height, curPar.ZOOM_BASE);
        curPar.setZoom(curPar.sourceWidth > 0 ? ZoomPolicy::previewZoom(zoom, curPar.sourceWidth, curPar.width) : zoom);
        curPar.slideCur = curPar.slideTarget = Cood{};
        curPar.viewingTemporaryZoom = true;
        operateQueue.push({ActionENUM::refresh});
    }

    void toggleSystemFullscreen() {
        const bool entering = !jarkUtils::IsFullScreen(m_hWnd);
        PresentationLayout::PreserveDisplayedScale transition(curPar, restoringFrameWithoutZoom);
        jarkUtils::ToggleFullScreen(m_hWnd);
        transition.finish();
        curPar.viewingTemporaryZoom = true;
        if (entering && jarkUtils::IsFullScreen(m_hWnd)) fitExpandedView();
        operateQueue.push({ActionENUM::refresh});
    }

    void enterPresentationMode() {
        if (presentationMode || !hasCurrentImagePath())
            return;
        presentationWindowedStyle = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_STYLE));
        presentationWindowedExtendedStyle = static_cast<DWORD>(GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE));
        presentationWindowedPlacement = { .length = sizeof(WINDOWPLACEMENT) };
        presentationPlacementValid = GetWindowPlacement(m_hWnd, &presentationWindowedPlacement) != FALSE;
        framedWindowAnchored = false;
        presentationMode = true;
        rememberViewingRule(ViewingOptions::SHAPE, static_cast<uint32_t>(ViewingOptions::Shape::Immersive));
        imageInfoScrollOffset = 0;

        MONITORINFO monitorInfo{ .cbSize = sizeof(MONITORINFO) };
        if (!GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitorInfo)) {
            presentationMode = false;
            return;
        }

        // 与退出方向共用WM_SIZE保护。进入沉浸只改变窗口，不再次套适应规则。
        PresentationLayout::PreserveDisplayedScale scaleTransition(curPar,restoringFrameWithoutZoom);
        SetWindowLongPtrW(m_hWnd, GWL_STYLE,
            presentationWindowedStyle & ~(WS_CAPTION | WS_THICKFRAME));
        SetWindowLongPtrW(m_hWnd, GWL_EXSTYLE,
            presentationWindowedExtendedStyle &
            ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
        SetPresentationBackdrop(true);
        SetWindowPos(m_hWnd, HWND_TOP,
            monitorInfo.rcWork.left, monitorInfo.rcWork.top,
            monitorInfo.rcWork.right - monitorInfo.rcWork.left,
            monitorInfo.rcWork.bottom - monitorInfo.rcWork.top,
            SWP_NOACTIVATE | SWP_FRAMECHANGED);
        scaleTransition.finish();
        curPar.viewingTemporaryZoom=true;
        fitExpandedView();
        operateQueue.push({ ActionENUM::refresh });
    }

    void exitPresentationMode() {
        if (!presentationMode)
            return;

        MONITORINFO monitorInfo{ .cbSize = sizeof(MONITORINFO) };
        if (!GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitorInfo))
            return;
        const int workWidth = monitorInfo.rcWork.right - monitorInfo.rcWork.left;
        const int workHeight = monitorInfo.rcWork.bottom - monitorInfo.rcWork.top;
        // 以退出这一刻实际显示的缩放定窗口，不重新套默认沉浸/锁定规则。
        // 旧路径会在同步 WM_SIZE 中重新缩放，导致点留白后图片突然变大或变小。
        const int64_t displayedZoom=curPar.zoomCur;
        const auto windowed=PresentationLayout::calculateWindowedAtScale(curPar.width,curPar.height,
            static_cast<double>(displayedZoom)/curPar.ZOOM_BASE,workWidth,workHeight,
            curPar.rotation==1||curPar.rotation==3);

        PresentationLayout::PreserveDisplayedScale scaleTransition(curPar,restoringFrameWithoutZoom);

        presentationMode = false;
        presentationPlacementValid = false;
        rememberViewingRule(ViewingOptions::SHAPE, static_cast<uint32_t>(ViewingOptions::Shape::Normal));
        imageInfoScrollOffset = 0;
        framedWindowAnchored = false;
        curPar.viewingTemporaryZoom = true; // 只影响当前图，下一张仍恢复用户锁定规则。
        presentationClickCandidate = false;
        presentationCloseClickCandidate = false;
        mouseIsPressing = false;
        cursorPosLast = cursorPos = CursorPos::centerArea;
        extraUIFlag = ShowExtraUI::none;
        ReleaseCapture();
        SetPresentationBackdrop(false);
        SetWindowLongPtrW(m_hWnd, GWL_STYLE, presentationWindowedStyle);
        SetWindowLongPtrW(m_hWnd, GWL_EXSTYLE, presentationWindowedExtendedStyle);

        if (windowed.clientWidth <= 0 || windowed.clientHeight <= 0) {
            applyDefaultWindowSize();
            return;
        }

        RECT outerRect{ 0, 0, windowed.clientWidth, windowed.clientHeight };
        if (!AdjustWindowRectExForDpi(&outerRect, presentationWindowedStyle, FALSE,
            presentationWindowedExtendedStyle, GetDpiForWindow(m_hWnd))) {
            AdjustWindowRectEx(&outerRect, presentationWindowedStyle, FALSE,
                presentationWindowedExtendedStyle);
        }
        const int outerWidth = outerRect.right - outerRect.left;
        const int outerHeight = outerRect.bottom - outerRect.top;
        const int x = monitorInfo.rcWork.left + (workWidth - outerWidth) / 2;
        const int y = monitorInfo.rcWork.top + (workHeight - outerHeight) / 2;
        SetWindowPos(m_hWnd, HWND_TOP, x, y, outerWidth, outerHeight,
            SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        scaleTransition.finish();
        EnableWindow(m_hWnd, TRUE);
        BringWindowToTop(m_hWnd);
        SetActiveWindow(m_hWnd);
        SetForegroundWindow(m_hWnd);
        SetFocus(m_hWnd);

        curPar.slideCur = curPar.slideTarget = {
            windowed.initialSlideX,
            windowed.initialSlideY,
        };
        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
            srcImg = curPar.imageAssetPtr->primaryFrame;
        else
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];
        drawCanvas(srcImg, mainCanvas);
        drawExifInfo(mainCanvas);
        drawExtraUI(mainCanvas);
        updateMainCanvas();
        operateQueue.push({ ActionENUM::refresh });
    }

    // 命令行带进来的图片。窗口一建好就先把它的解码派出去，不等 D3D 设备。
    void setStartupImagePath(std::wstring path) {
        startupImagePath = std::move(path);
    }

    // 预览按窗口所在屏幕的长边取（ImageDatabase::setPreviewEdge），换屏、改分辨率时跟着变
    void updatePreviewEdge() {
        MONITORINFO monitor{ sizeof(monitor) };
        if (GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &monitor))
            imgDB.setPreviewEdge(std::max(monitor.rcMonitor.right - monitor.rcMonitor.left, monitor.rcMonitor.bottom - monitor.rcMonitor.top));
    }

    void onWindowCreated() override {
        // 色彩管理要按窗口所在的显示器取 profile，这时候句柄已经有了
        imgDB.setColorManagementWindow(m_hWnd);
        updatePreviewEdge();

        if (startupImagePath.empty())
            return;

        // 键要和 initOpenFile 建列表时用的一致：绝对路径。
        // 命令行给的大小写和磁盘上不一致时这里会白解一张（之后 initOpenFile
        // 用磁盘上的真实文件名另解一次），但 shell 传进来的永远是真实文件名，
        // 手敲错大小写才碰得到，代价只是多解一次，显示的内容仍然是对的。
        std::error_code error;
        const auto absolute = std::filesystem::absolute(startupImagePath, error);
        if (error)
            return;
        const auto key = absolute.wstring();
        imgDB.requestPreload(key, true);
        imgDB.requestPreview(key);
    }

    HRESULT InitWindow(HINSTANCE hInstance) {
        if (!SUCCEEDED(D3D11App::Initialize(hInstance)))
            return S_FALSE;

        if (m_pD3DDevice == nullptr)
            return S_FALSE;

        // 基类已恢复保存的普通窗口矩形；这里重算默认尺寸会把“记住上次大小”覆盖。
        const auto* options = GlobalVar::settingParameter.reserve;
        if (options[ViewingOptions::SHAPE] != static_cast<uint32_t>(ViewingOptions::Shape::Normal) ||
            options[ViewingOptions::WINDOW] != static_cast<uint32_t>(ViewingOptions::Window::Remember))
            applyDefaultWindowSize();

        return S_OK;
    }

    // keepWarmCache：启动那一次要留着缓存。窗口建好时已经把首图的解码派出去了
    // （见 onWindowCreated），这里再 clear 一次会把在途的任务作废，白等一场。
    // 其他调用方（重新打开、重命名）必须清，旧路径的缓存和预览都已经失效。
    void initOpenFile(wstring filePath, bool keepWarmCache = false) {
        if(bakedReload&&bakedReload->path!=filePath)bakedReload.reset();
        transformHintPending=false;
        rightZoom.cancel();
        stopKinetic();
        psdDock.close();
        psdCapability.reset();
        resetReader();
        namespace fs = std::filesystem;

        stopSlideshow();
        curFileIdx = -1;
        imgFileList.clear();
        if (!keepWarmCache) {
            imgDB.clear();
            imgDB.clearPreviews();
        }

        if (filePath.empty()) {
            imgFileList.emplace_back(m_wndCaption);
            curFileIdx = 0;
            imgDB.put(m_wndCaption, { ImageFormat::Still,
                homeMat(), {}, {}, getUIString(32) });
            adoptImage(imgDB.getCheckedPtr(imgFileList[curFileIdx], imgFileList[curFileIdx]));
            applyHomeWindowSize();
            return;
        }

        fs::path fullPath = fs::absolute(filePath);
        wstring openFileName = fullPath.filename().wstring();

        auto workDir = fullPath.parent_path();
        if (fs::exists(workDir)) {
            std::vector<std::wstring> fileNameList;
            for (const auto& entry : fs::directory_iterator(workDir)) {
                if (!entry.is_regular_file())continue;

                std::wstring ext = entry.path().extension().wstring();
                if (ext.length() < 2)continue;
                
                ext = ext.substr(1);
                std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

                if (ImageDatabase::supportExt.contains(ext) || ImageDatabase::supportRaw.contains(ext)) {
                    fileNameList.emplace_back(entry.path().filename().wstring());
                }
            }

            // 自然排序 数字感知排序
            // StrCmpLogicalW 要求以 '\0' 结尾的字符串，wstring_view::data() 不保证这点，
            // 这里直接按 wstring 比较，用 c_str() 传入。
            std::sort(fileNameList.begin(), fileNameList.end(), [](const std::wstring& a, const std::wstring& b) -> bool {
                return StrCmpLogicalW(a.c_str(), b.c_str()) < 0; });

            for (auto& fileName : fileNameList) {
                auto fullpath = (workDir / fileName).wstring();
                imgFileList.emplace_back(std::move(fullpath));
                if (curFileIdx == -1 && openFileName == fileName) {
                    curFileIdx = (int)imgFileList.size() - 1;
                }
            }
        }
        else {
            curFileIdx = -1;
        }

        if (curFileIdx < 0) {
            if (filePath.empty()) { //直接打开软件，没有传入参数
                imgFileList.emplace_back(m_wndCaption);
                curFileIdx = 0;
                imgDB.put(m_wndCaption, { ImageFormat::Still,
                    homeMat(), {}, {}, getUIString(32) });
            }
            else { // 打开的文件不支持，默认加到尾部
                imgFileList.emplace_back(fullPath.wstring());
                curFileIdx = (int)imgFileList.size() - 1;

                auto dotPos = filePath.rfind(L'.');
                auto ext = wstring((dotPos != std::wstring::npos && dotPos < filePath.size() - 1) ?
                    filePath.substr(dotPos + 1) : filePath);
                for (auto& c : ext)	c = std::tolower(c);

                if (!ImageDatabase::videoExt.contains(ext)) // 非视频文件直接提示错误。若是视频文件则尝试当做动态照片处理(仅解码前 MAX_VIDEO_FRAMES 帧)
                    imgDB.put(fullPath.wstring(), { ImageFormat::Still, imgDB.getErrorTipsMat(), {}, {}, getUIString(33) });
            }
        }

        // 首次打开不死等解码：先拿占位图把窗口显示出来，真图由主循环轮询接手。
        // 大图解码要好几秒，死等的话这几秒里连窗口都没有。
        const auto& currentPath = imgFileList[curFileIdx];
        const auto& nextPath = imgFileList[(curFileIdx + 1) % imgFileList.size()];
        auto ready = imgDB.tryGetOrRequest(currentPath, nextPath);
        beginPendingImage(ready ? wstring{} : currentPath);
        adoptImage(ready ? ready : imgDB.makeLoadingAsset());
        if (configuredWindowReady) applyConfiguredOpenMode();
    }

    // 切到另一张图。不阻塞等待解码：真图没好就先留着当前画面，
    // 由主循环依次换成模糊预览、清晰原图。连续快速翻页时不会卡在解码上。
    // 返回值表示画面是否已经换成新文件的内容（真图或模糊预览）——
    // 还停在上一张时做切图动画没有意义，跳过。
    bool switchToImage(int newIdx, int neighborIdx) {
        if(newIdx!=curFileIdx){transformHintPending=false;bakedReload.reset();}
        rightZoom.cancel();
        if (!readerScrolling) stopKeyboardPan();
        if (!readerScrolling) stopKinetic();
        if (readingEnabled() && !readerScrolling) {
            readerAnchor = newIdx; readerDirty = true;
            readerEnlargement = 1; readerEnlargedGroup = -1; readerCross = 0;
        }
        curFileIdx = newIdx;
        const auto& targetPath = imgFileList[newIdx];
        const auto& neighborPath = imgFileList[neighborIdx];

        if (auto ready = imgDB.tryGetOrRequest(targetPath, neighborPath)) {
            beginPendingImage({});
            adoptImage(ready);
            return !readingEnabled();
        }

        // 先试试模糊预览，拿得到就立刻顶上，省掉一次「还是旧图」的中间态
        beginPendingImage(targetPath);
        if (auto preview = imgDB.tryMakePreviewAsset(targetPath)) {
            pendingPreviewShown = true;
            adoptImage(preview);
            return !readingEnabled();
        }
        return false;
    }

    int neighborIndexBefore(int idx) const {
        if (readingEnabled()) return readerNeighbor(idx, -1);
        const int count = (int)imgFileList.size();
        return ViewingOptions::neighbor(idx, count, -1, ViewingOptions::enabled(
            GlobalVar::settingParameter.reserve, ViewingOptions::LOOP));
    }

    int neighborIndexAfter(int idx) const {
        if (readingEnabled()) return readerNeighbor(idx, 1);
        return ViewingOptions::neighbor(idx, static_cast<int>(imgFileList.size()), 1,
            ViewingOptions::enabled(GlobalVar::settingParameter.reserve, ViewingOptions::LOOP));
    }

    // ---- 实况照片播放 ----
    // 交互对齐 macOS「照片」：打开时自动播放一遍（是否出声按设置，默认静音）；
    // 悬停或点击「实况」标记、按空格重播属于主动操作，总是连同声音从头播放。

    static bool isLivePhoto(const ImageAsset& asset) {
        return !asset.isLoading && !asset.frames.empty() && !asset.primaryFrame.empty() &&
            asset.frameDurations.size() == asset.frames.size();
    }

    bool currentIsLivePhoto() const {
        return curPar.imageAssetPtr && isLivePhoto(*curPar.imageAssetPtr);
    }

    int64_t livePlaybackElapsedMs() const {
        if (livePlayback.pausedAtMs >= 0)
            return livePlayback.pausedAtMs;
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - livePlayback.start).count();
    }

    void stopLivePlayback() {
        liveAudio.stop();
        livePlayback = {};
    }

    // 从头播放当前实况照片。withSound 只在这张带音轨时才生效。
    void startLivePlayback(bool withSound) {
        stopLivePlayback();
        if (!currentIsLivePhoto())
            return;
        auto& asset = *curPar.imageAssetPtr;
        // 播完会切成 Still 停在主图上，重播要先切回来。两种状态的尺寸分别取自视频帧和主图，
        // 要重新初始化视图。
        if (asset.format != ImageFormat::Animated) {
            asset.format = ImageFormat::Animated;
            initCurrentImageParameters(true);
        }
        curPar.curFrameIdx = 0;
        curPar.isAnimationPause = false;
        livePlayback.active = true;
        livePlayback.withSound = withSound && asset.audio && !asset.audio->empty();
        livePlayback.start = std::chrono::steady_clock::now();
        if (livePlayback.withSound)
            liveAudio.play(asset.audio, 0);
        operateQueue.push({ ActionENUM::refresh });
    }

    // 时间轴走完：停在主图上。
    void finishLivePlayback() {
        stopLivePlayback();
        curPar.imageAssetPtr->format = ImageFormat::Still;
        initCurrentImageParameters(true);
        operateQueue.push({ ActionENUM::refresh });
    }

    // 动图暂停/继续。实况暂停时声音一起停；继续时从当前帧的时间点接着走——
    // 暂停期间可能逐帧前后翻过。
    void toggleAnimationPause() {
        curPar.isAnimationPause = !curPar.isAnimationPause;
        if (!livePlayback.active)
            return;
        if (curPar.isAnimationPause) {
            livePlayback.pausedAtMs = livePlaybackElapsedMs();
            liveAudio.stop();
            return;
        }
        const int64_t resumeAtMs = MotionTiming::frameStartMs(
            curPar.imageAssetPtr->frameDurations, curPar.curFrameIdx);
        livePlayback.pausedAtMs = -1;
        livePlayback.start = std::chrono::steady_clock::now() - std::chrono::milliseconds(resumeAtMs);
        if (livePlayback.withSound)
            liveAudio.play(curPar.imageAssetPtr->audio, resumeAtMs);
    }

    // 空格 / 播放键：播完的实况从头重播（主动操作，出声），动图暂停或继续。
    // 返回 false 表示当前不是动图，调用方照原逻辑处理（翻到下一张）。
    bool replayOrTogglePause() {
        if (currentIsLivePhoto() && curPar.imageAssetPtr->format == ImageFormat::Still) {
            startLivePlayback(true);
            return true;
        }
        if (curPar.imageAssetPtr->format == ImageFormat::Still && !curPar.imageAssetPtr->frames.empty()) {
            curPar.imageAssetPtr->format = ImageFormat::Animated;
            initCurrentImageParameters(true);
            operateQueue.push({ ActionENUM::refresh });
            return true;
        }
        if (curPar.imageAssetPtr->format == ImageFormat::Animated) {
            toggleAnimationPause();
            operateQueue.push({ ActionENUM::refresh });
            return true;
        }
        return false;
    }

    // 与 macOS「照片」一致：鼠标移到「实况」标记上，连同声音从头播放一遍。
    // 只在移入的那一刻触发，停在上面不会反复重播；已经在出声播放时不打断。
    void updateLiveBadgeHover(int x, int y) {
        const bool hovered = !mouseIsPressing && currentIsLivePhoto() && liveBadgeRect.contains(x, y);
        if (hovered == liveBadgeHovered)
            return;
        liveBadgeHovered = hovered;
        if (hovered && !(livePlayback.active && livePlayback.withSound))
            startLivePlayback(true);
        operateQueue.push({ ActionENUM::refresh });
    }

    // 换上一张图（真图、模糊预览或占位）。上一张实况的声音先停；新图若是实况，
    // 每次打开都从头播放一遍，自动播放是否出声按设置（默认静音）。
    void adoptImage(std::shared_ptr<ImageAsset> asset) {
        const auto path = hasCurrentImagePath() ? imgFileList[curFileIdx] : std::wstring{};
        const bool preserveTransform = path == displayedImagePath && curPar.imageAssetPtr && curPar.imageAssetPtr->isLoading;
        const bool preserveAdjustment = path == displayedImagePath && curPar.imageAssetPtr &&
            curPar.imageAssetPtr->isLoading && curPar.zoomUserAdjusted;
        const int64_t oldZoom = static_cast<int64_t>(std::llround(curPar.zoomTarget /
            (curPar.previewToSource > 0 ? curPar.previewToSource : 1.0)));
        const auto oldSlide = curPar.slideTarget;
        const bool oldTemporaryZoom = curPar.viewingTemporaryZoom;
        if (!displayedImagePath.empty() && curPar.imageAssetPtr && !curPar.imageAssetPtr->isLoading)
            rememberedImageZoom[displayedImagePath] = oldZoom;
        qualityCache.release(); qualitySource = nullptr;
        stopLivePlayback();
        liveBadgeHovered = false;
        curPar.imageAssetPtr = std::move(asset);
        // 播完的实况停在 Still，缓存里存的也是这个状态；重新打开时恢复成动态
        if (currentIsLivePhoto())
            curPar.imageAssetPtr->format = ImageFormat::Animated;
        initCurrentImageParameters(preserveTransform);
        displayedImagePath = path;
        frameControlsUntil = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        if (preserveAdjustment) {
            curPar.setZoom(curPar.sourceWidth > 0 ?
                ZoomPolicy::previewZoom(oldZoom, curPar.sourceWidth, curPar.width) : oldZoom);
            curPar.slideCur = curPar.slideTarget = oldSlide;
            curPar.zoomUserAdjusted = true;
            curPar.viewingTemporaryZoom = oldTemporaryZoom;
        }
        else if(bakedReload&&bakedReload->path==path&&!curPar.imageAssetPtr->isLoading){
            curPar.setZoom(bakedReload->zoom);curPar.slideCur=curPar.slideTarget=bakedReload->slide;
            curPar.viewingTemporaryZoom=curPar.zoomUserAdjusted=true;
        }
        else if (hasInitWinSize && !path.empty() && !curPar.imageAssetPtr->isLoading &&
            !presentationMode && !jarkUtils::IsFullScreen(m_hWnd) && !readingEnabled() && fittedGeometryPath != path &&
            !(currentIsLongImage() && GlobalVar::settingParameter.reserve[ViewingOptions::LONG_IMAGE] == 0) &&
            GlobalVar::settingParameter.reserve[ViewingOptions::WINDOW] == 1) {
            applyImageFittedWindowSize();
            fittedGeometryPath = path;
        }
        if(bakedReload&&bakedReload->path==path&&!curPar.imageAssetPtr->isLoading)bakedReload.reset();
        constrainLongImage();
        if (currentIsLivePhoto())
            startLivePlayback(ViewerOptions::livePhotoAutoSound(GlobalVar::settingParameter.reserve));
    }

    void beginPendingImage(wstring path) {
        pendingImagePath = std::move(path);
        pendingPreviewShown = false;
        loadingStartedAt = std::chrono::steady_clock::now();
    }

    // 等待真图期间每帧调用。显示内容按优先级推进：真图 > 模糊预览 > 当前画面。
    // 预览都取不到时（系统没有该格式的缩略图）才退回空占位，免得长时间显示上一张图
    // 而标题栏已经是新文件名。
    bool adoptPendingImageIfReady() {
        if (pendingImagePath.empty())
            return false;

        if (auto ready = imgDB.tryGetPtr(pendingImagePath)) {
            pendingImagePath.clear();
            pendingPreviewShown = false;
            adoptImage(ready);
            // 占位期间窗口是按默认尺寸摆的，真图到手才知道该多大。
            operateQueue.push({ ActionENUM::refresh });
            return true;
        }

        if (auto preview = imgDB.tryMakePreviewAsset(pendingImagePath)) {
            // 已经显示过预览时，只有新的明显更清楚（长边至少翻倍）才再换：
            // 大 JPEG 先顶上系统给的 160 像素小图，几百毫秒后缩小解码出来的清楚预览再换上。
            const auto edgeOf = [](const cv::Mat& m) { return std::max(m.cols, m.rows); };
            const bool sharper = !pendingPreviewShown || (curPar.imageAssetPtr && curPar.imageAssetPtr->isLoading &&
                edgeOf(preview->primaryFrame) >= edgeOf(curPar.imageAssetPtr->primaryFrame) * 2);
            if (sharper) {
                pendingPreviewShown = true;
                adoptImage(preview);
                StartupTrace::mark("preview.shown");
                operateQueue.push({ ActionENUM::refresh });
                return true;
            }
        }
        if (pendingPreviewShown)
            return false;

        // 超过这个时长仍没有预览，说明这个文件系统给不出缩略图，清空画面等真图
        constexpr int64_t PREVIEW_GRACE_MS = 250;
        const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - loadingStartedAt).count();
        if (waited >= PREVIEW_GRACE_MS && !curPar.imageAssetPtr->isLoading) {
            adoptImage(imgDB.makeLoadingAsset());
            operateQueue.push({ ActionENUM::refresh });
            return true;
        }
        return false;
    }

    inline void handleAnimationControl(int x, int y) {
        // 按钮ID  0:上一帧  1:暂停/继续  2:下一帧  3:保存该帧
        int buttonIdx = (x + 100 - winWidth / 2) / 50;
        if (buttonIdx < 0 || 3 < buttonIdx || curPar.imageAssetPtr->format != ImageFormat::Animated)
            return;

        if (curPar.isAnimationPause) {
            switch (buttonIdx) {
            case 0: {
                if (--curPar.curFrameIdx < 0)
                    curPar.curFrameIdx = curPar.curFrameIdxMax;
                operateQueue.push({ ActionENUM::refresh });
            }break;
            case 1: {
                toggleAnimationPause();
                operateQueue.push({ ActionENUM::refresh });
            }break;
            case 2: {
                if (++curPar.curFrameIdx > curPar.curFrameIdxMax)
                    curPar.curFrameIdx = 0;
                operateQueue.push({ ActionENUM::refresh });
            }break;
            case 3: {
                auto [filePath, isJPG] = jarkUtils::saveImageDialogW(getUIStringW(4));
                if (filePath.length() <= 2)
                    break;

                cv::Mat img;
                if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                    img = curPar.imageAssetPtr->primaryFrame;
                else
                    img = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

                std::vector<uchar> buffer;
                if (cv::imencode(isJPG ? ".jpg" : ".png", img, buffer)) {
                    std::ofstream file(filePath, std::ios::binary);
                    if (file.is_open()) {
                        file.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
                        file.close();
                    }
                }
            }break;
            }
        }
        else {
            if (buttonIdx == 1) {
                toggleAnimationPause();
                operateQueue.push({ ActionENUM::refresh });
            }
        }
    }

    void stopKinetic() {
        kineticMotion.stop(); kineticSamples.reset();
    }

    KineticPan::Vector applyReaderPan(KineticPan::Vector delta) {
        const double beforeOffset = readerOffset, beforeCross = readerCross;
        scrollReader(-(readerHorizontal() ? delta.x : delta.y));
        readerCross += readerHorizontal() ? delta.y : delta.x;
        const int group = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
        if (group < static_cast<int>(readerLayout.groups.size())) {
            const auto& pages = readerLayout.groups[group].pages;
            if (readerHorizontal()) {
                const double height = std::max(pages[0].height, pages[1].height);
                readerCross = std::clamp(readerCross, -std::max(0.0, height - (winHeight - 52.0)), 0.0);
            }
            else {
                const double width = pages[0].width + (readerDouble() ? pages[1].width + 16 : 0);
                const double limit = std::max(0.0, (width - winWidth) / 2);
                readerCross = std::clamp(readerCross, -limit, limit);
            }
        }
        return readerHorizontal() ? KineticPan::Vector{beforeOffset - readerOffset, readerCross - beforeCross} :
            KineticPan::Vector{readerCross - beforeCross, beforeOffset - readerOffset};
    }

    void updateKinetic() {
        if (!kineticMotion.active()) return;
        const double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - kineticStartedAt).count();
        const auto offset = kineticMotion.at(elapsed);
        if (readingEnabled()) {
            const KineticPan::Vector delta{offset.x - kineticLastOffset.x, offset.y - kineticLastOffset.y};
            const auto actual = applyReaderPan(delta);
            if (std::abs(actual.x - delta.x) > .01 || std::abs(actual.y - delta.y) > .01) stopKinetic();
            kineticLastOffset = offset;
        }
        else {
            const auto rect = currentImageRect();
            const int limitX = static_cast<int>(PanPolicy::limit(rect.right - rect.left, imageViewportWidth()));
            const int limitY = static_cast<int>(PanPolicy::limit(rect.bottom - rect.top, winHeight));
            const int x = kineticImageAnchor.x + static_cast<int>(std::lround(offset.x));
            const int y = kineticImageAnchor.y + static_cast<int>(std::lround(offset.y));
            curPar.slideCur = curPar.slideTarget = {
                std::clamp(x, -limitX, limitX), std::clamp(y, -limitY, limitY)};
            smoothShift = false;
            if (x < -limitX || x > limitX || y < -limitY || y > limitY) stopKinetic();
        }
    }

    bool isImageDoubleClick(int x, int y) {
        const auto now = std::chrono::steady_clock::now();
        const auto elapsed = duration_cast<std::chrono::milliseconds>(now - lastClickTimestamp).count();
        const int tolerance = std::max(1, 5 * overlayDpi() / 96);
        const bool result = !lastClickDragged && 10 < elapsed && elapsed < 300 &&
            std::abs(x - lastClickPosition.x) <= tolerance &&
            std::abs(y - lastClickPosition.y) <= tolerance;
        lastClickTimestamp = result ? std::chrono::steady_clock::time_point{} : now;
        lastClickPosition = {x, y};
        lastClickDragged = false;
        return result;
    }

    void beginImagePan() {
        stopKinetic();
        panPrecisionUsed = false;
        panGesture.reset(); panTimestamp = std::chrono::steady_clock::now();
        lastPanDelta = {}; panMoveCount = 0;
        smoothShift = false;
        curPar.zoomTarget = curPar.zoomCur;
        curPar.slideTarget = curPar.slideCur;
        SetCapture(m_hWnd);
    }

    // 图片（或连续阅读的整条内容）比视口大多少倍，决定快拖时最多能加速到几倍。
    double panOverflow() const {
        if (readingEnabled()) {
            const double viewport = std::max(1.0, double(readerViewportExtent()));
            return readerLayout.total / viewport;
        }
        const auto rect = currentImageRect();
        return std::max(double(rect.right - rect.left) / std::max(1, imageViewportWidth()),
            double(rect.bottom - rect.top) / std::max(1, winHeight));
    }

    PanPolicy::Delta imagePanDelta(int x, int y, WPARAM flags, bool canX, bool canY) {
        const auto now = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(now - panTimestamp).count();
        panTimestamp = now;
        const auto result = panGesture.move(x - mousePressPos.x, y - mousePressPos.y,
            elapsed, overlayDpi(), panOverflow(), (flags & MK_SHIFT) != 0, canX, canY);
        // 不可拖动的轴不能贡献甩动速度（例如竖长图上的快速横移）。
        panSampleMouse = {canX ? double(x - mousePressPos.x) : 0, canY ? double(y - mousePressPos.y) : 0};
        panSampleSeconds = elapsed;
        panSampleTime = std::chrono::duration<double>(now.time_since_epoch()).count();
        panSamplePrecision = (flags & MK_SHIFT) != 0;
        panPrecisionUsed |= panSamplePrecision;
        lastPanDelta = result; ++panMoveCount;
        mousePressPos = {x, y};
        return result;
    }

    void OnMouseDown(WPARAM btnState, int x, int y, WPARAM wParam) override {
        // 按下鼠标立即收起悬停提示，离开这个按钮再回来才重新计时。
        if (tooltipKey >= 0) { tooltipSuppressed = true; if (tooltipVisible) { tooltipVisible = false; operateQueue.push({ ActionENUM::refresh }); } }
        stopKeyboardPan();
        stopKinetic();
        switch ((uint64_t)btnState)
        {
        case WM_LBUTTONDOWN: {//左键
            if(!layerHintPath.empty()&&layerHintRect.contains(x,y)&&CanBrowseLayers()&&!readingEnabled()){
                presentationClickCandidate=presentationCloseClickCandidate=false;mouseIsPressing=false;
                dismissLayerHint();OnContextMenuCommand(WPARAM(ContextMenu::psdLayers));dockPress=true;return;
            }
            if(CanBrowseLayers()&&!readingEnabled()&&extraUIFlag==ShowExtraUI::bottomToolbar&&
                OverlayLayout::layerButtonRect(imageViewportWidth(),winHeight,overlayDpi()).contains(x,y)){
                presentationClickCandidate=presentationCloseClickCandidate=false;mouseIsPressing=false;
                OnContextMenuCommand(WPARAM(ContextMenu::psdLayers));dockPress=true;return;
            }
            if(savePromptVisible()){
                const auto prompt=savePromptLayout();
                if(savePromptPress.begin(prompt,x,y)){
                    presentationClickCandidate=presentationCloseClickCandidate=false;mouseIsPressing=false;SetCapture(m_hWnd);
                    operateQueue.push({ActionENUM::refresh});return;
                }
            }
            if(psdDock.splitterHit(x)) {dockResizing=true;SetCapture(m_hWnd);return;}
            if (psdDock.contains(x,y) && !(presentationCloseVisible() &&
                OverlayLayout::presentationCloseRect(winWidth,winHeight,overlayDpi()).contains(x,y))) {
                dockPress=true;psdDock.click(x,y);psdDock.layout(winWidth,winHeight,overlayDpi());
                if(psdDock.draggingScroll())SetCapture(m_hWnd);
                operateQueue.push({ActionENUM::refresh});return;
            }
            const bool probeInput = !interactionProbePath.empty();
            if (probeInput) {
                ++probePressCount; probePressRoute = 0; probePressX = x; probePressY = y;
                POINT actual{}; GetCursorPos(&actual); ScreenToClient(m_hWnd, &actual);
                probeActualX = actual.x; probeActualY = actual.y;
            }
            // 窗口移动、捕获释放或排队的离开消息可能让悬停缓存过期。
            // 空闲点击按当前坐标重新命中；不能在已有拖拽/捕获期间补一次移动。
            if (!mouseIsPressing && !windowDragActive && !frameDragging)
                OnMouseMove(0, x, y);
            if (frameControlsVisible()) {
                const auto rect = AnimationControls::bar(winWidth, overlayDpi());
                if (x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height) {
                    frameControlsUntil = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                    presentationClickCandidate = false;
                    mouseIsPressing = false;
                    if (y >= rect.y + rect.height / 2) {
                        frameDragging = true;
                        SetCapture(m_hWnd);
                        seekFrameAt(x);
                    }
                    else {
                        const int button = std::clamp((x - rect.x) * 4 / rect.width, 0, 3);
                        if (button == 0) seekAnimationFrame(curPar.curFrameIdx - 1);
                        else if (button == 1) toggleAnimationPause();
                        else if (button == 2) seekAnimationFrame(curPar.curFrameIdx + 1);
                        else { seekAnimationFrame(curPar.curFrameIdx);
                            handleAnimationControl(extraUIRes.animationBarPlaying.cols * 7 / 8 +
                                (winWidth - extraUIRes.animationBarPlaying.cols) / 2, 0); }
                        operateQueue.push({ActionENUM::refresh});
                    }
                    return;
                }
            }
            if (presentationCloseVisible() &&
                OverlayLayout::presentationCloseRect(winWidth, winHeight, overlayDpi()).contains(x, y)) {
                presentationClickCandidate = false;
                presentationCloseClickCandidate = true;
                mouseIsPressing = false;
                SetCapture(m_hWnd);
                return;
            }

            if (readingEnabled() && (y >= winHeight - 44 ||
                !(showExif && imageInfoPanelRect.contains(cv::Point{x, y})))) {
                if (handleReaderClick(x, y)) return;
            }
            if (isHomeOpenButtonAt(x, y)) {
                presentationClickCandidate = false;
                mouseIsPressing = false;
                openImageFromDialog();
                return;
            }
            if (isHomeSettingsButtonAt(x, y)) {
                presentationClickCandidate = false;
                mouseIsPressing = false;
                ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 0 });
                return;
            }
            if (isHomeAssociationButtonAt(x, y)) {
                // 直接打开设置的「文件关联」一节（入口编号 1，见 SettingsPage::sectionForEntry）
                presentationClickCandidate = false;
                mouseIsPressing = false;
                ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 1 });
                return;
            }

            // 点「实况」标记只当作播放请求：不开始拖动，沉浸预览下也不算点在图片外面
            if (currentIsLivePhoto() && liveBadgeRect.contains(x, y)) {
                presentationClickCandidate = false;
                mouseIsPressing = false;
                if (!(livePlayback.active && livePlayback.withSound))
                    startLivePlayback(true);
                return;
            }

            if (showExif && imageInfoPanelRect.contains(cv::Point{ x, y })) {
                presentationClickCandidate = false;
                mouseIsPressing = false;
                if (imageInfoCloseRect.contains(cv::Point{ x, y })) {
                    showExif = false;
                    imageInfoScrollOffset = 0;
                    operateQueue.push({ ActionENUM::refresh });
                }
                return;
            }

            const bool zoomTextClicked = extraUIFlag == ShowExtraUI::bottomToolbar &&
                OverlayLayout::zoomTextRect(imageViewportWidth(), winHeight, overlayDpi()).contains(x, y);
            if (zoomTextEditing && !zoomTextClicked)
                commitZoomTextEdit();
            if (zoomTextClicked) {
                if (!zoomTextEditing)
                    beginZoomTextEdit();
                mouseIsPressing = false;
                return;
            }

            if (presentationMode && cursorPos == CursorPos::centerArea) {
                if (probeInput) probePressRoute = 4;
                const bool insideImage = isPointInsideCurrentImage(x, y);
                // 沉浸预览里图片区域此前直接吞掉按下事件，双击根本走不到判定。
                // 图片上的双击要和普通窗口里一样触发配置的动作。
                if (insideImage) {
                    if (isImageDoubleClick(x, y)) {
                        presentationClickCandidate = false;
                        mouseIsPressing = false;
                        applyDoubleClickAction();
                        return;
                    }
                }
                presentationClickCandidate = !insideImage;
                presentationPressPos = { x, y };
                mousePressPos = { x, y };
                mouseIsPressing = insideImage;
                if (mouseIsPressing) beginImagePan();
                return;
            }

            if (cursorPos == CursorPos::centerArea) {
                if (isImageDoubleClick(x, y)) {
                    if (probeInput) probePressRoute = 6;
                    applyDoubleClickAction();
                }
                else if (ViewerOptions::dragShouldMoveWindow(
                    ViewerOptions::dragMovesWindow(GlobalVar::settingParameter.reserve),
                    presentationMode,
                    // 用户手动缩放过之后，拖拽一律作用在图片上：他这时候是在看图的
                    // 细节，把窗口拖走完全不是他要的。
                    imageHasPanRoom() || curPar.zoomUserAdjusted) &&
                    // 最大化和全屏的窗口没法拖着走，这两种状态下保持原来的平移。
                    !IsZoomed(m_hWnd) && !jarkUtils::IsFullScreen(m_hWnd) &&
                    ((wParam & MK_SHIFT) == 0 || !isPointInsideCurrentImage(x, y))) {
                    beginWindowDrag();
                    if (probeInput) probePressRoute = 7;
                    return;
                }
                else {
                    mouseIsPressing = isPointInsideCurrentImage(x, y);
                    if (probeInput) probePressRoute = mouseIsPressing ? 5 : 8;
                    if (mouseIsPressing) beginImagePan();
                }
            }

            mousePressPos = { x, y };

            const auto toolbarCommand = ToolbarCommand::resolve(
                OverlayLayout::hitTest(imageViewportWidth(), winHeight, x, y, overlayDpi(), edgeArrowsEnabled()));
            switch (toolbarCommand) {
            case ToolbarCommand::Command::PreviousImage: operateQueue.push({ ActionENUM::preImg }); break;
            case ToolbarCommand::Command::PlayPause: operateQueue.push({ ActionENUM::toggleSlideshow }); break;
            case ToolbarCommand::Command::NextImage: operateQueue.push({ ActionENUM::nextImg }); break;
            case ToolbarCommand::Command::RotateLeft: operateQueue.push({ ActionENUM::rotateLeft }); break;
            case ToolbarCommand::Command::RotateRight: operateQueue.push({ ActionENUM::rotateRight }); break;
            case ToolbarCommand::Command::FlipHorizontal: operateQueue.push({ ActionENUM::flipHorizontal }); break;
            case ToolbarCommand::Command::FlipVertical: operateQueue.push({ ActionENUM::flipVertical }); break;
            case ToolbarCommand::Command::ZoomFit: operateQueue.push({ ActionENUM::zoomFit }); break;
            case ToolbarCommand::Command::FitImage:
                // 和「适应窗口」相反：这次是窗口去贴合图片，让原图一次看完。
                // 沉浸预览是铺满工作区的无边框半透明窗口，在那里改窗口尺寸没有意义，
                // 看到的只会是「全屏透明状态下图片被缩小」。所以先退回带边框窗口，
                // 再把窗口撑成图片的大小。
                applyImageFittedWindowSize();
                // 不能锚定：锚定那条路径（applyAnchoredWindowImageLayout）会按工作区
                // 重算缩放，把刚刚贴合好的窗口与缩放这一对关系覆盖掉，窗口和画面就
                // 又对不上了。这是用户明确指定的尺寸，不该再被自动重算。
                framedWindowAnchored = false;
                operateQueue.push({ ActionENUM::refresh });
                break;
            case ToolbarCommand::Command::ZoomActual: operateQueue.push({ ActionENUM::zoomActual }); break;
            case ToolbarCommand::Command::Fullscreen: operateQueue.push({ ActionENUM::toggleFullScreen }); break;
            case ToolbarCommand::Command::Settings: ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 0 }); break;
            case ToolbarCommand::Command::ZoomOut: operateQueue.push({ ActionENUM::zoomOut }); break;
            case ToolbarCommand::Command::ZoomIn: operateQueue.push({ ActionENUM::zoomIn }); break;
            case ToolbarCommand::Command::ScreenPicker: openScreenPicker(); break;
            case ToolbarCommand::Command::EditZoom:
            case ToolbarCommand::Command::None:
                if (cursorPos == CursorPos::leftEdge)
                    operateQueue.push({ ActionENUM::preImg });
                else if (cursorPos == CursorPos::rightEdge)
                    operateQueue.push({ ActionENUM::nextImg });
                break;
            }
            return;
        }

        case WM_RBUTTONDOWN: {//右键
            colorMenuRequested=extraUIFlag==ShowExtraUI::bottomToolbar && OverlayLayout::screenPickerRect(winWidth,winHeight,overlayDpi()).contains(x,y);
            rightClickMenuRequested = (wParam & MK_CONTROL) != 0;
            if(!colorMenuRequested&&!rightClickMenuRequested&&!(savePromptVisible()&&savePromptLayout().panel.contains(x,y))&&GlobalVar::settingParameter.reserve[ViewerOptions::RIGHT_DRAG_INDEX]&&
                curPar.imageAssetPtr&&!curPar.imageAssetPtr->isLoading&&hasCurrentImagePath()&&x<imageViewportWidth()&&
                !(extraUIFlag==ShowExtraUI::bottomToolbar&&OverlayLayout::toolbarRect(winWidth,winHeight,overlayDpi()).contains(x,y))){
                stopKinetic();stopKeyboardPan();heldZoomKey=0;
                curPar.selectZoomTarget(curPar.zoomCur);rightZoomSlide=curPar.slideCur;rightZoom.begin(x,y,curPar.zoomCur);SetCapture(m_hWnd);
            }
            return;
        }

        case WM_MBUTTONDOWN: {//中键
            operateQueue.push({ ActionENUM::toggleExif });
            return;
        }

        case WM_XBUTTONDOWN: {//侧键
            WORD xButton = GET_XBUTTON_WPARAM(wParam);
            if (xButton == XBUTTON1) {
                operateQueue.push({ ActionENUM::nextImg });
            }
            else if (xButton == XBUTTON2) {
                operateQueue.push({ ActionENUM::preImg });
            }
            return;
        }

        default: {
            JARK_LOG("{} KeyValue: 0x{:04x}", __FUNCTION__, (uint64_t)btnState);
        }break;
        }
    }

    void OnMouseUp(WPARAM btnState, int x, int y, WPARAM wParam) override {
        switch ((uint64_t)btnState)
        {
        case WM_LBUTTONUP: {//左键
            if(savePromptPress.held()){
                const int button=savePromptPress.release(savePromptLayout(),x,y);
                ReleaseCapture();
                if(savePromptVisible()){
                    if(button==0)saveCurrentOriginal();else if(button==1)saveCurrentImageCopy();else if(button==2)transformHintPending=false;
                }
                operateQueue.push({ActionENUM::refresh});return;
            }
            if(dockResizing){dockResizing=false;ReleaseCapture();return;}
            if(dockPress){psdDock.release();dockPress=false;if(GetCapture()==m_hWnd)ReleaseCapture();operateQueue.push({ActionENUM::refresh});return;}
            if (frameDragging) {
                seekFrameAt(x);
                frameDragging = false;
                ReleaseCapture();
                return;
            }
            if (windowDragActive) {
                endWindowDrag();
                operateQueue.push({ ActionENUM::refresh });
                return;
            }
            if (presentationCloseClickCandidate) {
                const bool shouldClose = presentationCloseVisible() &&
                    OverlayLayout::presentationCloseRect(winWidth, winHeight, overlayDpi()).contains(x, y);
                presentationCloseClickCandidate = false;
                mouseIsPressing = false;
                ReleaseCapture();
                if (shouldClose)
                    operateQueue.push({ ActionENUM::requestExit, 1 });
                return;
            }
            if (presentationMode && presentationClickCandidate) {
                const int deltaX = x - presentationPressPos.x;
                const int deltaY = y - presentationPressPos.y;
                const bool isClick = deltaX * deltaX + deltaY * deltaY <= 25 &&
                    !isPointInsideCurrentImage(x, y);
                presentationClickCandidate = false;
                mouseIsPressing = false;
                if (isClick) {
                    exitPresentationMode();
                    return;
                }
            }
            // 有些输入会合并最后一次移动；按松手坐标补齐最后增量，不重套起始位移。
            if (mouseIsPressing && GetCapture() == m_hWnd &&
                (x != mousePressPos.x || y != mousePressPos.y))
                OnMouseMove((wParam & MK_SHIFT) | MK_LBUTTON, x, y);
            const auto now = std::chrono::steady_clock::now();
            if (mouseIsPressing) {
                ++panReleases;
                kineticReleaseY = curPar.slideCur.y;
                kineticReleaseReaderOffset = readerOffset;
            }
            const bool canCoast = mouseIsPressing && !panPrecisionUsed && GetCapture() == m_hWnd && (wParam & MK_SHIFT) == 0 &&
                hasCurrentImagePath() && !curPar.imageAssetPtr->isLoading;
            const auto velocity = canCoast ? kineticSamples.release(
                std::chrono::duration<double>(now.time_since_epoch()).count(), overlayDpi()) : KineticPan::Vector{};
            mouseIsPressing = false;
            panGesture.reset(); kineticSamples.reset();
            if (GetCapture() == m_hWnd) ReleaseCapture();
            // ReleaseCapture 会同步调用 OnCaptureLost；必须在其返回后才启动松手惯性。
            if (canCoast && kineticMotion.start(velocity, KineticPan::AUTO_SENSITIVITY, winWidth, winHeight)) {
                kineticStartedAt = std::chrono::steady_clock::now();
                kineticImageAnchor = curPar.slideCur;
                kineticLastOffset = {};
                kineticLastVelocity = kineticMotion.velocity();
                ++kineticStarts;
            }
            operateQueue.push({ ActionENUM::refresh });
            return;
        }

        case WM_RBUTTONUP: {//右键
            const bool zoomGesture=rightZoom.release();
            ++probeRightZoomReleases;
            if(GetCapture()==m_hWnd)ReleaseCapture();
            if(zoomGesture){curPar.selectZoomTarget(curPar.zoomCur);rightClickMenuRequested=colorMenuRequested=false;return;}
            if(colorMenuRequested){colorMenuRequested=false;rightClickMenuRequested=false;openColorPanel();return;}
            const bool controlHeld = rightClickMenuRequested || (wParam & MK_CONTROL) != 0;
            rightClickMenuRequested = false;
            if (ContextMenuPolicy::rightClickOpensMenu(
                GlobalVar::settingParameter.rightClickAction, controlHeld)) {
                POINT point{ x, y };
                ClientToScreen(m_hWnd, &point);
                PostMessageW(m_hWnd, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(m_hWnd),
                    MAKELPARAM(point.x, point.y));
            }
            else {
                operateQueue.push({ ActionENUM::requestExit, 1 });
            }
            return;
        }

        case WM_MBUTTONUP: {//中键
            return;
        }

        case WM_XBUTTONUP: {//侧键
            //WORD xButton = GET_XBUTTON_WPARAM(wParam);
            //if (xButton == XBUTTON1){}
            //else if (xButton == XBUTTON2){}
            return;
        }

        default: {
            JARK_LOG("{} KeyValue: 0x{:04x}", __FUNCTION__, (uint64_t)btnState);
        }break;
        }
    }

    void OnMouseMove(WPARAM btnState, int x, int y) override {
        const bool readerHover=false; // 浮动「退出阅读」按钮已去掉（压内容），退出走底部阅读条
        if(readerHover!=readerToggleHovered){readerToggleHovered=readerHover;operateQueue.push({ActionENUM::refresh});}
        {const bool hintHover=!layerHintPath.empty()&&layerHintRect.contains(x,y);
            if(hintHover!=layerHintHovered){layerHintHovered=hintHover;operateQueue.push({ActionENUM::refresh});}}
        if(savePromptVisible())operateQueue.push({ActionENUM::refresh});
        if(psdDock.move(x,y))operateQueue.push({ActionENUM::refresh});
        if(psdDock.draggingScroll())return;
        if(rightZoom.held()){
            if(!(btnState&MK_RBUTTON)){rightZoom.cancel();if(GetCapture()==m_hWnd)ReleaseCapture();return;}
            const auto zoom=rightZoom.move(x,y,overlayDpi(),GlobalVar::settingParameter.reserve[ViewerOptions::RIGHT_DRAG_SENSITIVITY],
                GlobalVar::settingParameter.reserve[ViewerOptions::RIGHT_DRAG_INDEX]==2);
            if(zoom){
                const auto previous=curPar.zoomTarget;const double ratio=double(*zoom)/rightZoom.initialZoom();
                // 右拖与方向键一样围绕窗口中心缩放，不让起拖位置改变图片的平移。
                // 从手势初始偏移计算，避免高频消息的整数取整累计漂移。
                curPar.slideCur=curPar.slideTarget=Cood{int(std::lround(rightZoomSlide.x*ratio)),int(std::lround(rightZoomSlide.y*ratio))};
                curPar.zoomCur=curPar.zoomTarget=*zoom;curPar.zoomUserAdjusted=curPar.viewingTemporaryZoom=true;
                applyReaderZoom(previous,ActionENUM::zoomPercent);constrainLongImage();constrainPanAfterTransform();showZoomIndicator();
                operateQueue.push({ActionENUM::refresh});
            }
            return;
        }
        if(dockResizing){psdDock.resize(x);operateQueue.push({ActionENUM::refresh});return;}
        if(psdDock.splitterHit(x)){SetCursor(LoadCursorW(nullptr,IDC_SIZEWE));return;}
        if(psdDock.contains(x,y) && !mouseIsPressing && !windowDragActive &&
            !(presentationCloseVisible() && OverlayLayout::presentationCloseRect(winWidth,winHeight,overlayDpi()).contains(x,y))) {
            SetCursor(LoadCursorW(nullptr,IDC_ARROW));return;
        }
        if ((mouseIsPressing || windowDragActive) && (btnState & MK_LBUTTON) != 0) {
            const int tolerance = std::max(1, 5 * overlayDpi() / 96);
            if (std::abs(x - lastClickPosition.x) > tolerance ||
                std::abs(y - lastClickPosition.y) > tolerance) lastClickDragged = true;
        }
        if (frameDragging) { seekFrameAt(x); return; }
        if (curPar.imageAssetPtr && !curPar.imageAssetPtr->frames.empty()) {
            const auto rect = AnimationControls::bar(winWidth, overlayDpi());
            if (x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height) {
                frameControlsUntil = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                operateQueue.push({ActionENUM::refresh});
            }
        }
        if (readingEnabled() && mouseIsPressing && (btnState & MK_LBUTTON) != 0) {
            const auto delta = imagePanDelta(x, y, btnState, true, true);
            const auto actual = applyReaderPan({double(delta.x), double(delta.y)});
            const bool canPrimary = readerLayout.total > readerViewportExtent();
            bool canCross = false;
            const int group = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
            if (group < static_cast<int>(readerLayout.groups.size())) {
                const auto& pages = readerLayout.groups[group].pages;
                canCross = readerHorizontal() ? std::max(pages[0].height, pages[1].height) > winHeight - 52.0 :
                    pages[0].width + (readerDouble() ? pages[1].width + 16 : 0) > winWidth;
            }
            if (!(readerHorizontal() ? canPrimary : canCross)) panSampleMouse.x = 0;
            if (!(readerHorizontal() ? canCross : canPrimary)) panSampleMouse.y = 0;
            kineticSamples.add(panSampleTime, panSampleSeconds, panSampleMouse, actual, panSamplePrecision);
            return;
        }
        mousePos = { x, y };
        SetCursor(LoadCursorW(nullptr, isHomeOpenButtonAt(x, y) || isHomeSettingsButtonAt(x, y) || isHomeAssociationButtonAt(x, y) ? IDC_HAND : IDC_ARROW));

        if (presentationClickCandidate) {
            const int deltaX = x - presentationPressPos.x;
            const int deltaY = y - presentationPressPos.y;
            if (deltaX * deltaX + deltaY * deltaY > 25)
                presentationClickCandidate = false;
        }

        updateLiveBadgeHover(x, y);
        // 悬停在「实况」标记上时不唤出顶部动图条等浮层，免得挡住标记
        if (mouseIsPressing || liveBadgeHovered) {
            cursorPos = CursorPos::centerArea;
        }
        else {
            switch (OverlayLayout::hitTest(imageViewportWidth(), winHeight, x, y, overlayDpi(), edgeArrowsEnabled())) {
            case OverlayLayout::Hit::EdgePreviousImage:
                cursorPos = CursorPos::leftEdge;
                break;
            case OverlayLayout::Hit::EdgeNextImage:
                cursorPos = CursorPos::rightEdge;
                break;
            case OverlayLayout::Hit::ToolbarPreviousImage:
                cursorPos = CursorPos::toolbarPrevious;
                break;
            case OverlayLayout::Hit::ToolbarPlayPause:
                cursorPos = CursorPos::toolbarPlayPause;
                break;
            case OverlayLayout::Hit::ToolbarNextImage:
                cursorPos = CursorPos::toolbarNext;
                break;
            case OverlayLayout::Hit::RotateLeft:
                cursorPos = CursorPos::toolbarRotateLeft;
                break;
            case OverlayLayout::Hit::RotateRight:
                cursorPos = CursorPos::toolbarRotateRight;
                break;
            case OverlayLayout::Hit::FlipHorizontal:
                cursorPos = CursorPos::toolbarFlipHorizontal;
                break;
            case OverlayLayout::Hit::FlipVertical:
                cursorPos = CursorPos::toolbarFlipVertical;
                break;
            case OverlayLayout::Hit::ZoomFit:
                cursorPos = CursorPos::toolbarZoomFit;
                break;
            case OverlayLayout::Hit::FitImage:
                cursorPos = CursorPos::toolbarFitImage;
                break;
            case OverlayLayout::Hit::ZoomActual:
                cursorPos = CursorPos::toolbarZoomActual;
                break;
            case OverlayLayout::Hit::Fullscreen:
                cursorPos = CursorPos::toolbarFullscreen;
                break;
            case OverlayLayout::Hit::Favorite:
                cursorPos = CursorPos::toolbarFavorite;
                break;
            case OverlayLayout::Hit::CopyImage:
                cursorPos = CursorPos::toolbarCopy;
                break;
            case OverlayLayout::Hit::DeleteImage:
                cursorPos = CursorPos::toolbarDelete;
                break;
            case OverlayLayout::Hit::Settings:
                cursorPos = CursorPos::toolbarSetting;
                break;
            case OverlayLayout::Hit::ZoomOut:
                cursorPos = CursorPos::toolbarZoomOut;
                break;
            case OverlayLayout::Hit::ZoomText:
                cursorPos = CursorPos::toolbarZoomText;
                break;
            case OverlayLayout::Hit::ZoomIn:
                cursorPos = CursorPos::toolbarZoomIn;
                break;
            case OverlayLayout::Hit::ScreenPicker:
                cursorPos = CursorPos::toolbarScreenPicker;
                break;
            case OverlayLayout::Hit::Toolbar:
                cursorPos = CursorPos::toolbar;
                break;
            case OverlayLayout::Hit::PresentationClose:
                cursorPos = presentationCloseVisible() ? CursorPos::presentationClose : CursorPos::centerArea;
                break;
            default:
                cursorPos = CursorPos::centerArea;
                break;
            }

            if(readerToggleHovered) cursorPos=CursorPos::toolbar;
            if(layerHintHovered) cursorPos=CursorPos::toolbar;
            if(CanBrowseLayers()&&!readingEnabled()&&
                OverlayLayout::layerButtonRect(imageViewportWidth(),winHeight,overlayDpi()).contains(x,y))
                cursorPos=CursorPos::toolbar;

            if (y < 50 && abs(x - winWidth / 2) < 100) {
                cursorPos = CursorPos::centerTop;
            }
        }

        if (cursorPosLast != cursorPos) {
            switch (cursorPos) {
            case CursorPos::leftEdge:
                extraUIFlag = ShowExtraUI::leftArrow;
                break;
            case CursorPos::centerTop:
                extraUIFlag = curPar.imageAssetPtr->format == ImageFormat::Animated ?
                    ShowExtraUI::animationBar : ShowExtraUI::none;
                break;
            case CursorPos::centerArea:
            case CursorPos::presentationClose:
                extraUIFlag = ShowExtraUI::none;
                break;
            case CursorPos::rightEdge:
                extraUIFlag = ShowExtraUI::rightArrow;
                break;
            case CursorPos::toolbarRotateLeft:
            case CursorPos::toolbarRotateRight:
            case CursorPos::toolbarFlipHorizontal:
            case CursorPos::toolbarFlipVertical:
            case CursorPos::toolbarZoomFit:
            case CursorPos::toolbarFitImage:
            case CursorPos::toolbarZoomActual:
            case CursorPos::toolbarFullscreen:
            case CursorPos::toolbarFavorite:
            case CursorPos::toolbarCopy:
            case CursorPos::toolbarDelete:
            case CursorPos::toolbarSetting:
            case CursorPos::toolbarZoomOut:
            case CursorPos::toolbarZoomText:
            case CursorPos::toolbarZoomIn:
            case CursorPos::toolbarScreenPicker:
            case CursorPos::toolbarPrevious:
            case CursorPos::toolbarPlayPause:
            case CursorPos::toolbarNext:
            case CursorPos::toolbar:
                extraUIFlag = ShowExtraUI::bottomToolbar;
                break;
            }

            if (zoomTextEditing)
                extraUIFlag = ShowExtraUI::bottomToolbar;

            operateQueue.push({ ActionENUM::refresh });
            cursorPosLast = cursorPos;
        }

        if (windowDragActive) {
            updateWindowDrag();
            return;
        }

        if (mouseIsPressing && (btnState & MK_LBUTTON) != 0) {
            const auto rect = currentImageRect();
            const int limitX = static_cast<int>(PanPolicy::limit(rect.right - rect.left, imageViewportWidth()));
            const int limitY = static_cast<int>(PanPolicy::limit(rect.bottom - rect.top, winHeight));
            const auto delta = imagePanDelta(x, y, btnState, limitX > 0, limitY > 0);
            const Cood before = curPar.slideCur;
            curPar.slideCur.x = std::clamp(curPar.slideCur.x + delta.x, -limitX, limitX);
            curPar.slideCur.y = std::clamp(curPar.slideCur.y + delta.y, -limitY, limitY);
            curPar.slideTarget = curPar.slideCur;
            kineticSamples.add(panSampleTime, panSampleSeconds, panSampleMouse,
                {double(curPar.slideCur.x - before.x), double(curPar.slideCur.y - before.y)}, panSamplePrecision);
            smoothShift = false;
            operateQueue.push({ ActionENUM::refresh });
        }
    }

    void OnMouseLeave() override {
        readerToggleHovered=false;
        if(layerHintHovered){layerHintHovered=false;operateQueue.push({ActionENUM::refresh});}
        if(psdDock.draggingScroll()&&GetCapture()==m_hWnd)return;
        if(psdDock.move(-1,-1))operateQueue.push({ActionENUM::refresh});
        if (mouseIsPressing && GetCapture() == m_hWnd) return;
        endWindowDrag();
        liveBadgeHovered = false;
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        cursorPosLast = cursorPos = CursorPos::centerArea;
        extraUIFlag = zoomTextEditing ? ShowExtraUI::bottomToolbar : ShowExtraUI::none;
        mouseIsPressing = false;
        operateQueue.push({ ActionENUM::refresh });
    }

    void OnMouseWheel(UINT nFlags, short zDelta, int x, int y) override {
        if (GetKeyState(VK_MENU) & 0x8000) nFlags |= WheelInput::ALT_FLAG;
        stopKeyboardPan();
        stopKinetic();
        POINT clientPoint{ static_cast<short>(x), static_cast<short>(y) };
        ScreenToClient(m_hWnd, &clientPoint);
        // 滚轮缩放以「滚轮发生时」的光标为锚点：滚轮消息自己带着光标位置，比上一次 WM_MOUSEMOVE 记下的可靠
        // （键盘翻页后没动过鼠标、或窗口刚激活时，mousePos 还是旧的，图会绕着别处缩放）
        mousePos = { clientPoint.x, clientPoint.y };
        if(!(nFlags & WheelInput::ALT_FLAG) && psdDock.wheel(clientPoint.x,clientPoint.y,zDelta)) {
            operateQueue.push({ActionENUM::refresh});return;
        }
        if (showExif && (nFlags & (MK_CONTROL | MK_SHIFT | WheelInput::ALT_FLAG)) == 0 &&
            imageInfoPanelRect.contains(cv::Point{ clientPoint.x, clientPoint.y })) {
            if (imageInfoContentHeight > imageInfoViewportHeight) {
                const int step = TextRenderingPolicy::scaledPixelSize(54, GetDpiForWindow(m_hWnd));
                imageInfoScrollOffset = ImageInfoPresentation::clampScrollOffset(
                    imageInfoContentHeight, imageInfoViewportHeight,
                    imageInfoScrollOffset + (zDelta < 0 ? step : -step));
                operateQueue.push({ ActionENUM::refresh });
            }
            return;
        }

        const int panStep = std::max(1, (winWidth + winHeight) / 16);
        const auto* shortcutStorage = GlobalVar::settingParameter.reserve;
        const auto modifiedWheel = readingEnabled() ?
            WheelInput::resolveReader(nFlags, zDelta, panStep, readerHorizontal(),
                ShortcutConfig::getReaderWheelAction(shortcutStorage, 0),
                ShortcutConfig::getReaderWheelAction(shortcutStorage, 1),
                ShortcutConfig::getReaderWheelAction(shortcutStorage, 2),
                ShortcutConfig::getReaderWheelAction(shortcutStorage, 3)) :
            WheelInput::resolve(nFlags, zDelta, panStep,
            ShortcutConfig::getWheelAction(shortcutStorage, 0),
            ShortcutConfig::getWheelAction(shortcutStorage, 1),
            ShortcutConfig::getWheelAction(shortcutStorage, 2),
            ShortcutConfig::getWheelAction(shortcutStorage, 3));
        if (!interactionProbePath.empty()) {
            ++probeWheelCount;
            probeWheelIntent = static_cast<int>(modifiedWheel.intent);
        }
        switch (modifiedWheel.intent) {
        // 滚轮缩放一律以光标为锚点（Picasa 同样如此）。滚轮方案引入后默认滚轮也走这里，
        // 原先没带锚点标记，实际一直是绕窗口中心缩放，和上面「滚轮以光标为锚点」的设计不符。
        case WheelInput::Intent::ZoomIn:
            operateQueue.push({ ActionENUM::zoomIn, ZOOM_ANCHOR_CURSOR, zDelta });
            return;
        case WheelInput::Intent::ZoomOut:
            operateQueue.push({ ActionENUM::zoomOut, ZOOM_ANCHOR_CURSOR, zDelta });
            return;
        case WheelInput::Intent::PanVertical:
            if (readingEnabled()) {
                applyReaderPan({0, double(zDelta) / WHEEL_DELTA * std::max(1, winHeight - 52) / 5.0});
                operateQueue.push({ActionENUM::refresh});
                return;
            }
            operateQueue.push({ ActionENUM::slide, 0, modifiedWheel.verticalDelta });
            return;
        case WheelInput::Intent::PanHorizontal:
            if (readingEnabled()) {
                applyReaderPan({double(zDelta) / WHEEL_DELTA * winWidth / 5.0, 0});
                operateQueue.push({ActionENUM::refresh});
                return;
            }
            operateQueue.push({ ActionENUM::slide, modifiedWheel.horizontalDelta, 0 });
            return;
        case WheelInput::Intent::PreviousImage:
            operateQueue.push({ ActionENUM::preImg });
            return;
        case WheelInput::Intent::NextImage:
            operateQueue.push({ ActionENUM::nextImg });
            return;
        case WheelInput::Intent::Default:
            break;
        }

        switch (cursorPos)
        {
        case CursorPos::centerArea:
            operateQueue.push({ zDelta < 0 ? ActionENUM::zoomOut : ActionENUM::zoomIn,
                ZOOM_ANCHOR_CURSOR, zDelta });
            break;

        case CursorPos::leftEdge:
        case CursorPos::rightEdge:
        case CursorPos::toolbarPrevious:
        case CursorPos::toolbarNext:
            operateQueue.push({ zDelta < 0 ? ActionENUM::nextImg : ActionENUM::preImg });
            break;

        case CursorPos::toolbarSetting:
        case CursorPos::toolbarZoomText:
        case CursorPos::toolbarPlayPause:
        case CursorPos::toolbar:
        case CursorPos::centerTop:
        case CursorPos::presentationClose:
            break;

        case CursorPos::toolbarRotateLeft:
        case CursorPos::toolbarRotateRight:
            operateQueue.push({ zDelta < 0 ? ActionENUM::rotateRight : ActionENUM::rotateLeft });
            break;
        }
    }

    void OnMaximizeRequested() override {
        enterPresentationMode();
    }

    void handleEscapeKey() {
        const auto action = EscapeBehavior::resolve(
            presentationMode, jarkUtils::IsFullScreen(m_hWnd), IsZoomed(m_hWnd));
        switch (action) {
        case EscapeBehavior::Action::ExitPresentation:
            exitPresentationMode();
            break;
        case EscapeBehavior::Action::ExitFullScreen:
            toggleSystemFullscreen();
            break;
        case EscapeBehavior::Action::RestoreWindow:
            ShowWindow(m_hWnd, SW_RESTORE);
            break;
        case EscapeBehavior::Action::Ignore:
            break;
        }
    }

    uint32_t currentShortcutModifiers() const {
        uint32_t modifiers = ctrlIsPressing ? ShortcutConfig::MODIFIER_CONTROL : 0;
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
            modifiers |= ShortcutConfig::MODIFIER_SHIFT;
        if ((GetKeyState(VK_MENU) & 0x8000) != 0)
            modifiers |= ShortcutConfig::MODIFIER_ALT;
        return modifiers;
    }

    void panByKeyboard(int deltaX, int deltaY) {
        if (readingEnabled()) { applyReaderPan({double(deltaX), double(deltaY)}); operateQueue.push({ActionENUM::refresh}); return; }
        const int displayWidth = (curPar.rotation == 0 || curPar.rotation == 2) ?
            curPar.width : curPar.height;
        const int displayHeight = (curPar.rotation == 0 || curPar.rotation == 2) ?
            curPar.height : curPar.width;
        const int targetXMax = static_cast<int>(displayWidth * curPar.zoomTarget /
            2 / curPar.ZOOM_BASE);
        const int targetYMax = static_cast<int>(displayHeight * curPar.zoomTarget /
            2 / curPar.ZOOM_BASE);
        curPar.slideTarget.x = std::clamp(curPar.slideTarget.x + deltaX,
            -targetXMax, targetXMax);
        curPar.slideTarget.y = std::clamp(curPar.slideTarget.y + deltaY,
            -targetYMax, targetYMax);
        smoothShift = true;
    }

    bool keyboardPanning() const {
        return std::any_of(heldPanKeys.begin(), heldPanKeys.end(), [](WPARAM key) { return key != 0; });
    }

    void stopKeyboardPan() {
        if (keyboardPanning()) { curPar.slideTarget = curPar.slideCur; smoothShift = false; }
        heldPanKeys.fill(0); keyboardMotion.reset();
    }

    void beginKeyboardPan(WPARAM key, Cood direction) {
        if (std::find(heldPanKeys.begin(), heldPanKeys.end(), key) != heldPanKeys.end()) return;
        if (!keyboardPanning()) {
            keyboardMotion.reset();
            keyboardPanSince = keyboardPanTick = std::chrono::steady_clock::now();
            const int step = std::max(1, (winWidth + winHeight) / 16);
            panByKeyboard(direction.x * step, direction.y * step);
        }
        for (std::size_t i = 0; i < heldPanKeys.size(); ++i) {
            if (!heldPanKeys[i]) { heldPanKeys[i] = key; heldPanDirections[i] = direction; break; }
        }
        Cood combined{};
        for (std::size_t i = 0; i < heldPanKeys.size(); ++i) if (heldPanKeys[i]) {
            combined.x += heldPanDirections[i].x; combined.y += heldPanDirections[i].y;
        }
        if (combined.x == 0 && combined.y == 0) {
            keyboardMotion.reset(); curPar.slideTarget = curPar.slideCur; smoothShift = false;
        }
        operateQueue.push({ActionENUM::refresh});
    }

    void endKeyboardPan(WPARAM key) {
        const auto found = std::find(heldPanKeys.begin(), heldPanKeys.end(), key);
        if (found == heldPanKeys.end()) return;
        *found = 0;
        if (keyboardPanning()) {
            curPar.slideTarget = curPar.slideCur; smoothShift = false;
            keyboardPanSince -= std::chrono::milliseconds(180);
            return;
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - keyboardPanSince).count();
        keyboardMotion.reset();
        if (seconds >= .18) { curPar.slideTarget = curPar.slideCur; smoothShift = false; }
        operateQueue.push({ActionENUM::refresh});
    }

    void updateKeyboardPan() {
        if (!keyboardPanning()) return;
        if (GetForegroundWindow() != m_hWnd || !hasCurrentImagePath() || curPar.imageAssetPtr->isLoading) {
            stopKeyboardPan(); return;
        }
        KeyboardPanMotion::Vector direction{};
        for (std::size_t i = 0; i < heldPanKeys.size(); ++i) if (heldPanKeys[i]) {
            direction.x += heldPanDirections[i].x; direction.y += heldPanDirections[i].y;
        }
        const auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration<double>(now - keyboardPanSince).count() < .18) {
            keyboardPanTick = now;
            return;
        }
        const auto delta = keyboardMotion.move(direction,
            std::chrono::duration<double>(now - keyboardPanTick).count(), std::max(1, (winWidth + winHeight) / 2));
        keyboardPanTick = now;
        if (readingEnabled()) applyReaderPan({delta.x, delta.y});
        else {
            curPar.slideTarget = curPar.slideCur;
            panByKeyboard(static_cast<int>(delta.x), static_cast<int>(delta.y));
            curPar.slideCur = curPar.slideTarget;
        }
        smoothShift = false;
    }

    bool dispatchConfiguredShortcut(WPARAM keyValue) {
        const uint32_t modifiers = currentShortcutModifiers();
        const auto* storage = GlobalVar::settingParameter.reserve;
        std::optional<ShortcutConfig::Action> matched;
        for (uint32_t index = 0;
            index < static_cast<uint32_t>(ShortcutConfig::Action::Count); ++index) {
            const auto action = static_cast<ShortcutConfig::Action>(index);
            if (ShortcutConfig::matches(
                ShortcutConfig::getBinding(storage, action),
                static_cast<uint32_t>(keyValue), modifiers)) {
                matched = action;
                break;
            }
        }
        if (!matched)
            return false;

        if (*matched < ShortcutConfig::Action::PanUp || *matched > ShortcutConfig::Action::PanRight) stopKeyboardPan();
        switch (*matched) {
        case ShortcutConfig::Action::OpenFile: {
            openImageFromDialog();
        } break;
        case ShortcutConfig::Action::ExportFrames: {
            auto& frames = curPar.imageAssetPtr->frames;
            if (frames.empty())
                break;
            if (IDYES == MessageBoxW(m_hWnd,
                std::format(L"{}{}", getUIStringW(5), frames.size()).c_str(),
                getUIStringW(6), MB_YESNO | MB_ICONQUESTION)) {
                ++activeExportTasks; // 在线程启动前计数，避免刚请求就退出时漏等
                std::thread saveThread([](std::wstring filePath,
                    std::shared_ptr<ImageAsset> imageAssetPtr) {
                        ExportTaskScope exportScope;
                        auto& sourceFrames = imageAssetPtr->frames;
                        auto dotIdx = filePath.find_last_of(L".");
                        if (dotIdx == std::string::npos)
                            dotIdx = filePath.size();
                        for (int index = 0; index < sourceFrames.size(); ++index) {
                            std::vector<uchar> buffer;
                            if (cv::imencode(".png", sourceFrames[index], buffer)) {
                                std::ofstream file(std::format(L"{}_{:04d}.png",
                                    filePath.substr(0, dotIdx), index + 1), std::ios::binary);
                                if (file.is_open())
                                    file.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
                            }
                        }
                    }, imgFileList[curFileIdx], curPar.imageAssetPtr);
                saveThread.detach();
            }
            ctrlIsPressing = false;
        } break;
        case ShortcutConfig::Action::CopyImage: {
            cv::Mat source = (curPar.imageAssetPtr->format == ImageFormat::None ||
                curPar.imageAssetPtr->format == ImageFormat::Still) ?
                curPar.imageAssetPtr->primaryFrame :
                curPar.imageAssetPtr->frames[curPar.curFrameIdx];
            if(!psdDock.image().empty())source=psdDock.image();
            jarkUtils::copyImageToClipboard(source);
            ctrlIsPressing = false;
        } break;
        case ShortcutConfig::Action::PrintImage:
            operateQueue.push({ ActionENUM::printImage });
            ctrlIsPressing = false;
            break;
        case ShortcutConfig::Action::CloseViewer:
            operateQueue.push({ ActionENUM::requestExit });
            ctrlIsPressing = false;
            break;
        case ShortcutConfig::Action::PreviousFrame:
            seekAnimationFrame(curPar.curFrameIdx - 1);
            break;
        case ShortcutConfig::Action::ToggleAnimation:
            if (curPar.imageAssetPtr->format == ImageFormat::Animated) {
                toggleAnimationPause();
                operateQueue.push({ ActionENUM::refresh });
            }
            break;
        case ShortcutConfig::Action::NextFrame:
            seekAnimationFrame(curPar.curFrameIdx + 1);
            break;
        case ShortcutConfig::Action::CopyImageInfo:
            copyCurrentImageInfo();
            break;
        case ShortcutConfig::Action::ToggleFullscreen:
            if (presentationMode)
                exitPresentationMode();
            else
                toggleSystemFullscreen();
            break;
        case ShortcutConfig::Action::RotateLeft:
            operateQueue.push({ ActionENUM::rotateLeft });
            break;
        case ShortcutConfig::Action::RotateRight:
            operateQueue.push({ ActionENUM::rotateRight });
            break;
        case ShortcutConfig::Action::PanUp:
            beginKeyboardPan(keyValue, {0, -1});
            break;
        case ShortcutConfig::Action::PanDown:
            beginKeyboardPan(keyValue, {0, 1});
            break;
        case ShortcutConfig::Action::PanLeft:
            beginKeyboardPan(keyValue, {-1, 0});
            break;
        case ShortcutConfig::Action::PanRight:
            beginKeyboardPan(keyValue, {1, 0});
            break;
        case ShortcutConfig::Action::ZoomIn:
            beginHeldZoom(keyValue, 1);
            break;
        case ShortcutConfig::Action::ZoomOut:
            beginHeldZoom(keyValue, -1);
            break;
        case ShortcutConfig::Action::ZoomFit:
            // 派发 zoomFit 而不是 zoomFix：后者是「适合窗口 ←→ 100%」来回切，
            // 图片不在 100% 时按一下会跳到 100%，整张图反而被切掉，
            // 和工具栏上同名按钮的行为也对不上。
            operateQueue.push({ ActionENUM::zoomFit });
            break;
        case ShortcutConfig::Action::ZoomActual:
            operateQueue.push({ ActionENUM::zoomActual });
            break;
        case ShortcutConfig::Action::PreviousImage:
            operateQueue.push({ ActionENUM::preImg });
            break;
        case ShortcutConfig::Action::NextImage:
            operateQueue.push({ ActionENUM::nextImg });
            break;
        case ShortcutConfig::Action::FirstImage:
            operateQueue.push({ ActionENUM::firstImg });
            break;
        case ShortcutConfig::Action::LastImage:
            operateQueue.push({ ActionENUM::finalImg });
            break;
        case ShortcutConfig::Action::PlayPause:
            if (!replayOrTogglePause())
                operateQueue.push({ ActionENUM::nextImg });
            break;
        case ShortcutConfig::Action::ToggleImageInfo:
            operateQueue.push({ ActionENUM::toggleExif });
            break;
        case ShortcutConfig::Action::OpenSettings:
            ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 0 });
            break;
        case ShortcutConfig::Action::RenameImage:
            renameCurrentImage();
            break;
        case ShortcutConfig::Action::OpenShortcuts:
            ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 2 });
            break;
        case ShortcutConfig::Action::OpenAbout:
            ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 3 });
            break;
        case ShortcutConfig::Action::DeleteImage:
            operateQueue.push({ ActionENUM::deleteImg });
            break;
        case ShortcutConfig::Action::CloseImage:
            operateQueue.push({ ActionENUM::requestExit });
            break;
        case ShortcutConfig::Action::CopyToTarget:
            copyOrMoveToCurrentTarget(false);
            break;
        case ShortcutConfig::Action::MoveToTarget:
            copyOrMoveToCurrentTarget(true);
            break;
        case ShortcutConfig::Action::Count:
            return false;
        case ShortcutConfig::Action::ScreenPicker:
            openScreenPicker();
            break;
        case ShortcutConfig::Action::ColorPanel:
            openColorPanel();
            break;
        case ShortcutConfig::Action::ToggleReader:
            OnContextMenuCommand(WPARAM(ContextMenu::readerToggle));
            break;
        case ShortcutConfig::Action::CopyFile:
            OnContextMenuCommand(WPARAM(ContextMenu::copyImageFile));
            break;
        }
        return true;
    }

    bool isEnabledLegacyAlias(WPARAM keyValue) const {
        const auto* storage = GlobalVar::settingParameter.reserve;
        const auto stillDefault = [&](ShortcutConfig::Action action) {
            const auto index = ShortcutConfig::actionIndex(action);
            return ShortcutConfig::getBinding(storage, action) ==
                ShortcutConfig::DEFAULT_BINDINGS[index];
        };
        return (keyValue == VK_F11 && stillDefault(ShortcutConfig::Action::ToggleFullscreen)) ||
            (keyValue == VK_NUMPAD5 && stillDefault(ShortcutConfig::Action::ZoomFit)) ||
            (keyValue == VK_NUMPAD1 && stillDefault(ShortcutConfig::Action::ZoomActual)) ||
            (keyValue == VK_PRIOR && stillDefault(ShortcutConfig::Action::PreviousImage)) ||
            (keyValue == VK_NEXT && stillDefault(ShortcutConfig::Action::NextImage)) ||
            (keyValue == VK_TAB && stillDefault(ShortcutConfig::Action::ToggleImageInfo));
    }

    void OnKeyDown(WPARAM keyValue) override {
        if (keyValue == VK_ESCAPE) StartupTrace::mark("key.escape");
        stopKinetic();
        if(keyValue==VK_ESCAPE && psdDock.opened()) {
            psdDock.close();psdDock.layout(winWidth,winHeight,overlayDpi());
            operateQueue.push({ActionENUM::refresh});return;
        }
        const auto menuModifiers = currentShortcutModifiers();
        if (ContextMenuPolicy::isFixedMenuKey(static_cast<uint32_t>(keyValue),
            (menuModifiers & ShortcutConfig::MODIFIER_CONTROL) != 0,
            (menuModifiers & ShortcutConfig::MODIFIER_SHIFT) != 0,
            (menuModifiers & ShortcutConfig::MODIFIER_ALT) != 0)) {
            if (zoomTextEditing)
                commitZoomTextEdit();
            PostMessageW(m_hWnd, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(m_hWnd), -1);
            return;
        }
        if (zoomTextEditing) {
            if (keyValue == VK_RETURN) {
                commitZoomTextEdit();
                return;
            }
            if (keyValue == VK_ESCAPE) {
                cancelZoomTextEdit();
                return;
            }
            if (keyValue == VK_BACK) {
                if (zoomEditReplaceSelection) {
                    zoomEditText.clear();
                    zoomEditReplaceSelection = false;
                }
                else if (!zoomEditText.empty()) {
                    zoomEditText.pop_back();
                }
                operateQueue.push({ ActionENUM::refresh });
                return;
            }
            if (keyValue == VK_CONTROL) {
                ctrlIsPressing = true;
                return;
            }
            if (ctrlIsPressing && keyValue == 'A') {
                zoomEditReplaceSelection = true;
                operateQueue.push({ ActionENUM::refresh });
                return;
            }

            char digit = '\0';
            if (keyValue >= '0' && keyValue <= '9')
                digit = static_cast<char>(keyValue);
            else if (keyValue >= VK_NUMPAD0 && keyValue <= VK_NUMPAD9)
                digit = static_cast<char>('0' + keyValue - VK_NUMPAD0);
            if (digit != '\0') {
                if (ZoomEditPolicy::appendDigit(
                    zoomEditText, digit, zoomEditReplaceSelection)) {
                    zoomEditReplaceSelection = false;
                    operateQueue.push({ ActionENUM::refresh });
                }
                return;
            }

            // While the inline field owns keyboard focus, do not let unrelated
            // viewer shortcuts rotate, browse, or close the current image.
            return;
        }

        if (keyValue == VK_CONTROL) {
            ctrlIsPressing = true;
            return;
        }
        // 快捷键先于 Esc 的默认行为：Esc 默认绑在「关闭图片」上，把它清空或改派给
        // 别的动作后，Esc 才退回原来的退出沉浸预览 / 退出全屏 / 还原窗口。
        if (dispatchConfiguredShortcut(keyValue))
            return;
        if (keyValue == VK_ESCAPE) {
            handleEscapeKey();
            return;
        }
        // Retain familiar secondary aliases while their primary action remains
        // at its default. Customizing that action removes the aliases as well.
        if (!isEnabledLegacyAlias(keyValue))
            return;

        if (ctrlIsPressing) {
            switch (keyValue)
            {
            case 'O': { // Ctrl + O  打开图片
                openImageFromDialog();
            }break;

            case 'S': { // Ctrl + S  动图或实况图视频 批量保存每一帧到png图片
                auto& frames = curPar.imageAssetPtr->frames;
                if (frames.empty())
                    break;

                if (IDYES == MessageBoxW(
                    m_hWnd,
                    std::format(L"{}{}", getUIStringW(5), frames.size()).c_str(),
                    getUIStringW(6),
                    MB_YESNO | MB_ICONQUESTION
                )) {
                    ++activeExportTasks; // 在线程启动前计数，避免刚请求就退出时漏等
                    std::thread saveThread([](std::wstring filePath, std::shared_ptr<ImageAsset> imageAssetPtr) {
                        ExportTaskScope exportScope;
                        auto& frames = imageAssetPtr->frames;
                        auto dotIdx = filePath.find_last_of(L".");
                        if (dotIdx == string::npos)
                            dotIdx = filePath.size();

                        for (int i = 0; i < frames.size(); i++) {
                            std::vector<uchar> buffer;
                            if (cv::imencode(".png", frames[i], buffer)) {
                                std::ofstream file(std::format(L"{}_{:04d}.png", filePath.substr(0, dotIdx), i + 1), std::ios::binary);
                                if (file.is_open()) {
                                    file.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
                                    file.close();
                                }
                            }
                        }
                        }, imgFileList[curFileIdx], curPar.imageAssetPtr);

                    saveThread.detach();
                }
                ctrlIsPressing = false; // 上面弹出窗口导致收不到CTRL键释放的消息
            }break;

            case 'C': { // Ctrl + C  复制到剪贴板
                cv::Mat srcImg;
                if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                    srcImg = curPar.imageAssetPtr->primaryFrame;
                else
                    srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

                if(!psdDock.image().empty())srcImg=psdDock.image();
                jarkUtils::copyImageToClipboard(srcImg);
                ctrlIsPressing = false;
            }break;

            case 'P': { // Ctrl + P 打印
                operateQueue.push({ ActionENUM::printImage });
                ctrlIsPressing = false;
            }break;

            case 'W': { // Ctrl + W 退出
                operateQueue.push({ ActionENUM::requestExit });
                ctrlIsPressing = false;
            }break;
            }
        }
        else {
            switch (keyValue)
            {

            case 'J': { // 上一帧
                if (curPar.imageAssetPtr->format == ImageFormat::Animated && curPar.isAnimationPause) {
                    curPar.curFrameIdx--;
                    if (curPar.curFrameIdx < 0)
                        curPar.curFrameIdx = curPar.curFrameIdxMax;
                    operateQueue.push({ ActionENUM::refresh });
                }
            }break;

            case 'K': { // 动图 暂停/继续
                if (curPar.imageAssetPtr->format == ImageFormat::Animated) {
                    toggleAnimationPause();
                    operateQueue.push({ ActionENUM::refresh });
                }
            }break;

            case 'L': { // 下一帧
                if (curPar.imageAssetPtr->format == ImageFormat::Animated && curPar.isAnimationPause) {
                    curPar.curFrameIdx++;
                    if (curPar.curFrameIdx > curPar.curFrameIdxMax)
                        curPar.curFrameIdx = 0;
                    operateQueue.push({ ActionENUM::refresh });
                }
            }break;

            case VK_CONTROL: {
                ctrlIsPressing = true;
            }break;

            case 'C': { // 复制图像信息到剪贴板
                copyCurrentImageInfo();
            }break;

            case 'F':
            case VK_F11: {
                if (presentationMode)
                    exitPresentationMode();
                else
                    toggleSystemFullscreen();
            }break;

            case 'Q': {
                operateQueue.push({ ActionENUM::rotateLeft });
            }break;

            case 'E': {
                operateQueue.push({ ActionENUM::rotateRight });
            }break;

            case 'W': {
                panByKeyboard(0, -std::max(1, (winHeight + winWidth) / 16));
            }break;

            case 'S': {
                panByKeyboard(0, std::max(1, (winHeight + winWidth) / 16));
            }break;

            case 'A': {
                panByKeyboard(-std::max(1, (winHeight + winWidth) / 16), 0);
            }break;

            case 'D': {
                panByKeyboard(std::max(1, (winHeight + winWidth) / 16), 0);
            }break;

            case VK_UP: {
                operateQueue.push({ ActionENUM::zoomIn });
            }break;

            case VK_DOWN: {
                operateQueue.push({ ActionENUM::zoomOut });
            }break;

            case '5':
            case VK_NUMPAD5: {
                operateQueue.push({ ActionENUM::zoomFit });
            }break;

            case VK_NUMPAD1: {
                operateQueue.push({ ActionENUM::zoomActual });
            }break;

            case VK_PRIOR:
            case VK_LEFT: {
                operateQueue.push({ ActionENUM::preImg });
            }break;

            case VK_NEXT:
            case VK_RIGHT: {
                operateQueue.push({ ActionENUM::nextImg });
            }break;

            case VK_HOME: {
                operateQueue.push({ ActionENUM::firstImg });
            }break;

            case VK_END: {
                operateQueue.push({ ActionENUM::finalImg });
            }break;

            case VK_SPACE: {
                if (!replayOrTogglePause())
                    operateQueue.push({ ActionENUM::nextImg });
            }break;

            case VK_TAB:
            case 'I': {
                operateQueue.push({ ActionENUM::toggleExif });
            }break;

            case VK_F1: {
                ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 0 });
            }break;

            case VK_F2: {
                renameCurrentImage();
            }break;

            case VK_F3: {
                ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 2 });
            }break;

            case VK_F4: {
                ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 3 });
            }break;

            case VK_DELETE: { //DELETE
                operateQueue.push({ ActionENUM::deleteImg });
            }

            default: {
                JARK_LOG("{} KeyValue: 0x{:04x}", __FUNCTION__, (uint64_t)keyValue);
            }break;
            }
        }
    }

    void OnKeyUp(WPARAM keyValue) override {
        endKeyboardPan(keyValue);
        if (keyValue == heldZoomKey) {
            heldZoomKey = 0;
            curPar.selectZoomTarget(curPar.zoomTarget);
        }
        switch (keyValue)
        {
        case VK_CONTROL: {
            ctrlIsPressing = false;
        }break;

        default: {
            JARK_LOG("{} KeyValue: 0x{:04x}", __FUNCTION__, (uint64_t)keyValue);
        }break;
        }
    }

    void OnDropFiles(WPARAM wParam) override {
        wstring path;
        HDROP hDrop = (HDROP)wParam;
        UINT fileCount = DragQueryFileW(hDrop, 0xFFFFFFFF, NULL, 0);

        if (0 < fileCount) { // 拖入多文件时，只接受第一个
            wchar_t filePath[4096] = {};
            DragQueryFileW(hDrop, 0, filePath, 4096);
            path = filePath;
        }
        DragFinish(hDrop);

        if (!path.empty()) {
            initOpenFile(path);
            operateQueue.push({ ActionENUM::refresh });
        }
    }

    void OnContextMenuClosed() override {
        stopKeyboardPan();
        stopKinetic();
        // 原生菜单的消息循环会消耗 Ctrl 松开消息；同步真实状态，避免后续快捷键卡住。
        ctrlIsPressing = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        rightClickMenuRequested = false;
        heldZoomKey = 0;
    }

    void OnCaptureLost() override {
        psdDock.release();psdDock.move(-1,-1);
        savePromptPress.cancel();
        rightZoom.cancel();
        dockResizing=false;dockPress=false;
        stopKeyboardPan();
        stopKinetic();
        mouseIsPressing = false;
        frameDragging = false; panGesture.reset();
        endWindowDrag();
    }

    void OnFocusLost() override {
        psdDock.release();psdDock.move(-1,-1);
        savePromptPress.cancel();
        rightZoom.cancel();
        dockResizing=false;dockPress=false;
        stopKeyboardPan();
        stopKinetic();
        heldZoomKey = 0;
        ctrlIsPressing = false;
        frameDragging = false;
        mouseIsPressing = false;
        panGesture.reset();
        lastClickDragged = true;
        endWindowDrag();
        if (GetCapture() == m_hWnd) ReleaseCapture();
    }

    // 在沉浸显示或全屏里关闭时，保存进入前的普通窗口，而不是撑满显示器的那个矩形。
    bool framedPlacementForSave(WINDOWPLACEMENT& placement) const override {
        if (jarkUtils::FullScreenRestorePlacement(m_hWnd, placement)) return true;
        if (presentationMode && presentationPlacementValid) {
            placement = presentationWindowedPlacement;
            return true;
        }
        return false;
    }

    void OnDestroy() override {
        stopKeyboardPan();
        stopKinetic();
        if (hasCurrentImagePath() && !displayedImagePath.empty() && !curPar.imageAssetPtr->isLoading &&
            GlobalVar::settingParameter.reserve[ViewingOptions::SCALE] == 2) {
            rememberedImageZoom[displayedImagePath] = static_cast<int64_t>(std::llround(
                curPar.zoomTarget / (curPar.previewToSource > 0 ? curPar.previewToSource : 1.0)));
            for (const auto& [path, zoom] : rememberedImageZoom)
                readingConfig.setZoom(jarkUtils::wstringToUtf8(path), zoom);
            if (!readingConfig.save())
                showToast(trW(L"未能保存图片缩放记录", L"Could not save image zooms", L"未能儲存圖片縮放紀錄"));
        }
        D3D11App::OnDestroy();
    }

    bool presentationCloseVisible() const {
        const bool caption=(GetWindowLongPtrW(m_hWnd,GWL_STYLE)&WS_CAPTION)!=0;
        return OverlayLayout::shouldDrawPresentationClose(presentationMode,caption,true);
    }

    // 生产CPU绘制离屏回归：不建窗口、不读取桌面，也不保存输入文件。
    static bool transformRenderSelfTest(const std::wstring& file,const std::filesystem::path& directory){
        std::filesystem::create_directories(directory);std::ofstream log(directory/"render.txt");
        HuabangImageViewerApp app;auto asset=app.imgDB.decodeForExport(file);
        if(asset.primaryFrame.empty()||app.imgDB.isErrorTipsFrame(asset.primaryFrame))return false;
        const auto& pixels=asset.primaryFrame;
        app.curPar.imageAssetPtr=std::make_shared<ImageAsset>();app.curPar.imageAssetPtr->primaryFrame=pixels;
        GlobalVar::settingParameter.backgroundMode=uint32_t(BackgroundMode::White);
        GlobalVar::settingParameter.reserve[ViewingOptions::QUALITY]=uint32_t(ViewingOptions::Quality::High);
        int passed=0,failed=0;
        for(int percent:{17,50,100}){
            app.curPar.zoomCur=app.curPar.zoomTarget=int64_t(std::llround(CurImageParameter::ZOOM_BASE*percent/100.));app.curPar.slideCur=app.curPar.slideTarget=Cood{0,0};
            app.curPar.rotation=0;app.curPar.flipHorizontal=app.curPar.flipVertical=false;
            const int w=std::max(1,int(std::lround(double(pixels.cols)*app.curPar.zoomCur/CurImageParameter::ZOOM_BASE))),h=std::max(1,int(std::lround(double(pixels.rows)*app.curPar.zoomCur/CurImageParameter::ZOOM_BASE)));
            cv::Mat baseline(h,w,CV_8UC4);app.drawCanvas(pixels,baseline);
            for(int r=0;r<4;++r)for(bool horizontal:{false,true})for(bool vertical:{false,true}){
                app.curPar.rotation=r;app.curPar.flipHorizontal=horizontal;app.curPar.flipVertical=vertical;
                const auto expected=ImageExport::transform(baseline,r,horizontal,vertical);cv::Mat actual(expected.size(),CV_8UC4);app.drawCanvas(pixels,actual);
                cv::Mat difference;cv::absdiff(actual,expected,difference);double maximum=0;cv::minMaxLoc(difference.reshape(1),nullptr,&maximum);
                const bool okay=maximum==0;okay?++passed:++failed;
                log<<(okay?"PASS ":"FAIL ")<<"percent="<<percent<<" rotation="<<r<<" h="<<horizontal<<" v="<<vertical<<" max="<<maximum<<"\n";
                if(!okay&&failed==1){cv::imwrite((directory/"actual.png").string(),actual);cv::imwrite((directory/"expected.png").string(),expected);}
            }
        }
        OperateQueue queue;for(int i=0;i<1000;++i)queue.push({ActionENUM::refresh});queue.push({ActionENUM::nextImg});queue.push({ActionENUM::refresh});
        const bool queueOkay=queue.get().action==ActionENUM::refresh&&queue.get().action==ActionENUM::nextImg&&queue.get().action==ActionENUM::refresh&&queue.get().action==ActionENUM::none;
        if(!queueOkay)++failed;log<<(queueOkay?"PASS ":"FAIL ")<<"refresh coalescing preserves action order\n";
        const bool printOkay=Printer::offscreenPreviewTest();if(!printOkay)++failed;log<<(printOkay?"PASS ":"FAIL ")<<"print percentages stay outside preview\n";
        const bool printOptionsOkay=Printer::offscreenOptionsTest();if(!printOptionsOkay)++failed;log<<(printOptionsOkay?"PASS ":"FAIL ")<<"print rotation, paper orientation, fill and custom size reach the preview\n";
        for(bool dark:{false,true})for(uint32_t level=0;level<4;++level){
            cv::Mat canvas(100,120,CV_8UC4,cv::Scalar(80,100,120,255));
            const uint32_t background=ViewerOptions::withPanelAlpha(dark?ImageInfoPresentation::DARK_PANEL_BACKGROUND:ImageInfoPresentation::LIGHT_PANEL_BACKGROUND,static_cast<ViewerOptions::InfoPanelOpacity>(level));
            ImageInfoPalette palette{background,dark?ImageInfoPresentation::DARK_PANEL_BORDER:ImageInfoPresentation::LIGHT_PANEL_BORDER};
            drawInfoPanelBackdrop(canvas,{10,10,100,80},8,palette);
            cv::Mat expected(1,1,CV_8UC4,cv::Scalar(80,100,120,255)),overlay(1,1,CV_8UC4,jarkUtils::to_cv_scalar(background));jarkUtils::overlayImg(expected,overlay,0,0);
            const bool okay=cv::norm(canvas(cv::Rect(60,50,1,1)),expected,cv::NORM_INF)<=1;
            if(!okay)++failed;log<<(okay?"PASS ":"FAIL ")<<"info opacity dark="<<dark<<" level="<<level<<"\n";
        }
        // 同一图片预览转真图、实况帧切换不得受“下次打开的记忆规则”影响。
        app.imgFileList={file};app.curFileIdx=0;app.winWidth=800;app.winHeight=600;
        GlobalVar::settingParameter.reserve[ViewingOptions::READING]=0;
        app.rotationStore.setTransform(file,{1,true,true});
        for(uint32_t mode=0;mode<3;++mode){
            GlobalVar::settingParameter.reserve[ViewingOptions::TRANSFORM_MEMORY]=mode;
            app.curPar.rotation=3;app.curPar.flipHorizontal=true;app.curPar.flipVertical=false;
            app.initCurrentImageParameters(true);
            const bool retained=app.curPar.rotation==3&&app.curPar.flipHorizontal&&!app.curPar.flipVertical;
            app.initCurrentImageParameters();
            const bool restored=app.curPar.rotation==(mode?1:0)&&app.curPar.flipHorizontal==(mode==2)&&app.curPar.flipVertical==(mode==2);
            if(!retained||!restored)++failed;
            log<<(retained&&restored?"PASS ":"FAIL ")<<"same-image transform and reopen policy mode="<<mode<<"\n";
        }
        log<<"passed="<<passed<<" failed="<<failed<<"\n";return failed==0&&passed==48;
    }

    void saveCurrentImageCopy() {
        if(psdDock.opened() && psdDock.busy()) {
            showToast(trW(L"请等待图层预览完成后再保存副本",L"Wait for the layer preview before saving",L"請等待圖層預覽完成後再儲存副本"));return;
        }
        if (!requireCurrentPixels() || !hasCurrentImagePath()) return;
        if (exportTask.valid()) {
            showToast(trW(L"正在保存上一份副本",L"A copy is still being saved",L"正在儲存上一份副本")); return;
        }
        const std::wstring source=imgFileList[curFileIdx];
        std::wstring name=(std::filesystem::path(source).stem().wstring()+L"-copy.png");
        std::vector<wchar_t> buffer(32768);
        std::copy_n(name.c_str(), std::min(name.size(),buffer.size()-1), buffer.data());
        const std::wstring directory=std::filesystem::path(source).parent_path().wstring();
        OPENFILENAMEW dialog{sizeof(dialog)}; dialog.hwndOwner=m_hWnd;
        dialog.lpstrFile=buffer.data();dialog.nMaxFile=static_cast<DWORD>(buffer.size());
        dialog.lpstrFilter=L"PNG (*.png)\0*.png\0JPEG (*.jpg)\0*.jpg;*.jpeg\0\0";
        dialog.nFilterIndex=1;dialog.lpstrDefExt=L"png";dialog.lpstrInitialDir=directory.c_str();
        dialog.lpstrTitle=trW(L"保存副本（8 位 sRGB，不覆盖已有文件）",L"Save copy (8-bit sRGB; existing files are protected)",L"儲存副本（8 位 sRGB，不覆蓋既有檔案）");
        dialog.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
        if(!GetSaveFileNameW(&dialog))return;
        std::filesystem::path target(buffer.data());
        auto extension=target.extension().wstring();
        for(auto& c:extension)c=static_cast<wchar_t>(towlower(c));
        const bool jpeg=extension==L".jpg"||extension==L".jpeg";
        if(extension!=L".png"&&!jpeg) {
            showToast(trW(L"请选择 PNG 或 JPEG 文件名",L"Choose a PNG or JPEG filename",L"請選擇 PNG 或 JPEG 檔名"));return;
        }
        const int rotation=curPar.rotation, frame=curPar.curFrameIdx;
        const bool horizontal=curPar.flipHorizontal, vertical=curPar.flipVertical;
        const auto dockImage=psdDock.exportImage();
        showToast(trW(L"正在生成副本，原文件不会改动",L"Saving a copy; the source stays unchanged",L"正在產生副本，原檔案不會改動"));
        try {
            exportReplacing=false;
            exportSource=source;exportRotation=rotation;exportHorizontal=horizontal;exportVertical=vertical;
            exportTask=std::async(std::launch::async,[source,target,rotation,frame,horizontal,vertical,jpeg,dockImage] {
                const bool saved=dockImage.empty()?ImageExportJob::save(source,target,rotation,horizontal,vertical,jpeg,frame):
                    ImageExport::saveNew(target,ImageExport::transform(dockImage,rotation,horizontal,vertical),jpeg);
                return std::pair{saved,target.filename().wstring()};
            });
        }catch(...) {showToast(trW(L"无法启动副本保存任务",L"Cannot start the save task",L"無法啟動副本儲存工作"));}
    }

    bool savePromptVisible()const{return transformHintPending&&hasCurrentImagePath()&&!exportTask.valid()&&GlobalVar::settingParameter.reserve[ViewerOptions::TRANSFORM_SAVE_HINT];}
    TransformSavePrompt::Layout savePromptLayout()const{
        const auto logical=curPar.rotation%2?std::pair{curPar.height,curPar.width}:std::pair{curPar.width,curPar.height};
        const int w=int(std::min<int64_t>(INT_MAX/4,int64_t(logical.first)*curPar.zoomCur/curPar.ZOOM_BASE));
        const int h=int(std::min<int64_t>(INT_MAX/4,int64_t(logical.second)*curPar.zoomCur/curPar.ZOOM_BASE));
        return TransformSavePrompt::layout(imageViewportWidth(),winHeight,overlayDpi(),
            {imageViewportWidth()/2+curPar.slideCur.x-w/2,winHeight/2+curPar.slideCur.y-h/2,w,h});
    }
    void saveCurrentOriginal(){
        if(!requireCurrentPixels()||!hasCurrentImagePath()||exportTask.valid())return;
        const auto source=imgFileList[curFileIdx];
        if(!ImageExportJob::canReplace(source)||curPar.imageAssetPtr->format!=ImageFormat::Still||!psdDock.image().empty()){
            showToast(trW(L"此格式/图层预览请保存到副本，不覆盖原文件",L"Save this format/layer preview as a copy",L"此格式/圖層預覽請儲存副本，不覆蓋原檔"));return;
        }
        auto ext=std::filesystem::path(source).extension().wstring();for(auto& c:ext)c=wchar_t(towlower(c));
        if(ext!=L".png"&&MessageBoxW(m_hWnd,trW(L"JPEG会重新编码，可能影响画质。原图将保留为同目录备份，是否继续？",L"JPEG will be re-encoded. An original backup will be kept. Continue?",L"JPEG會重新編碼，可能影響畫質。原圖將保留同目錄備份，是否繼續？"),trW(L"保存到原图",L"Save original",L"儲存原圖"),MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return;
        const int rotation=curPar.rotation;const bool h=curPar.flipHorizontal,v=curPar.flipVertical;
        try{exportReplacing=true;replacingSource=exportSource=source;exportRotation=rotation;exportHorizontal=h;exportVertical=v;exportTask=std::async(std::launch::async,[source,rotation,h,v]{
            const auto result=ImageExportJob::saveOriginal(source,rotation,h,v);
            return std::pair{result.saved,result.saved?result.backup.wstring():result.backup.wstring()+L" | "+result.recovery.wstring()+L" ("+std::to_wstring(result.error)+L")"};
        });}catch(...){exportReplacing=false;showToast(trW(L"无法启动保存任务，原图未改动",L"Cannot start save; original unchanged",L"無法啟動儲存工作，原圖未改動"));}
    }
    void drawTransformSavePrompt(cv::Mat& canvas){
        if(!savePromptVisible())return;const auto layout=savePromptLayout();const bool dark=GlobalVar::isCurrentUIDarkMode;
        const auto rect=[](const auto& r){return cv::Rect(r.x,r.y,r.width,r.height);};const auto bounds=cv::Rect(0,0,canvas.cols,canvas.rows);
        auto panel=rect(layout.panel)&bounds;if(panel.empty())return;
        cv::rectangle(canvas,panel,jarkUtils::to_cv_scalar(dark?0xFF323232u:0xFFF4F6F8u),cv::FILLED);
        const auto fg=dark?0xFFEEEEEEu:0xFF202020u;const int old=textDrawer.getSize();textDrawer.setSize(std::max(1,MulDiv(12,overlayDpi(),96)));
        textDrawer.putAlignCenter(canvas,rect(layout.label)&bounds,tr("是否保存操作结果？","Save transformation result?","是否儲存操作結果？"),fg);
        const char* labels[]{tr("保存到原图","Save original","儲存原圖"),tr("保存到副本","Save a copy","儲存副本"),tr("否","No","否")};
        for(int i=0;i<3;++i){auto r=rect(layout.buttons[i])&bounds;if(r.empty())continue;
            const bool hovered=layout.buttons[i].contains(mousePos.x,mousePos.y),pressed=hovered&&savePromptPress.button()==i;
            const auto color=ControlFeedback::background(dark,i==1,hovered,pressed,false);const uint32_t bg=0xFF000000u|(GetRValue(color)<<16)|(GetGValue(color)<<8)|GetBValue(color);
            cv::rectangle(canvas,r,jarkUtils::to_cv_scalar(bg),cv::FILLED);cv::rectangle(canvas,r,jarkUtils::to_cv_scalar(hovered?(dark?0xFF86CAFFu:0xFF005FAFu):(dark?0xFF707070u:0xFFB0B0B0u)),1);textDrawer.putAlignCenter(canvas,r,labels[i],fg);}textDrawer.setSize(old);
    }

    void OnContextMenuCommand(WPARAM wParam) override {
        stopKinetic();
        const int commandId = static_cast<int>(LOWORD(wParam));
        if(commandId>=int(ContextMenu::slideshowIntervalFirst)&&commandId<=int(ContextMenu::slideshowIntervalLast)){
            GlobalVar::settingParameter.pptTimeout=SlideshowPolicy::INTERVAL_SECONDS[commandId-int(ContextMenu::slideshowIntervalFirst)];
            if(slideshowPlaying)scheduleSlideshowNext();operateQueue.push({ActionENUM::refresh});return;
        }
        if (commandId >= static_cast<int>(ContextMenu::readerToggle) && commandId <= static_cast<int>(ContextMenu::readerNext)) {
            auto* options = GlobalVar::settingParameter.reserve;
            const auto command = static_cast<ContextMenu>(commandId);
            if (command == ContextMenu::readerPlaceLeft || command == ContextMenu::readerPlaceRight) {
                if (readingEnabled() && readerDouble()) placeReaderPage(command == ContextMenu::readerPlaceRight);
                return;
            }
            if (command == ContextMenu::readerPrevious || command == ContextMenu::readerNext) {
                if (readingEnabled()) {
                    prepareReader();
                    const int page = readerNeighbor(curFileIdx, command == ContextMenu::readerPrevious ? -1 : 1);
                    if (page == curFileIdx) showBrowseBoundary(command == ContextMenu::readerNext);
                    else { switchToImage(page, page); operateQueue.push({ActionENUM::refresh}); }
                }
                return;
            }
            if (command == ContextMenu::readerToggle) {
                options[ViewingOptions::READING] ^= 1;
                if (readingEnabled() && psdDock.opened()) {psdDock.close();psdDock.layout(winWidth,winHeight,overlayDpi());}
                stopKeyboardPan();stopKinetic();
            }
            if (command == ContextMenu::readerVertical) options[ViewingOptions::AXIS] = 0;
            if (command == ContextMenu::readerHorizontal) options[ViewingOptions::AXIS] = 1;
            if (command == ContextMenu::readerSingle) options[ViewingOptions::DOUBLE_PAGE] = 0;
            if (command == ContextMenu::readerDouble) options[ViewingOptions::DOUBLE_PAGE] = 1;
            readerAnchor = curFileIdx; readerDirty = true; readerTiles.clear(); readerCross = 0;
            readerEnlargement = 1; readerEnlargedGroup = -1;
            applyViewingScale(true);
            operateQueue.push({ActionENUM::refresh});
            return;
        }
        const int firstEditorCommand = static_cast<int>(ContextMenu::editImageFirst);
        const int lastEditorCommand = static_cast<int>(ContextMenu::editImageLast);
        if (commandId >= firstEditorCommand && commandId <= lastEditorCommand) {
            const std::size_t index = static_cast<std::size_t>(
                commandId - firstEditorCommand);
            if (index < GlobalVar::externalEditors.size())
                launchCurrentImageInExternalEditor(GlobalVar::externalEditors[index]);
            return;
        }

        // 「复制到 / 移动到」子菜单里每个已记住的目标各占一个命令号，
        // 和外部编辑器一样是一段连续区间，switch 接不住，要单独拦一次。
        // 选中的目标同时成为当前目标，快捷键下次直接用它。
        const auto runOnTargetRange = [&](ContextMenu first, ContextMenu last, bool move) {
            const int begin = static_cast<int>(first);
            if (commandId < begin || commandId > static_cast<int>(last))
                return false;
            const std::size_t index = static_cast<std::size_t>(commandId - begin);
            if (index >= GlobalVar::fileTargets.targets.size())
                return true;
            FileTargetConfig::setActive(GlobalVar::fileTargets, index,
                move ? FileTargetConfig::Operation::Move : FileTargetConfig::Operation::Copy);
            saveFileTargets();
            copyOrMoveCurrentImage(GlobalVar::fileTargets.targets[index], move);
            return true;
        };
        if (runOnTargetRange(ContextMenu::copyToTargetFirst, ContextMenu::copyToTargetLast, false))
            return;
        if (runOnTargetRange(ContextMenu::moveToTargetFirst, ContextMenu::moveToTargetLast, true))
            return;

        switch ((ContextMenu)wParam) {
        case ContextMenu::saveImageCopy: saveCurrentImageCopy(); break;
        case ContextMenu::saveImageOriginal: saveCurrentOriginal(); break;
        case ContextMenu::invertDisplay:
            if (CanInvertDisplay()) { invertDisplay = !invertDisplay; operateQueue.push({ ActionENUM::refresh }); }
            break;
        case ContextMenu::screenColorPicker: openScreenPicker(); break;
        case ContextMenu::colorEditor: openColorPanel(); break;
        case ContextMenu::psdLayers:
            if(CanBrowseLayers()) {
                if(readingEnabled()) {
                    showToast(trW(L"请先退出连续阅读，再打开图层面板",L"Leave continuous reading before opening layers",L"請先離開連續閱讀，再開啟圖層面板"));
                    break;
                }
                showExif=false;
                psdDock.open(imgFileList[curFileIdx]);psdDock.layout(winWidth,winHeight,overlayDpi());
                if(!curPar.viewingTemporaryZoom) {
                    curPar.setZoom(curPar.fitWindowZoom(fitBox().width,fitBox().height));
                    curPar.slideCur=Cood{};curPar.slideTarget=Cood{};
                }
                operateQueue.push({ActionENUM::refresh});
            }
            break;
        case ContextMenu::openNewImage: {
            openImageFromDialog();
        }break;

        case ContextMenu::copyImageInfo: {
            copyCurrentImageInfo();
        }break;

        case ContextMenu::copyImagePath: {
            jarkUtils::copyToClipboard(imgFileList[curFileIdx]);
        }break;

        case ContextMenu::copyImageFile: {
            // 原图文件本身进剪贴板：粘贴到资源管理器是复制文件，粘贴到聊天 / 浏览器是发原图
            if (!hasCurrentImagePath()) break;
            if (ClipboardFile::copyFile(m_hWnd, imgFileList[curFileIdx]))
                showToast(trW(L"已复制文件，可直接粘贴原图", L"File copied: paste to send the original", L"已複製檔案，可直接貼上原圖"));
            else
                showToast(trW(L"复制文件失败：剪贴板被占用或文件已不存在", L"Could not copy the file: clipboard busy or file missing",
                    L"複製檔案失敗：剪貼簿被佔用或檔案已不存在"));
        }break;

        case ContextMenu::copyImageData: {
            cv::Mat srcImg;
            if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                srcImg = curPar.imageAssetPtr->primaryFrame;
            else
                srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];
            if(!psdDock.image().empty())srcImg=psdDock.image();
            jarkUtils::copyImageToClipboard(srcImg);
        }break;

        case ContextMenu::toggleExifDisplay: {
            operateQueue.push({ ActionENUM::toggleExif });
        }break;

        case ContextMenu::openContainerFloder: {
            jarkUtils::openFileLocation(imgFileList[curFileIdx]);
        }break;

        case ContextMenu::editImageChoose: {
            chooseExternalEditorAndOpenCurrentImage();
        }break;

        case ContextMenu::copyToTargetChoose: {
            chooseTargetAndRun(false);
        }break;

        case ContextMenu::moveToTargetChoose: {
            chooseTargetAndRun(true);
        }break;

        case ContextMenu::renameImage: {
            renameCurrentImage();
        }break;

        case ContextMenu::deleteImage: {
            operateQueue.push({ ActionENUM::deleteImg });
        }break;

        case ContextMenu::openFileProperties: {
            jarkUtils::openFileProperties(imgFileList[curFileIdx]);
        }break;

        case ContextMenu::printImage: {
            operateQueue.push({ ActionENUM::printImage });
        }break;

        case ContextMenu::toggleFullScreen: {
            if (presentationMode)
                exitPresentationMode();
            else
                toggleSystemFullscreen();
        }break;

        case ContextMenu::openSetting: {
            ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 0 });
        }break;

        case ContextMenu::openHelp: {
            ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 2 });
        }break;

        case ContextMenu::aboutSoftware: {
            ++probeSettingRequests; operateQueue.push({ ActionENUM::setting, 3 });
        }break;

        case ContextMenu::exitSoftware: {
            operateQueue.push({ ActionENUM::requestExit, 1 });
        }break;

        case ContextMenu::backgroundTransparent: {
            setBackgroundMode(BackgroundMode::Transparent);
        }break;

        case ContextMenu::backgroundWhite: {
            setBackgroundMode(BackgroundMode::White);
        }break;

        case ContextMenu::backgroundBlack: {
            setBackgroundMode(BackgroundMode::Black);
        }break;

        case ContextMenu::backgroundFrostedGlass: {
            setBackgroundMode(BackgroundMode::FrostedGlass);
        }break;

        case ContextMenu::backgroundCheckerAutomatic:
        case ContextMenu::backgroundCheckerLight:
        case ContextMenu::backgroundCheckerDark:
            GlobalVar::settingParameter.reserve[BackgroundOptions::TONE] =
                static_cast<uint32_t>(wParam) - static_cast<uint32_t>(ContextMenu::backgroundCheckerAutomatic);
            setBackgroundMode(BackgroundMode::Checkerboard);
            break;

        default:
            break;
        }
    }

    BackgroundMode currentBackgroundMode() const {
        return BackgroundRenderer::normalizeMode(GlobalVar::settingParameter.backgroundMode);
    }

    void setBackgroundMode(BackgroundMode mode) {
        GlobalVar::settingParameter.backgroundMode = static_cast<uint32_t>(mode);
        ApplyWindowBackgroundMode();
        if (mode == BackgroundMode::FrostedGlass && !IsFrostedGlassActive())
            showToast(trW(L"系统未能启用背景模糊，已回退到实色背景", L"Background blur unavailable; using a solid background",
                L"系統未能啟用背景模糊，已回退到實色背景"));
        if (mode == BackgroundMode::Transparent && !IsCompositionAlphaActive())
            showToast(trW(L"当前图形环境不支持透明背景", L"Transparent background unavailable in this graphics environment",
                L"目前圖形環境不支援透明背景"));
        operateQueue.push({ ActionENUM::refresh });
    }

    // 两侧翻页箭头默认关闭，只有设置里打开后才参与命中和绘制。
    bool edgeArrowsEnabled() const {
        return ViewerOptions::edgeArrowsEnabled(GlobalVar::settingParameter.reserve) &&
            imgFileList.size() > 1;
    }

    // 图片在窗口里是否还有可平移的余量。缩放后的图片没有任何一边超出窗口时，拖拽只是
    // 把图片推到一边，没有实际意义。
    bool imageHasPanRoom() const {
        const bool upright = curPar.rotation == 0 || curPar.rotation == 2;
        const int srcW = upright ? curPar.width : curPar.height;
        const int srcH = upright ? curPar.height : curPar.width;
        if (srcW <= 0 || srcH <= 0 || curPar.ZOOM_BASE <= 0)
            return true;
        const int64_t shownW = static_cast<int64_t>(srcW) * curPar.zoomTarget / curPar.ZOOM_BASE;
        const int64_t shownH = static_cast<int64_t>(srcH) * curPar.zoomTarget / curPar.ZOOM_BASE;
        return shownW > winWidth || shownH > winHeight;
    }

    // 自己跟踪窗口拖动，不能用 SendMessage(WM_NCLBUTTONDOWN, HTCAPTION)。那会进入系统
    // 的模态拖拽循环，而本程序的 Run() 是 PeekMessage 轮询加 DrawScene 的自绘循环，
    // 模态循环期间它一次都不执行，画面直接冻住，看起来就是卡死。
    void beginWindowDrag() {
        mouseIsPressing = false;
        if (!GetCursorPos(&windowDragCursorStart) ||
            !GetWindowRect(m_hWnd, &windowDragWindowStart))
            return;
        windowDragActive = true;
        SetCapture(m_hWnd);
    }

    void updateWindowDrag() {
        POINT cursor{};
        if (!windowDragActive || !GetCursorPos(&cursor))
            return;
        SetWindowPos(m_hWnd, nullptr,
            windowDragWindowStart.left + (cursor.x - windowDragCursorStart.x),
            windowDragWindowStart.top + (cursor.y - windowDragCursorStart.y),
            0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void endWindowDrag() {
        if (!windowDragActive)
            return;
        windowDragActive = false;
        ReleaseCapture();
    }

    // 图片区域双击的动作可配置，默认沿用一直以来的切换全屏。
    void applyDoubleClickAction() {
        switch (ViewerOptions::doubleClickAction(GlobalVar::settingParameter.reserve)) {
        case ViewerOptions::DoubleClickAction::ToggleFullscreen:
            // 用户视角里的「全屏」就是打开图片时那个无边框沉浸预览。退出时等同于点击
            // 图片外背景，回到带边框的普通窗口；再双击必须原样回到沉浸预览，而不是把
            // 普通窗口切成系统全屏——那样背景会变成普通窗口的背景设置。
            if (jarkUtils::IsFullScreen(m_hWnd))
                toggleSystemFullscreen();
            else if (presentationMode)
                exitPresentationMode();
            else
                enterPresentationMode();
            break;
        case ViewerOptions::DoubleClickAction::NextImage:
            operateQueue.push({ ActionENUM::nextImg });
            break;
        case ViewerOptions::DoubleClickAction::ToggleMaximize:
            // 全屏和沉浸预览都没有“最大化”可言，这两种状态下双击一律理解为还原。
            // 注意不能走 OnMaximizeRequested()，那是进入沉浸预览而不是最大化窗口。
            if (jarkUtils::IsFullScreen(m_hWnd))
                toggleSystemFullscreen();
            else if (presentationMode)
                exitPresentationMode();
            else
                ShowWindow(m_hWnd, IsZoomed(m_hWnd) ? SW_RESTORE : SW_MAXIMIZE);
            break;
        case ViewerOptions::DoubleClickAction::None:
        case ViewerOptions::DoubleClickAction::Count:
            break;
        }
    }

    // 浮动工具栏、关闭按钮和缩放指示器都按窗口所在显示器的 DPI 布局，避免高分屏下
    // 只有物理像素大小、实际显示不到应有尺寸的一半。
    int overlayDpi() const {
        return m_hWnd ? static_cast<int>(GetDpiForWindow(m_hWnd)) : OverlayLayout::BASE_DPI;
    }

    uint32_t windowBackgroundPixel() const {
        // 旋转动画的图外边框与普通留白相同，固定透明灰，不采图片棋盘格。
        return BackgroundPolicy::windowCanvasPixel(
            currentBackgroundMode(), presentationMode,
            IsCompositionAlphaActive(), IsFrostedGlassActive(),
            0, 0, GlobalVar::currentTheme.BG,
            BackgroundOptions::tone(GlobalVar::settingParameter.reserve));
    }

    void fillCanvasBackground(cv::Mat& canvas) const {
        const BackgroundMode mode = currentBackgroundMode();
        const bool alphaSurfaceActive = IsCompositionAlphaActive();
        const bool frostedGlassActive = IsFrostedGlassActive();
        const uint32_t themeBackground = GlobalVar::currentTheme.BG;

        if (BackgroundPolicy::usesUniformWindowCanvas(mode, presentationMode)) {
            const uint32_t canvasPixel = BackgroundPolicy::windowCanvasPixel(
                mode, presentationMode, alphaSurfaceActive, frostedGlassActive,
                0, 0, themeBackground, BackgroundOptions::tone(GlobalVar::settingParameter.reserve));
            concurrency::parallel_for(0, canvas.rows, [&, canvasPixel](int y) {
                auto row = reinterpret_cast<uint32_t*>(canvas.ptr(y));
                std::fill(row, row + canvas.cols, canvasPixel);
            });
            return;
        }

        // 为其他未来的窗口留白策略保留通用路径；图片背景不在此处绘制。
        concurrency::parallel_for(0, canvas.rows, [&](int y) {
            auto row = reinterpret_cast<uint32_t*>(canvas.ptr(y));
            for (int x = 0; x < canvas.cols; ++x) {
                row[x] = BackgroundPolicy::windowCanvasPixel(
                    mode, presentationMode, alphaSurfaceActive, frostedGlassActive,
                    x, y, themeBackground, BackgroundOptions::tone(GlobalVar::settingParameter.reserve));
            }
        });
    }

    void OnResize(UINT width, UINT height) override {
        if (width == 0 || height == 0)
            return;

        if (winWidth == width && winHeight == height)
            return;

        stopKeyboardPan();
        stopKinetic();

        const bool maximized = IsZoomed(m_hWnd) != FALSE;
        const bool maximizeTransition = wasMaximized != maximized;
        wasMaximized = maximized;
        const int oldHeight = winHeight;
        const bool originalLong = currentIsLongImage() &&
            GlobalVar::settingParameter.reserve[ViewingOptions::LONG_IMAGE] == 0;
        winWidth = width;
        winHeight = height;
        updatePreviewEdge();
        psdDock.layout(winWidth,winHeight,overlayDpi());
        readerDirty = true;

        if (winWidth != mainCanvas.cols || winHeight != mainCanvas.rows) {
            mainCanvas = cv::Mat(winHeight, winWidth, CV_8UC4);
            CreateWindowSizeDependentResources();
        }

        if (hasInitWinSize) {
            if (restoringFrameWithoutZoom || (maximizeTransition && !applyingViewingSettings))
                curPar.updateZoomList(fitBox().width, fitBox().height);
            else if (readingEnabled())
                curPar.updateZoomList(fitBox().width, fitBox().height);
            else if (!applyingViewingSettings && originalLong && currentIsLongImage()) {
                // 客户区变高时保留图片顶部相对窗口的位置，不重新跳回图顶。
                curPar.slideCur.y += (oldHeight - static_cast<int>(height)) / 2;
                curPar.slideTarget.y += (oldHeight - static_cast<int>(height)) / 2;
                curPar.updateZoomList(fitBox().width, fitBox().height);
                constrainLongImage();
            }
            else if (!applyingViewingSettings && curPar.viewingTemporaryZoom)
                curPar.updateZoomList(fitBox().width, fitBox().height);
            else if (viewingLocked() || currentIsLongImage())
                applyViewingScale(true);
            else if (presentationMode)
                applyPresentationImageLayout();
            else if (framedWindowAnchored)
                applyAnchoredWindowImageLayout();
            else
                curPar.updateZoomList(fitBox().width, fitBox().height);

            if (maximizeTransition && maximized && !restoringFrameWithoutZoom) fitExpandedView();

            cv::Mat srcImg;
            if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                srcImg = curPar.imageAssetPtr->primaryFrame;
            else
                srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

            if (readingEnabled()) drawReadingCanvas(mainCanvas);
            else drawCanvas(srcImg, mainCanvas);
            drawExifInfo(mainCanvas);
        }
        else {
            hasInitWinSize = true;
            initCurrentImageParameters();

            fillCanvasBackground(mainCanvas);
        }

        drawExtraUI(mainCanvas);
        updateMainCanvas();
        operateQueue.push({ ActionENUM::refresh });
    }

    uint32_t getSrcPx1(const cv::Mat& srcImg, int srcX, int srcY) const {
        uchar srcPx = srcImg.at<uchar>(srcY, srcX);
        if (isLowZoom && srcY > 0 && srcX > 0) { // 简单临近像素平均
            const uchar px0 = srcImg.at<uchar>(srcY - 1, srcX - 1);
            const uchar px1 = srcImg.at<uchar>(srcY - 1, srcX);
            const uchar px2 = srcImg.at<uchar>(srcY, srcX - 1);
            srcPx = (px0 + px1 + px2 + srcPx) >> 2;
        }
        return srcPx | srcPx << 8 | srcPx << 16 | 255 << 24;
    }

    inline static uint32_t getSrcPx3(const cv::Mat& srcImg, int srcX, int srcY) {
        cv::Vec3b srcPx = srcImg.at<cv::Vec3b>(srcY, srcX);

        if (isLowZoom && srcY > 0 && srcX > 0) { // 简单临近像素平均
            const cv::Vec3b px1 = srcImg.at<cv::Vec3b>(srcY - 1, srcX - 1);
            const cv::Vec3b px2 = srcImg.at<cv::Vec3b>(srcY - 1, srcX);
            const cv::Vec3b px3 = srcImg.at<cv::Vec3b>(srcY, srcX - 1);
            for (int i = 0; i < 3; i++)
                srcPx[i] = (px1[i] + px2[i] + px3[i] + srcPx[i]) >> 2;
        }
        // Vec3b 只有 3 字节，按 uint32_t 读会多读 1 字节（越界读，且依赖相邻栈内容），
        // 这里直接按通道拼装，结果与原来的 “低 3 字节 | 0xFF000000” 一致。
        return 0xFF000000u |
            (static_cast<uint32_t>(srcPx[2]) << 16) |
            (static_cast<uint32_t>(srcPx[1]) << 8) |
            static_cast<uint32_t>(srcPx[0]);
    }

    inline uint32_t compositeSrcPx4(intUnion srcPx, int mainX, int mainY) const {
        return BackgroundRenderer::compositeBgra(
            srcPx.u32, BackgroundPolicy::imageAreaMode(currentBackgroundMode()),
            IsFrostedGlassActive(), mainX, mainY,
            GlobalVar::currentTheme.BG, BackgroundOptions::tone(GlobalVar::settingParameter.reserve),
            IsCompositionAlphaActive());
    }

    inline uint32_t getSrcPx4(const cv::Mat& srcImg, int srcX, int srcY, int mainX, int mainY) const {
        // 按行首指针取值：cols 不等于行字节数时（ROI/对齐填充）用 cols 会取错像素，
        // 且 int 乘法在超大图上会溢出，ptr(y) 内部按 size_t 步长计算。
        const intUnion* curRow = (const intUnion*)srcImg.ptr(srcY);

        intUnion srcPx = curRow[srcX];

        if (isLowZoom && srcY > 0 && srcX > 0) { // 简单临近像素平均
            const intUnion* prevRow = (const intUnion*)srcImg.ptr(srcY - 1);
            intUnion px1 = prevRow[srcX - 1];
            intUnion px2 = prevRow[srcX];
            intUnion px3 = curRow[srcX - 1];
            for (int i = 0; i < 4; i++)
                srcPx[i] = (px1[i] + px2[i] + px3[i] + srcPx[i]) >> 2;
        }

        return compositeSrcPx4(srcPx, mainX, mainY);
    }

    void drawSvgCanvas(cv::Mat& canvas) const {
        const auto& renderer = curPar.imageAssetPtr->svgRenderer;
        const int canvasH = canvas.rows;
        const int canvasW = canvas.cols;
        const float scale = (float)curPar.zoomCur / curPar.ZOOM_BASE;
        const float nativeW = renderer->width();
        const float nativeH = renderer->height();

        const bool isQuarterTurn = curPar.rotation == 1 || curPar.rotation == 3;
        const double renderedW = (isQuarterTurn ? nativeH : nativeW) * scale;
        const double renderedH = (isQuarterTurn ? nativeW : nativeH) * scale;
        const int deltaW = curPar.slideCur.x + (int)std::round((canvasW - renderedW) / 2.0);
        const int deltaH = curPar.slideCur.y + (int)std::round((canvasH - renderedH) / 2.0);

        SvgTransform transform;
        switch (curPar.rotation) {
        case 1:
            transform = { 0.0f, -scale, scale, 0.0f,
                (float)deltaW, (float)deltaH + nativeW * scale };
            break;
        case 2:
            transform = { -scale, 0.0f, 0.0f, -scale,
                (float)deltaW + nativeW * scale, (float)deltaH + nativeH * scale };
            break;
        case 3:
            transform = { 0.0f, scale, -scale, 0.0f,
                (float)deltaW + nativeH * scale, (float)deltaH };
            break;
        default:
            transform = { scale, 0.0f, 0.0f, scale, (float)deltaW, (float)deltaH };
            break;
        }

        if (curPar.flipHorizontal) {
            transform.a = -transform.a;
            transform.c = -transform.c;
            transform.e = static_cast<float>(2.0 * deltaW + renderedW) - transform.e;
        }
        if (curPar.flipVertical) {
            transform.b = -transform.b;
            transform.d = -transform.d;
            transform.f = static_cast<float>(2.0 * deltaH + renderedH) - transform.f;
        }

        auto rendered = renderer->renderViewport(canvasW, canvasH, transform);
        fillCanvasBackground(canvas);
        if (rendered.empty()) {
            return;
        }

        cv::Mat viewport(canvasH, canvasW, CV_8UC4, rendered.bgra.data());
        const int xStart = std::clamp(deltaW, 0, canvasW);
        const int yStart = std::clamp(deltaH, 0, canvasH);
        const int xEnd = std::clamp((int)std::ceil(renderedW) + deltaW, 0, canvasW);
        const int yEnd = std::clamp((int)std::ceil(renderedH) + deltaH, 0, canvasH);

        isLowZoom = false;
        concurrency::parallel_for(yStart, yEnd, [&](int y) {
            auto destination = (uint32_t*)canvas.ptr() + (size_t)y * canvasW;
            for (int x = xStart; x < xEnd; ++x) {
                destination[x] = getSrcPx4(viewport, x, y, x, y);
            }
        });

        const uint32_t lineColor = 0xFF808080;
        if (0 < xStart && xStart < canvasW) {
            for (int y = std::max(yStart - 1, 0); y < std::min(yEnd + 1, canvasH); ++y)
                canvas.ptr<uint32_t>(y)[xStart - 1] = lineColor;
        }
        if (0 < xEnd && xEnd < canvasW) {
            for (int y = std::max(yStart - 1, 0); y < std::min(yEnd + 1, canvasH); ++y)
                canvas.ptr<uint32_t>(y)[xEnd] = lineColor;
        }
        if (0 < yStart && yStart < canvasH) {
            for (int x = xStart; x < xEnd; ++x)
                canvas.ptr<uint32_t>(yStart - 1)[x] = lineColor;
        }
        if (0 < yEnd && yEnd < canvasH) {
            for (int x = xStart; x < xEnd; ++x)
                canvas.ptr<uint32_t>(yEnd)[x] = lineColor;
        }
    }

    // 所有出图路径的入口：先画图，「反色显示」开着就把画出来的图片区域反色（ImageInvert.h）。
    // 只改屏幕，不改文件，也不影响复制/保存/打印。
    void drawCanvas(const cv::Mat& srcImg, cv::Mat& canvas) const {
        drawCanvasImage(srcImg, canvas);
        if (invertDisplay && !readingEnabled()) invertDrawnImage(srcImg, canvas);
    }

    void invertDrawnImage(const cv::Mat& srcImg, cv::Mat& canvas) const {
        if (canvas.empty() || canvas.type() != CV_8UC4) return;
        // 和 drawCanvasImage 用同一套坐标：PSD 图层面板打开时图片只画在左边的视口里。
        const bool docked = psdDock.opened() && canvas.cols == winWidth && imageViewportWidth() < canvas.cols;
        const cv::Mat& source = docked && !psdDock.image().empty() ? psdDock.image() : srcImg;
        const int viewportW = docked ? imageViewportWidth() : canvas.cols;
        const bool upright = curPar.rotation == 0 || curPar.rotation == 2;
        const int srcW = upright ? source.cols : source.rows, srcH = upright ? source.rows : source.cols;
        if (srcW <= 0 || srcH <= 0) return;
        const double renderedW = (double)srcW * curPar.zoomCur / curPar.ZOOM_BASE;
        const double renderedH = (double)srcH * curPar.zoomCur / curPar.ZOOM_BASE;
        const int deltaW = curPar.slideCur.x + (int)std::round((viewportW - renderedW) / 2.0);
        const int deltaH = curPar.slideCur.y + (int)std::round((canvas.rows - renderedH) / 2.0);
        const cv::Rect area = cv::Rect(deltaW, deltaH, (int)std::round(renderedW), (int)std::round(renderedH)) &
            cv::Rect(0, 0, viewportW, canvas.rows);
        for (int y = area.y; y < area.y + area.height; ++y)
            ImageInvert::invertPremultipliedBgra(canvas.ptr<uint8_t>(y) + area.x * 4, area.width);
    }

    void drawCanvasImage(const cv::Mat& srcImg, cv::Mat& canvas) const {
        if(psdDock.opened() && canvas.cols==winWidth && imageViewportWidth()<canvas.cols) {
            cv::Mat content(canvas.rows,imageViewportWidth(),canvas.type());
            drawCanvasImage(psdDock.image().empty()?srcImg:psdDock.image(),content);
            content.copyTo(canvas(cv::Rect(0,0,content.cols,content.rows)));
            return;
        }
        if (curPar.imageAssetPtr && curPar.imageAssetPtr->svgRenderer &&
            srcImg.data == curPar.imageAssetPtr->primaryFrame.data) {
            drawSvgCanvas(canvas);
            return;
        }

        int srcH, srcW;
        if (curPar.rotation == 0 || curPar.rotation == 2) {
            srcH = srcImg.rows;
            srcW = srcImg.cols;
        }
        else {
            srcH = srcImg.cols;
            srcW = srcImg.rows;
        }

        const int canvasH = canvas.rows;
        const int canvasW = canvas.cols;

        if (srcH <= 0 || srcW <= 0)
            return;

        // 源图和画板canvas均100%缩放且居中重合，此时随机取一个点，先只考虑水平方向
        // 该点与画板中心的距离，等于该点与源图中心的距离
        // 即 canvasW / 2 - x = srcW / 2 - srcX
        // 再考虑偏移量：canvasW / 2 - x = srcW / 2 - srcX - slide * srcW
        // 再考虑源图缩放：canvasW / 2 - x = (srcW / 2 - srcX - slide * srcW) * zoom
        // 即为源图和画板在特定位移和缩放的坐标变换公式
        // x = canvasW / 2.0 - (srcW / 2.0 - srcX - slide * srcW) * zoom
        // srcX = srcW / 2.0 - ((canvasW / 2.0 - x) / zoom + slide * srcW)

        const double renderedW = (double)srcW * curPar.zoomCur / curPar.ZOOM_BASE;
        const double renderedH = (double)srcH * curPar.zoomCur / curPar.ZOOM_BASE;
        const int deltaW = curPar.slideCur.x + (int)std::round((canvasW - renderedW) / 2.0);
        const int deltaH = curPar.slideCur.y + (int)std::round((canvasH - renderedH) / 2.0);

        int xStart = deltaW < 0 ? 0 : deltaW;
        int yStart = deltaH < 0 ? 0 : deltaH;
        int xEnd = (int)std::round(renderedW) + deltaW;
        int yEnd = (int)std::round(renderedH) + deltaH;
        if (xEnd > canvasW) xEnd = canvasW;
        if (yEnd > canvasH) yEnd = canvasH;

        fillCanvasBackground(canvas);

        // 内置的「打不开」提示图不画边框。这里问 imgDB 要精确判定（比 data 指针），
        // 不猜尺寸和首像素。
        //
        // 原先那句写的是
        //   ((600x800 or 800x600) and 首像素==deepTheme.BG) or (首像素==lightTheme.BG)
        // 而 and 比 or 结合得紧，所以尺寸那一半只管住了深色那个颜色：**任何尺寸**的图，
        // 只要左上角那个像素正好是 lightTheme.BG（0xFFF1F3F9，一种很浅的蓝白），
        // 边框就没了。
        if (imgDB.isErrorTipsFrame(srcImg)) {
            // 内置的用于提示的图像
        }
        else { // 普通图像  画边框
            const uint32_t lineColor = 0xFF808080;
            if (0 < xStart and xStart < canvasW) {
                const int yMax = std::min(yEnd + 1, canvasH);
                for (int y = std::max(yStart - 1, 0); y < yMax; y++) {
                    ((uint32_t*)canvas.ptr())[y * canvasW + xStart - 1] = lineColor;
                }
            }
            if (0 < xEnd and xEnd < canvasW) {
                const int yMax = std::min(yEnd + 1, canvasH);
                for (int y = std::max(yStart - 1, 0); y < yMax; y++) {
                    ((uint32_t*)canvas.ptr())[y * canvasW + xEnd] = lineColor;
                }
            }

            if (0 < yStart and yStart < canvasH) {
                for (int x = xStart; x < xEnd; x++) {
                    ((uint32_t*)canvas.ptr())[(yStart - 1) * canvasW + x] = lineColor;
                }
            }
            if (0 < yEnd and yEnd < canvasH) {
                for (int x = xStart; x < xEnd; x++) {
                    ((uint32_t*)canvas.ptr())[yEnd * canvasW + x] = lineColor;
                }
            }
        }

        const float zoomInvert = (float)curPar.ZOOM_BASE / curPar.zoomCur;
        const auto quality = static_cast<ViewingOptions::Quality>(GlobalVar::settingParameter.reserve[ViewingOptions::QUALITY]);
        isLowZoom = curPar.zoomCur < curPar.ZOOM_BASE && quality != ViewingOptions::Quality::Pixel;

        if (quality == ViewingOptions::Quality::High && curPar.zoomCur < curPar.ZOOM_BASE &&
            (srcImg.channels() == 1 || srcImg.channels() == 3 || srcImg.channels() == 4)) {
            const int w = std::max(1, static_cast<int>(std::llround(double(srcImg.cols) * curPar.zoomCur / curPar.ZOOM_BASE)));
            const int h = std::max(1, static_cast<int>(std::llround(double(srcImg.rows) * curPar.zoomCur / curPar.ZOOM_BASE)));
            // 缓存限 32 MiB；极长图只算可见区域，不构造巨大的缩放位图。
            const bool useCache = int64_t(w) * h <= 8 * 1024 * 1024;
            if (useCache && (qualitySource != srcImg.data || qualityZoom != curPar.zoomCur ||
                qualityCache.cols != w || qualityCache.rows != h)) {
                qualityCache.create(h, w, CV_8UC4);
                const double scaleX = double(srcImg.cols) / w, scaleY = double(srcImg.rows) / h;
                concurrency::parallel_for(0, h, [&](int y) {
                    auto* row = qualityCache.ptr<uint32_t>(y);
                    for (int x = 0; x < w; ++x) row[x] = ImageResampling::areaBgra(srcImg.ptr(),
                        srcImg.cols, srcImg.rows, srcImg.step, srcImg.channels(),
                        x * scaleX, y * scaleY, (x + 1) * scaleX, (y + 1) * scaleY);
                });
                qualitySource = srcImg.data; qualityZoom = curPar.zoomCur;
            }
            concurrency::parallel_for(yStart, yEnd, [&](int y) {
                auto* destination = canvas.ptr<uint32_t>(y);
                for (int x = xStart; x < xEnd; ++x) {
                    intUnion pixel;
                    if (useCache) {
                        const auto point = ImageViewTransform::forSourceImage(double(x - deltaW), double(y - deltaH),
                            w, h, curPar.rotation, curPar.flipHorizontal, curPar.flipVertical);
                        pixel.u32 = qualityCache.at<uint32_t>(std::clamp(static_cast<int>(point.y), 0, h - 1),
                            std::clamp(static_cast<int>(point.x), 0, w - 1));
                    }
                    else {
                        const auto point = ImageViewTransform::forSourceImage((x - deltaW + 0.5) * zoomInvert - 0.5,
                            (y - deltaH + 0.5) * zoomInvert - 0.5, srcImg.cols, srcImg.rows,
                            curPar.rotation, curPar.flipHorizontal, curPar.flipVertical);
                        const double radius = zoomInvert / 2;
                        pixel.u32 = ImageResampling::areaBgra(srcImg.ptr(), srcImg.cols, srcImg.rows,
                            srcImg.step, srcImg.channels(), point.x + 0.5 - radius, point.y + 0.5 - radius,
                            point.x + 0.5 + radius, point.y + 0.5 + radius);
                    }
                    destination[x] = compositeSrcPx4(pixel, x, y);
                }
            });
            return;
        }

        if (curPar.zoomCur > curPar.ZOOM_BASE && quality != ViewingOptions::Quality::Pixel &&
            (srcImg.channels() == 1 || srcImg.channels() == 3 || srcImg.channels() == 4)) {
            const int channels = srcImg.channels();
            concurrency::parallel_for(yStart, yEnd, [&](int y) {
                auto destination = ((uint32_t*)canvas.ptr()) + (size_t)y * canvasW;
                const float rotatedY = ((y - deltaH) + 0.5f) * zoomInvert - 0.5f;

                for (int x = xStart; x < xEnd; ++x) {
                    const float rotatedX = ((x - deltaW) + 0.5f) * zoomInvert - 0.5f;
                    const auto source = ImageViewTransform::displayToSource(
                        rotatedX, rotatedY, srcW, srcH, curPar.rotation,
                        curPar.flipHorizontal, curPar.flipVertical);

                    intUnion sampled;
                    sampled.u32 = ImageInterpolation::sampleBilinearBgra(
                        srcImg.ptr(), srcImg.cols, srcImg.rows, srcImg.step,
                        channels, source.x, source.y);
                    destination[x] = channels == 4 ?
                        compositeSrcPx4(sampled, x, y) : sampled.u32;
                }
            });
            return;
        }

        switch (srcImg.type()) {
        case CV_8UC4: {
            // 旋转和翻转在整帧内不变，未旋转未翻转是最常见的情形。
            // 特化这条路径可省掉每像素的坐标变换调用，并把行首指针提到内层循环之外，
            // 逐像素结果与下面的通用路径完全一致。
            const bool identityTransform = (curPar.rotation == 0 &&
                !curPar.flipHorizontal && !curPar.flipVertical);

            if (identityTransform) {
                concurrency::parallel_for(yStart, yEnd, [&](int y) {
                    auto ptr = ((uint32_t*)canvas.ptr()) + y * canvasW;
                    int srcY = (int)((y - deltaH) * zoomInvert);
                    srcY = std::clamp(srcY, 0, srcH - 1);

                    const intUnion* curRow = (const intUnion*)srcImg.ptr(srcY);
                    const intUnion* prevRow = (srcY > 0) ?
                        (const intUnion*)srcImg.ptr(srcY - 1) : nullptr;
                    const bool blendNeighbors = isLowZoom && (prevRow != nullptr);

                    for (int x = xStart; x < xEnd; x++) {
                        int srcX = (int)((x - deltaW) * zoomInvert);
                        srcX = std::clamp(srcX, 0, srcW - 1);

                        intUnion srcPx = curRow[srcX];
                        if (blendNeighbors && srcX > 0) { // 与 getSrcPx4 的邻域平均保持一致
                            intUnion px1 = prevRow[srcX - 1];
                            intUnion px2 = prevRow[srcX];
                            intUnion px3 = curRow[srcX - 1];
                            for (int i = 0; i < 4; i++)
                                srcPx[i] = (px1[i] + px2[i] + px3[i] + srcPx[i]) >> 2;
                        }
                        ptr[x] = compositeSrcPx4(srcPx, x, y);
                    }
                });
                break;
            }

            concurrency::parallel_for(yStart, yEnd, [&](int y) {
                auto ptr = ((uint32_t*)canvas.ptr()) + y * canvasW;
                //int srcY = (int)((int64_t)(y - deltaH) * curPar.ZOOM_BASE / curPar.zoomCur); // 2K屏 50%缩放一帧34ms 100%缩放一帧14ms
                int srcY = (int)((y - deltaH) * zoomInvert); // 快一点  2K屏 50%缩放一帧28ms 100%缩放一帧14ms

                srcY = std::clamp(srcY, 0, srcH - 1);

                for (int x = xStart; x < xEnd; x++) {
                    int srcX = (int)((x - deltaW) * zoomInvert);
                    srcX = std::clamp(srcX, 0, srcW - 1);
                    const auto source = ImageViewTransform::displayToSource(
                        srcX, srcY, srcW, srcH, curPar.rotation,
                        curPar.flipHorizontal, curPar.flipVertical);
                    ptr[x] = getSrcPx4(srcImg, source.x, source.y, x, y);
                }
            });
        }break;

        case CV_8UC3: {
            // 与 CV_8UC4 同理：JPEG 等三通道图走这条路径，未旋转未翻转时特化
            const bool identityTransform = (curPar.rotation == 0 &&
                !curPar.flipHorizontal && !curPar.flipVertical);

            if (identityTransform) {
                concurrency::parallel_for(yStart, yEnd, [&](int y) {
                    auto ptr = ((uint32_t*)canvas.ptr()) + y * canvasW;
                    int srcY = (int)((y - deltaH) * zoomInvert);
                    srcY = std::clamp(srcY, 0, srcH - 1);

                    const uint8_t* curRow = srcImg.ptr<uint8_t>(srcY);
                    const uint8_t* prevRow = (srcY > 0) ? srcImg.ptr<uint8_t>(srcY - 1) : nullptr;
                    const bool blendNeighbors = isLowZoom && (prevRow != nullptr);

                    for (int x = xStart; x < xEnd; x++) {
                        int srcX = (int)((x - deltaW) * zoomInvert);
                        srcX = std::clamp(srcX, 0, srcW - 1);

                        const uint8_t* px = curRow + static_cast<size_t>(srcX) * 3;
                        uint32_t b = px[0], g = px[1], r = px[2];
                        if (blendNeighbors && srcX > 0) { // 与 getSrcPx3 的邻域平均保持一致
                            const uint8_t* p1 = prevRow + static_cast<size_t>(srcX - 1) * 3;
                            const uint8_t* p2 = prevRow + static_cast<size_t>(srcX) * 3;
                            const uint8_t* p3 = curRow + static_cast<size_t>(srcX - 1) * 3;
                            b = (p1[0] + p2[0] + p3[0] + b) >> 2;
                            g = (p1[1] + p2[1] + p3[1] + g) >> 2;
                            r = (p1[2] + p2[2] + p3[2] + r) >> 2;
                        }
                        ptr[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
                    }
                });
                break;
            }

            concurrency::parallel_for(yStart, yEnd, [&](int y) {
                auto ptr = ((uint32_t*)canvas.ptr()) + y * canvasW;
                //int srcY = (int)((int64_t)(y - deltaH) * curPar.ZOOM_BASE / curPar.zoomCur);
                int srcY = (int)((y - deltaH) * zoomInvert);

                srcY = std::clamp(srcY, 0, srcH - 1);

                for (int x = xStart; x < xEnd; x++) {
                    int srcX = (int)((x - deltaW) * zoomInvert);
                    srcX = std::clamp(srcX, 0, srcW - 1);
                    const auto source = ImageViewTransform::displayToSource(
                        srcX, srcY, srcW, srcH, curPar.rotation,
                        curPar.flipHorizontal, curPar.flipVertical);
                    ptr[x] = getSrcPx3(srcImg, source.x, source.y);
                }
            });
        }break;

        case CV_8UC1: {
            concurrency::parallel_for(yStart, yEnd, [&](int y) {
                auto ptr = ((uint32_t*)canvas.ptr()) + y * canvasW;
                //int srcY = (int)((int64_t)(y - deltaH) * curPar.ZOOM_BASE / curPar.zoomCur);
                int srcY = (int)((y - deltaH) * zoomInvert);

                srcY = std::clamp(srcY, 0, srcH - 1);

                for (int x = xStart; x < xEnd; x++) {
                    int srcX = (int)((x - deltaW) * zoomInvert);
                    srcX = std::clamp(srcX, 0, srcW - 1);
                    const auto source = ImageViewTransform::displayToSource(
                        srcX, srcY, srcW, srcH, curPar.rotation,
                        curPar.flipHorizontal, curPar.flipVertical);
                    ptr[x] = getSrcPx1(srcImg, source.x, source.y);
                }
            });
        }break;
        }
    }

    cv::Mat rotateImage(const cv::Mat& image, double angle) {
        int width = image.cols;
        int height = image.rows;
        cv::Point2f center(width / 2.0f, height / 2.0f);

        cv::Mat rotationMatrix = cv::getRotationMatrix2D(center, angle, 1.0);

        intUnion background{ windowBackgroundPixel() };
        cv::Mat rotatedImage;
        cv::warpAffine(image, rotatedImage, rotationMatrix, image.size(),
            cv::INTER_LINEAR, cv::BORDER_CONSTANT, 
            cv::Scalar(background[0], background[1], background[2], background[3]));

        return rotatedImage;
    }

    // 取对角线作为新画布的宽高，绘制好内容再旋转，最后截取画布。
    // 若直接使用原尺寸画布进行旋转，宽或高其中较小的那边旋转到较长那边时，会缺失部分内容
    void rotateLeftAnimation() {
        using namespace std::chrono;

        int maxEdge = (int)std::ceil(std::sqrt(winWidth * winWidth + winHeight * winHeight));
        if (maxEdge < 2)
            return;
        auto tmpCanvas = cv::Mat(maxEdge, maxEdge, CV_8UC4);
        fillCanvasBackground(tmpCanvas);

        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
            srcImg = curPar.imageAssetPtr->primaryFrame;
        else
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

        drawCanvas(srcImg, tmpCanvas);
        cv::resize(tmpCanvas, tmpCanvas, cv::Size(tmpCanvas.cols / 2, tmpCanvas.cols / 2));

        for (int i = 0; i <= 90; i += ((100 - i) / 6)) {
            auto start_clock = steady_clock::now();
            auto view = rotateImage(tmpCanvas, i)(cv::Rect((maxEdge - winWidth) / 4, (maxEdge - winHeight) / 4, winWidth / 2, winHeight / 2));
            cv::resize(view, mainCanvas, mainCanvas.size(), 0, 0, cv::INTER_NEAREST);
            drawExifInfo(mainCanvas);
            drawExtraUI(mainCanvas);

            updateMainCanvas();

            if (duration_cast<milliseconds>(steady_clock::now() - start_clock).count() < 10)
                Sleep(1);
        }
    }

    void rotateRightAnimation() {
        using namespace std::chrono;

        int maxEdge = (int)std::ceil(std::sqrt(winWidth * winWidth + winHeight * winHeight));
        if (maxEdge < 2)
            return;
        auto tmpCanvas = cv::Mat(maxEdge, maxEdge, CV_8UC4);
        fillCanvasBackground(tmpCanvas);

        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
            srcImg = curPar.imageAssetPtr->primaryFrame;
        else
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

        drawCanvas(srcImg, tmpCanvas);
        cv::resize(tmpCanvas, tmpCanvas, cv::Size(tmpCanvas.cols / 2, tmpCanvas.cols / 2));

        for (int i = 0; i >= -90; i -= ((100 + i) / 6)) {
            auto start_clock = steady_clock::now();
            auto view = rotateImage(tmpCanvas, i)(cv::Rect((maxEdge - winWidth) / 4, (maxEdge - winHeight) / 4, winWidth / 2, winHeight / 2));
            cv::resize(view, mainCanvas, mainCanvas.size(), 0, 0, cv::INTER_NEAREST);
            drawExifInfo(mainCanvas);
            drawExtraUI(mainCanvas);

            updateMainCanvas();

            if (duration_cast<milliseconds>(steady_clock::now() - start_clock).count() < 10)
                Sleep(1);
        }
    }

    // 添加水平运动模糊
    void applyHorizontalMotionBlur(cv::Mat& src, cv::Mat& dst, int kernelSize = 15, int direction = 1) {
        // 创建水平运动模糊核 (1行 x kernelSize列)
        cv::Mat kernel = cv::Mat::zeros(1, kernelSize, CV_32F);

        // 设置方向 (1.0 = 右移模糊, -1.0 = 左移模糊)
        int start = (direction > 0) ? 0 : kernelSize - 1;
        int end = (direction > 0) ? kernelSize : -1;
        int step = (direction > 0) ? 1 : -1;

        // 填充核 (线性衰减效果)
        float sum = 0.0f;
        for (int i = start; i != end; i += step) {
            float weight = 1.0f - std::abs(static_cast<float>(i - start) / (kernelSize - 1));
            kernel.at<float>(0, i) = weight;
            sum += weight;
        }
        // 归一化核
        kernel /= sum;
        // 应用水平卷积 (仅水平方向)
        cv::filter2D(src, dst, -1, kernel, cv::Point(-1, -1), 0, cv::BORDER_REPLICATE);
    }

    // 添加竖直运动模糊
    void applyVerticalMotionBlur(cv::Mat& src, cv::Mat& dst, int kernelSize = 15, float direction = 1.0f) {
        // 创建水平运动模糊核 (1行 x kernelSize列)
        cv::Mat kernel = cv::Mat::zeros(kernelSize, 1, CV_32F);

        // 设置方向 (1.0 = 下移模糊, -1.0 = 上移模糊)
        int start = (direction > 0) ? 0 : kernelSize - 1;
        int end = (direction > 0) ? kernelSize : -1;
        int step = (direction > 0) ? 1 : -1;

        // 填充核 (线性衰减效果)
        float sum = 0.0f;
        for (int i = start; i != end; i += step) {
            float weight = 1.0f - std::abs(static_cast<float>(i - start) / (kernelSize - 1));
            kernel.at<float>(i, 0) = weight;
            sum += weight;
        }
        // 归一化核
        kernel /= sum;
        // 应用水平卷积 (仅水平方向)
        cv::filter2D(src, dst, -1, kernel, cv::Point(-1, -1), 0, cv::BORDER_REPLICATE);
    }

    // 水平滑动 上一张图
    void mainCanvasSlideToPreAnimationHorizontal() {
        using namespace std::chrono;

        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
            srcImg = curPar.imageAssetPtr->primaryFrame;
        else
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

        auto nextmainCanvas = cv::Mat(mainCanvas.size(), mainCanvas.type());
        drawCanvas(srcImg, nextmainCanvas);
        drawExifInfo(nextmainCanvas);

        cv::Mat smallMainCanvas;
        cv::resize(mainCanvas, smallMainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);
        cv::resize(nextmainCanvas, nextmainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);

        cv::Mat panorama(nextmainCanvas.rows, nextmainCanvas.cols * 2, nextmainCanvas.type());
        nextmainCanvas.copyTo(panorama(cv::Rect(0, 0, smallMainCanvas.cols, smallMainCanvas.rows)));
        smallMainCanvas.copyTo(panorama(cv::Rect(smallMainCanvas.cols, 0, nextmainCanvas.cols, nextmainCanvas.rows)));

        cv::Mat blurred;
        applyHorizontalMotionBlur(panorama, blurred, 15, 1);
        panorama = blurred;

        const int frame_width = nextmainCanvas.cols;
        const int frame_height = nextmainCanvas.rows;
        for (int x = frame_width; x > 0; x -= (int)((frame_width * 1.5 - x) / 8)) {
            auto start_clock = steady_clock::now();

            cv::Mat view = panorama(cv::Rect(x, 0, frame_width, frame_height));
            cv::resize(view, mainCanvas, mainCanvas.size(), 0, 0, cv::INTER_NEAREST);
            drawExtraUI(mainCanvas);

            updateMainCanvas();

            if (duration_cast<milliseconds>(steady_clock::now() - start_clock).count() < 10)
                Sleep(1);
        }
    }

    // 水平滑动 下一张图
    void mainCanvasSlideToNextAnimationHorizontal() {
        using namespace std::chrono;

        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
            srcImg = curPar.imageAssetPtr->primaryFrame;
        else
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

        auto nextmainCanvas = cv::Mat(mainCanvas.size(), mainCanvas.type());
        drawCanvas(srcImg, nextmainCanvas);
        drawExifInfo(nextmainCanvas);

        cv::Mat smallMainCanvas;
        cv::resize(mainCanvas, smallMainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);
        cv::resize(nextmainCanvas, nextmainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);

        cv::Mat panorama(nextmainCanvas.rows, nextmainCanvas.cols * 2, nextmainCanvas.type());
        smallMainCanvas.copyTo(panorama(cv::Rect(0, 0, smallMainCanvas.cols, smallMainCanvas.rows)));
        nextmainCanvas.copyTo(panorama(cv::Rect(smallMainCanvas.cols, 0, nextmainCanvas.cols, nextmainCanvas.rows)));

        cv::Mat blurred;
        applyHorizontalMotionBlur(panorama, blurred, 15, -1);
        panorama = blurred;

        const int frame_width = nextmainCanvas.cols;
        const int frame_height = nextmainCanvas.rows;
        for (int x = 0; x <= frame_width; x += (int)((frame_width*1.5 - x) / 8)) {
            auto start_clock = steady_clock::now();

            cv::Mat view = panorama(cv::Rect(x, 0, frame_width, frame_height));
            cv::resize(view, mainCanvas, mainCanvas.size(), 0, 0, cv::INTER_NEAREST);
            drawExtraUI(mainCanvas);

            updateMainCanvas();

            if (duration_cast<milliseconds>(steady_clock::now() - start_clock).count() < 10)
                Sleep(1);
        }
    }

    // 竖直滑动 上一张图
    void mainCanvasSlideToPreAnimationVertical() {
        using namespace std::chrono;

        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
            srcImg = curPar.imageAssetPtr->primaryFrame;
        else
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

        auto nextmainCanvas = cv::Mat(mainCanvas.size(), mainCanvas.type());
        drawCanvas(srcImg, nextmainCanvas);
        drawExifInfo(nextmainCanvas);

        cv::Mat smallMainCanvas;
        cv::resize(mainCanvas, smallMainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);
        cv::resize(nextmainCanvas, nextmainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);

        cv::Mat panorama(nextmainCanvas.rows * 2, nextmainCanvas.cols, nextmainCanvas.type());
        nextmainCanvas.copyTo(panorama(cv::Rect(0, 0, smallMainCanvas.cols, smallMainCanvas.rows)));
        smallMainCanvas.copyTo(panorama(cv::Rect(0, smallMainCanvas.rows, nextmainCanvas.cols, nextmainCanvas.rows)));

        cv::Mat blurred;
        applyVerticalMotionBlur(panorama, blurred, 15, 1);
        panorama = blurred;

        const int frame_width = nextmainCanvas.cols;
        const int frame_height = nextmainCanvas.rows;
        for (int y = frame_height; y >= 0; y -= (int)((frame_height * 1.5 - y) / 8)) {
            auto start_clock = steady_clock::now();

            cv::Mat view = panorama(cv::Rect(0, y, frame_width, frame_height));
            cv::resize(view, mainCanvas, mainCanvas.size(), 0, 0, cv::INTER_NEAREST);
            drawExtraUI(mainCanvas);

            updateMainCanvas();

            if (duration_cast<milliseconds>(steady_clock::now() - start_clock).count() < 10)
                Sleep(1);
        }
    }
    
    // 竖直滑动 下一张图
    void mainCanvasSlideToNextAnimationVertical() {
        using namespace std::chrono;

        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
            srcImg = curPar.imageAssetPtr->primaryFrame;
        else
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

        auto nextmainCanvas = cv::Mat(mainCanvas.size(), mainCanvas.type());
        drawCanvas(srcImg, nextmainCanvas);
        drawExifInfo(nextmainCanvas);

        cv::Mat smallMainCanvas;
        cv::resize(mainCanvas, smallMainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);
        cv::resize(nextmainCanvas, nextmainCanvas, cv::Size(winWidth / 4, winHeight / 4), 0, 0, cv::INTER_NEAREST);

        cv::Mat panorama(nextmainCanvas.rows*2, nextmainCanvas.cols, nextmainCanvas.type());
        smallMainCanvas.copyTo(panorama(cv::Rect(0, 0, smallMainCanvas.cols, smallMainCanvas.rows)));
        nextmainCanvas.copyTo(panorama(cv::Rect(0, smallMainCanvas.rows, nextmainCanvas.cols, nextmainCanvas.rows)));

        cv::Mat blurred;
        applyVerticalMotionBlur(panorama, blurred, 15, -1);
        panorama = blurred;

        const int frame_width = nextmainCanvas.cols;
        const int frame_height = nextmainCanvas.rows;
        for (int y = 0; y <= frame_height; y += (int)((frame_height * 1.5 - y) / 8)) {
            auto start_clock = steady_clock::now();

            cv::Mat view = panorama(cv::Rect(0, y, frame_width, frame_height));
            cv::resize(view, mainCanvas, mainCanvas.size(), 0, 0, cv::INTER_NEAREST);
            drawExtraUI(mainCanvas);

            updateMainCanvas();

            if (duration_cast<milliseconds>(steady_clock::now() - start_clock).count() < 10)
                Sleep(1);
        }
    }

    struct ImageInfoPalette {
        uint32_t background;
        uint32_t border;
        uint32_t primary;
        uint32_t secondary;
        uint32_t muted;
        uint32_t accent;
    };

    // 面板底色的 alpha 跟随设置里的「信息面板透明度」，其余颜色不动。
    // 默认档就是加这个选项之前的 0xD1，升级后观感不变。
    static uint32_t infoPanelBackground(uint32_t base) {
        return ViewerOptions::withPanelAlpha(base,
            ViewerOptions::infoPanelOpacity(GlobalVar::settingParameter.reserve));
    }

    static ImageInfoPalette imageInfoPalette(bool light) {
        if (light) {
            return {
                infoPanelBackground(ImageInfoPresentation::LIGHT_PANEL_BACKGROUND),
                ImageInfoPresentation::LIGHT_PANEL_BORDER,
                ImageInfoPresentation::LIGHT_TEXT_PRIMARY,
                ImageInfoPresentation::LIGHT_TEXT_SECONDARY,
                ImageInfoPresentation::LIGHT_TEXT_MUTED,
                ImageInfoPresentation::LIGHT_ACCENT,
            };
        }
        return {
            infoPanelBackground(ImageInfoPresentation::DARK_PANEL_BACKGROUND),
            ImageInfoPresentation::DARK_PANEL_BORDER,
            ImageInfoPresentation::DARK_TEXT_PRIMARY,
            ImageInfoPresentation::DARK_TEXT_SECONDARY,
            ImageInfoPresentation::DARK_TEXT_MUTED,
            ImageInfoPresentation::DARK_ACCENT,
        };
    }

    static std::string imageColorMode(const ImageAsset* asset) {
        if (!asset)
            return {};
        const cv::Mat* image = nullptr;
        if (!asset->primaryFrame.empty())
            image = &asset->primaryFrame;
        else if (!asset->frames.empty() && !asset->frames.front().empty())
            image = &asset->frames.front();
        if (!image)
            return {};

        int bitsPerChannel = 0;
        switch (image->depth()) {
        case CV_8U:
        case CV_8S:
            bitsPerChannel = 8;
            break;
        case CV_16U:
        case CV_16S:
            bitsPerChannel = 16;
            break;
        case CV_32S:
        case CV_32F:
            bitsPerChannel = 32;
            break;
        case CV_64F:
            bitsPerChannel = 64;
            break;
        default:
            break;
        }
        const int channels = image->channels();
        const std::string name = channels == 1 ? "GRAY" : channels == 2 ? "GRAY+A" :
            channels == 3 ? "RGB" : channels == 4 ? "RGBA" :
            std::format("{} channels", channels);
        return bitsPerChannel ? std::format("{} · {}bpp", name, bitsPerChannel * channels) : name;
    }

    static bool imageInfoUsesLightPalette() {
        // 面板配色跟随界面主题，不再按面板底下的画布亮度自适应。此前浅色/深色是按
        // 图片亮度自动选的，深色主题下看白底图仍会得到浅色面板，与主题设置矛盾。
        // 面板底色 alpha 为 0xD1，深色面板压在纯白图片上文字对比度仍有约 9:1，
        // 放弃自适应不会损失可读性。
        return !GlobalVar::isCurrentUIDarkMode;
    }

    static void drawInfoPanelBackdrop(cv::Mat& canvas, const cv::Rect& panel,
        int radius, const ImageInfoPalette& palette) {
        const cv::Rect clipped = panel & cv::Rect{ 0, 0, canvas.cols, canvas.rows };
        if (clipped.empty())
            return;

        cv::Mat blurred;
        cv::GaussianBlur(canvas(clipped), blurred, { 0, 0 }, 8.0, 8.0, cv::BORDER_REPLICATE);
        auto maskSurface = roundedSurface(clipped.width, clipped.height, radius, 0xFFFFFFFFu);
        cv::Mat mask;
        cv::extractChannel(maskSurface, mask, 3);
        blurred.copyTo(canvas(clipped), mask);

        // 边框只能画轮廓，不能先铺满不透明底色再盖透明填充。
        auto surface = roundedSurface(panel.width, panel.height, radius, palette.background, palette.border);
        jarkUtils::overlayImg(canvas, surface, panel.x, panel.y);
    }

    // 当前图的解码结果，信息面板与直方图都要用
    static const cv::Mat* primaryFrameOf(const ImageAsset* asset) {
        if (!asset)
            return nullptr;
        if (!asset->primaryFrame.empty())
            return &asset->primaryFrame;
        if (!asset->frames.empty() && !asset->frames.front().empty())
            return &asset->frames.front();
        return nullptr;
    }

    // JPEG 的质量因子要从量化表反推，而量化表在文件头部，解码结果里没有。
    // 只读前 64 KB：DQT 一定在 SOS 之前，正常 JPEG 的头部远小于这个数。
    // 整文件读进来没必要——相机 JPEG 动辄几十兆。
    int currentJpegQualityFactor() const {
        if (!hasCurrentImagePath())
            return 0;
        const auto& path = imgFileList[curFileIdx];
        const auto dot = path.rfind(L'.');
        if (dot == wstring::npos)
            return 0;
        wstring ext = path.substr(dot + 1);
        for (auto& c : ext)
            c = static_cast<wchar_t>(std::towlower(c));
        if (ext != L"jpg" && ext != L"jpeg" && ext != L"jfif" && ext != L"jpe")
            return 0;

        std::ifstream file(std::filesystem::path(path), std::ios::binary);
        if (!file)
            return 0;
        std::vector<uint8_t> head(64 * 1024);
        file.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
        head.resize(static_cast<std::size_t>(file.gcount()));
        const auto quality = JpegQuality::estimate(head);
        return quality ? *quality : 0;
    }

    std::string currentColorSpaceName() const {
        const ImageAsset* asset = curPar.imageAssetPtr.get();
        if (!asset)
            return {};
        // EXIF 的原始取值当兜底线索，ICC 优先
        const auto rows = ImageInfoPresentation::parseRows(asset->exifInfo);
        const auto colorSpace = ImageInfoPresentation::findValue(rows,
            { "色彩空间", "Exif.Photo.ColorSpace" });
        const auto interop = ImageInfoPresentation::findValue(rows,
            { "Exif.Iop.InteroperabilityIndex", "InteroperabilityIndex" });
        return ColorSpaceName::resolve(asset->iccProfile, colorSpace, interop);
    }

    const ImageInfoPresentation::Model& currentImageInfoModel() {
        const ImageAsset* asset = curPar.imageAssetPtr.get();
        const uint32_t language = GlobalVar::settingParameter.UI_LANG;
        if (asset != imageInfoAssetCache || language != imageInfoLanguageCache) {
            imageInfoAssetCache = asset;
            imageInfoLanguageCache = language;
            imageInfoScrollOffset = 0;
            imageInfoHistogramCache = {};
            imageInfoHistogramReady = false;
            imageInfoModelCache = ImageInfoPresentation::build(
                asset ? asset->exifInfo : std::string_view{}, language,
                imageColorMode(asset), currentColorSpaceName(), currentJpegQualityFactor());
            if(hasCurrentImagePath()){
                WIN32_FILE_ATTRIBUTE_DATA data{};FILETIME local{};SYSTEMTIME time{};
                if(GetFileAttributesExW(imgFileList[curFileIdx].c_str(),GetFileExInfoStandard,&data)&&
                    FileTimeToLocalFileTime(&data.ftLastWriteTime,&local)&&FileTimeToSystemTime(&local,&time))
                    imageInfoModelCache.fileDate=std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond);
            }
        }
        return imageInfoModelCache;
    }

    // 直方图按图缓存：抽样也要扫十几万像素，不能每帧重算。
    const ImageHistogram::Bins& currentImageHistogram() {
        if (imageInfoHistogramReady)
            return imageInfoHistogramCache;
        imageInfoHistogramReady = true;
        imageInfoHistogramCache = {};

        const cv::Mat* image = primaryFrameOf(curPar.imageAssetPtr.get());
        if (!image || image->empty() || image->cols <= 0 || image->rows <= 0)
            return imageInfoHistogramCache;

        // 统一换成 8 位 BGR/BGRA 再统计：16 位和浮点图直接按 uchar 读会全错。
        cv::Mat sample;
        if (image->depth() == CV_8U)
            sample = *image;
        else if (image->depth() == CV_16U)
            image->convertTo(sample, CV_8U, 1.0 / 257.0);
        else if (image->depth() == CV_32F || image->depth() == CV_64F)
            image->convertTo(sample, CV_8U, 255.0);
        else
            image->convertTo(sample, CV_8U);

        imageInfoHistogramCache = ImageHistogram::accumulateFrom(
            sample.cols, sample.rows, sample.channels(),
            [&sample](int y) { return sample.ptr<uint8_t>(y); });
        return imageInfoHistogramCache;
    }

    // 面板里的直方图。三条通道曲线叠加 + 一条亮度轮廓。
    //
    // 用叠加的半透明填充而不是三张并排的小图：并排每张只剩几十像素宽，
    // 形状根本看不出来。叠加还能直接看出偏色——某个通道单独贴右边就是过曝。
    void drawHistogramBlock(cv::Mat& canvas, const cv::Rect& area,
        const ImageInfoPalette& palette) {
        if (area.width <= 8 || area.height <= 8)
            return;
        // 区块可能被滚动到可视区之外，裁掉越界部分再画
        const cv::Rect clipped = area & cv::Rect(0, 0, canvas.cols, canvas.rows);
        if (clipped.width <= 8 || clipped.height <= 8)
            return;

        const auto& bins = currentImageHistogram();
        if (bins.empty())
            return;

        // 底板：比面板底色再深/浅一档，让曲线有个可辨的画布
        cv::Mat plot(clipped.height, clipped.width, CV_8UC4,
            jarkUtils::to_cv_scalar(imageInfoUsesLightPalette() ? 0x30000000u : 0x40FFFFFFu));

        struct Curve {
            const std::array<uint32_t, ImageHistogram::HISTOGRAM_BINS>* channel;
            uint32_t color;
        };
        // 亮度放最底层当背景轮廓，RGB 叠在上面
        const std::array<Curve, 4> curves{
            Curve{ &bins.luma,  imageInfoUsesLightPalette() ? 0x59303030u : 0x59D0D0D0u },
            Curve{ &bins.blue,  0x8C5A8CFFu },
            Curve{ &bins.green, 0x8C5ACD5Au },
            Curve{ &bins.red,   0x8C5A5AFFu },
        };

        for (const auto& curve : curves) {
            const auto heights = ImageHistogram::normalize(*curve.channel, clipped.height);
            const auto columns = ImageHistogram::resampleToWidth(heights, clipped.width);
            const auto color = jarkUtils::to_cv_scalar(curve.color);
            for (int x = 0; x < clipped.width; ++x) {
                const int barHeight = std::clamp(columns[x], 0, clipped.height);
                if (barHeight <= 0)
                    continue;
                // 半透明叠加：直接 rectangle 会互相覆盖，看不出通道重合处
                for (int y = clipped.height - barHeight; y < clipped.height; ++y) {
                    auto& pixel = plot.at<cv::Vec4b>(y, x);
                    const int alpha = static_cast<int>(color[3]);
                    for (int c = 0; c < 3; ++c) {
                        pixel[c] = static_cast<uint8_t>(
                            (static_cast<int>(color[c]) * alpha +
                             static_cast<int>(pixel[c]) * (255 - alpha) + 127) / 255);
                    }
                    pixel[3] = 255;
                }
            }
        }

        cv::rectangle(plot, { 0, 0, plot.cols - 1, plot.rows - 1 },
            jarkUtils::to_cv_scalar(palette.border), 1);
        jarkUtils::overlayImg(canvas, plot, clipped.x, clipped.y);
    }

    void drawImageInfoCard(cv::Mat& canvas, ImageInfoPresentation::Mode mode) {
        imageInfoPanelRect = {};
        imageInfoCloseRect = {};
        imageInfoContentHeight = 0;
        imageInfoViewportHeight = 0;
        if (canvas.cols < 160 || canvas.rows < 160)
            return;

        const auto& model = currentImageInfoModel();
        const bool chinese = isChineseUI();
        const bool compact = mode == ImageInfoPresentation::Mode::Compact;
        const auto rows = compact ?
            ImageInfoPresentation::compactRows(model, GlobalVar::settingParameter.UI_LANG) :
            model.basic;
        const UINT dpi = m_hWnd ? GetDpiForWindow(m_hWnd) : 96;
        const auto scaled = [dpi](int logical) {
            return TextRenderingPolicy::scaledPixelSize(logical, dpi);
            };
        const int logicalPadding = compact ? ImageInfoPresentation::LOGICAL_COMPACT_PADDING :
            ImageInfoPresentation::LOGICAL_FULL_PADDING;
        const int margin = scaled(compact ? 12 : 16);
        const int padding = scaled(logicalPadding);
        const int fontSize = scaled(ImageInfoPresentation::LOGICAL_FONT_SIZE);
        const int lineHeight = scaled(ImageInfoPresentation::LOGICAL_LINE_HEIGHT);
        const int rowPadding = scaled(ImageInfoPresentation::LOGICAL_ROW_PADDING);
        const int headerHeight = scaled(compact ?
            ImageInfoPresentation::LOGICAL_COMPACT_HEADER_HEIGHT :
            ImageInfoPresentation::LOGICAL_FULL_HEADER_HEIGHT);
        const int sectionHeight = scaled(ImageInfoPresentation::LOGICAL_SECTION_HEIGHT);
        const int footerHeight = scaled(ImageInfoPresentation::LOGICAL_FOOTER_HEIGHT);
        const int labelWidth = scaled(compact ? ImageInfoPresentation::LOGICAL_COMPACT_LABEL_WIDTH :
            ImageInfoPresentation::LOGICAL_FULL_LABEL_WIDTH);
        const int panelWidth = std::min(scaled(compact ?
            ImageInfoPresentation::LOGICAL_COMPACT_PANEL_WIDTH :
            ImageInfoPresentation::LOGICAL_FULL_PANEL_WIDTH),
            canvas.cols - margin * 2);
        const int valueWidth = std::max(fontSize, panelWidth - padding * 2 - labelWidth - scaled(12));
        const int maxUnits = std::max(1, valueWidth * 17 /
            (std::max(1, fontSize) * 10));
        const auto rowHeight = [&](const ImageInfoPresentation::Row& row) {
            return static_cast<int>(ImageInfoPresentation::wrapUtf8(row.value, maxUnits).size()) *
                lineHeight + rowPadding * 2;
            };

        // 直方图只在完整面板里出现：紧凑面板本来就窄，再塞一块图会把字挤没。
        // 也可以在设置里关掉——纯色截图之类的场景它没有信息量。
        const bool showHistogram =
            ViewerOptions::infoHistogramEnabled(GlobalVar::settingParameter.reserve) &&
            !currentImageHistogram().empty();
        const int histogramHeight = scaled(ImageHistogram::LOGICAL_HEIGHT);
        const int histogramBlockHeight = showHistogram ?
            sectionHeight + histogramHeight + scaled(8) : 0;

        int contentHeight = compact ? 0 : sectionHeight;
        for (const auto& row : rows)
            contentHeight += rowHeight(row);
        contentHeight += histogramBlockHeight;
        if (!compact && !model.details.empty()) {
            contentHeight += 1 + sectionHeight;
            for (const auto& row : model.details)
                contentHeight += rowHeight(row);
        }

        const int availableHeight = canvas.rows - margin * 2;
        const int maxPanelHeight = ImageInfoPresentation::maxPanelHeight(mode, availableHeight,
            scaled(ImageInfoPresentation::LOGICAL_COMPACT_MAX_HEIGHT));
        const int panelHeight = std::min(maxPanelHeight, headerHeight + contentHeight + footerHeight);
        if (panelWidth <= 0 || panelHeight <= headerHeight + footerHeight)
            return;
        const int panelY = compact ? margin : canvas.rows - margin - panelHeight;
        const cv::Rect panel{ margin, panelY, panelWidth, panelHeight };
        const bool light = imageInfoUsesLightPalette();
        const auto palette = imageInfoPalette(light);
        drawInfoPanelBackdrop(canvas, panel, scaled(compact ? 12 : 14), palette);

        imageInfoPanelRect = panel;
        imageInfoCloseRect = {
            panel.x + panel.width - padding - scaled(20),
            panel.y + (headerHeight - scaled(20)) / 2,
            scaled(20), scaled(20)
        };

        textDrawer.setSize(fontSize);
        const int iconSize = scaled(14);
        const cv::Point iconCenter{ panel.x + padding + iconSize / 2,
            panel.y + headerHeight / 2 };
        cv::circle(canvas, iconCenter, iconSize / 2,
            jarkUtils::to_cv_scalar(palette.accent), 1, cv::LINE_AA);
        textDrawer.putAlignCenter(canvas,
            { iconCenter.x - iconSize / 2, iconCenter.y - iconSize / 2, iconSize, iconSize },
            "i", palette.accent);
        textDrawer.putAlignLeft(canvas,
            { panel.x + padding + iconSize + scaled(8), panel.y,
                panel.width - padding * 2 - iconSize - scaled(36), headerHeight },
            tr("图像信息", "Image information", "影像資訊"),
            palette.primary);
        cv::line(canvas,
            { imageInfoCloseRect.x + scaled(5), imageInfoCloseRect.y + scaled(5) },
            { imageInfoCloseRect.x + imageInfoCloseRect.width - scaled(5),
                imageInfoCloseRect.y + imageInfoCloseRect.height - scaled(5) },
            jarkUtils::to_cv_scalar(palette.muted), 1, cv::LINE_AA);
        cv::line(canvas,
            { imageInfoCloseRect.x + imageInfoCloseRect.width - scaled(5), imageInfoCloseRect.y + scaled(5) },
            { imageInfoCloseRect.x + scaled(5),
                imageInfoCloseRect.y + imageInfoCloseRect.height - scaled(5) },
            jarkUtils::to_cv_scalar(palette.muted), 1, cv::LINE_AA);
        cv::line(canvas, { panel.x, panel.y + headerHeight },
            { panel.x + panel.width, panel.y + headerHeight },
            jarkUtils::to_cv_scalar(palette.border), 1);

        const cv::Rect contentRect{ panel.x, panel.y + headerHeight,
            panel.width, panel.height - headerHeight - footerHeight };
        imageInfoContentHeight = contentHeight;
        imageInfoViewportHeight = contentRect.height;
        imageInfoScrollOffset = ImageInfoPresentation::clampScrollOffset(
            contentHeight, contentRect.height, imageInfoScrollOffset);
        cv::Mat contentCanvas = canvas(contentRect);
        int y = -imageInfoScrollOffset;

        const auto drawSectionLabel = [&](const char* title) {
            textDrawer.putWrappedLeft(contentCanvas,
                { padding, y + (sectionHeight - lineHeight) / 2,
                    contentRect.width - padding * 2, lineHeight },
                title, palette.accent);
            y += sectionHeight;
            };
        const auto drawRows = [&](const std::vector<ImageInfoPresentation::Row>& sectionRows) {
            for (const auto& row : sectionRows) {
                const auto lines = ImageInfoPresentation::wrapUtf8(row.value, maxUnits);
                const std::string wrapped = ImageInfoPresentation::joinWrappedLines(lines);
                const int height = static_cast<int>(lines.size()) * lineHeight + rowPadding * 2;
                textDrawer.putWrappedLeft(contentCanvas,
                    { padding, y + rowPadding, labelWidth, lineHeight },
                    row.label.c_str(), palette.muted);
                textDrawer.putWrappedLeft(contentCanvas,
                    { padding + labelWidth + scaled(12), y + rowPadding,
                        valueWidth, static_cast<int>(lines.size()) * lineHeight },
                    wrapped.c_str(), palette.secondary);
                if (y + height >= 0 && y + height < contentRect.height) {
                    cv::line(contentCanvas, { padding, y + height - 1 },
                        { contentRect.width - padding, y + height - 1 },
                        jarkUtils::to_cv_scalar(palette.border), 1);
                }
                y += height;
            }
            };

        if (compact) {
            drawRows(rows);
        }
        else {
            drawSectionLabel(tr("基本信息", "BASIC INFORMATION", "基本資訊"));
            drawRows(rows);
            if (showHistogram) {
                drawSectionLabel(tr("直方图", "HISTOGRAM", "直方圖"));
                drawHistogramBlock(contentCanvas,
                    { padding, y, contentRect.width - padding * 2, histogramHeight },
                    palette);
                y += histogramHeight + scaled(8);
            }
            if (!model.details.empty()) {
                cv::line(contentCanvas, { padding, y },
                    { contentRect.width - padding, y },
                    jarkUtils::to_cv_scalar(palette.border), 1);
                ++y;
                drawSectionLabel(tr("照片信息", "PHOTO METADATA", "照片資訊"));
                drawRows(model.details);
            }
        }

        if (contentHeight > contentRect.height) {
            const int trackWidth = std::max(2, scaled(3));
            const int trackX = panel.x + panel.width - scaled(7);
            const int thumbHeight = std::max(scaled(24),
                contentRect.height * contentRect.height / contentHeight);
            const int maxScroll = std::max(1, contentHeight - contentRect.height);
            const int thumbY = contentRect.y +
                (contentRect.height - thumbHeight) * imageInfoScrollOffset / maxScroll;
            cv::rectangle(canvas, { trackX, thumbY, trackWidth, thumbHeight },
                jarkUtils::to_cv_scalar(palette.muted), -1, cv::LINE_AA);
        }

    }

    void drawExifInfo(cv::Mat& canvas) {
        if (!showExif) {
            imageInfoPanelRect = {};
            imageInfoCloseRect = {};
            return;
        }
        if(GlobalVar::settingParameter.reserve[ViewerOptions::INFO_TEXT_ONLY]){
            imageInfoPanelRect={};imageInfoCloseRect={};
            const int dpi=overlayDpi(),font=MulDiv(14,dpi,96),line=MulDiv(24,dpi,96),margin=MulDiv(16,dpi,96);
            textDrawer.setSize(font);int y=margin+FullscreenInfoBar::badgeTopOffset(fullscreenInfoBarVisible(),dpi);
            for(const auto& value:ImageInfoPresentation::textOnlyRows(currentImageInfoModel())){
                if(!value.empty()){const cv::Rect r{margin,y,std::max(1,canvas.cols-margin*2),line};
                    textDrawer.putAlignLeft(canvas,{r.x+1,r.y+1,r.width,r.height},value.c_str(),0xFF000000u);
                    textDrawer.putAlignLeft(canvas,r,value.c_str(),0xFFFFFFFFu);}
                y+=line;
            }
            return;
        }
        drawImageInfoCard(canvas, ImageInfoPresentation::Mode::Full);
    }

    static cv::Mat roundedSurface(int width, int height, int radius,
        uint32_t fill, uint32_t border = 0) {
        cv::Mat surface(height, width, CV_8UC4, cv::Scalar(0, 0, 0, 0));
        radius = std::clamp(radius, 1, std::min(width, height) / 2);
        const auto fillColor = jarkUtils::to_cv_scalar(fill);
        cv::rectangle(surface, { radius, 0, width - radius * 2, height }, fillColor, -1, cv::LINE_AA);
        cv::rectangle(surface, { 0, radius, width, height - radius * 2 }, fillColor, -1, cv::LINE_AA);
        cv::circle(surface, { radius, radius }, radius, fillColor, -1, cv::LINE_AA);
        cv::circle(surface, { width - radius - 1, radius }, radius, fillColor, -1, cv::LINE_AA);
        cv::circle(surface, { radius, height - radius - 1 }, radius, fillColor, -1, cv::LINE_AA);
        cv::circle(surface, { width - radius - 1, height - radius - 1 }, radius, fillColor, -1, cv::LINE_AA);
        if (border != 0)
            cv::rectangle(surface, { 0, 0, width - 1, height - 1 },
                jarkUtils::to_cv_scalar(border), 1, cv::LINE_AA);
        return surface;
    }

    static cv::Rect toCvRect(const OverlayLayout::Rect& rect) {
        return { rect.x, rect.y, rect.width, rect.height };
    }

    void drawOverlayIcon(cv::Mat& canvas, const cv::Mat& source,
        const OverlayLayout::Rect& target, uint32_t tint = 0,
        bool compactControl = false) {
        if (source.empty() || target.width <= 0 || target.height <= 0)
            return;
        const int iconSize = OverlayLayout::toolbarIconSize(
            canvas.cols, target, compactControl, overlayDpi());
        cv::Mat icon;
        if (source.cols == iconSize && source.rows == iconSize)
            icon = source;
        else
            cv::resize(source, icon, { iconSize, iconSize }, 0, 0, cv::INTER_AREA);
        if (tint != 0) {
            icon = icon.clone();
            intUnion tintColor{ tint };
            for (int y = 0; y < icon.rows; ++y) {
                auto* row = icon.ptr<intUnion>(y);
                for (int x = 0; x < icon.cols; ++x) {
                    if (row[x][3] == 0)
                        continue;
                    row[x][0] = tintColor[0];
                    row[x][1] = tintColor[1];
                    row[x][2] = tintColor[2];
                }
            }
        }
        jarkUtils::overlayImg(canvas, icon,
            target.x + (target.width - icon.cols) / 2,
            target.y + (target.height - icon.rows) / 2);
    }

    // 悬停提示的计时状态（TooltipPolicy.h）。按钮用 CursorPos 区分，阅读开关另给一个键。
    static constexpr int READER_TOGGLE_TOOLTIP_KEY = 100000;
    int tooltipKey = -1;
    std::chrono::steady_clock::time_point tooltipHoverStart{}, tooltipLastVisible{};
    bool tooltipQuick = false, tooltipSuppressed = false, tooltipVisible = false;

    int currentTooltipKey() const {
        if (readerToggleHovered) return READER_TOGGLE_TOOLTIP_KEY;
        return toolbarTooltip() ? static_cast<int>(cursorPos) : -1;
    }

    // 每帧调一次：换了按钮就重新计时；算出这一帧该不该显示。
    void updateTooltipVisibility() {
        const auto now = std::chrono::steady_clock::now();
        const int key = currentTooltipKey();
        if (key != tooltipKey) {
            const bool shownBefore = tooltipLastVisible != std::chrono::steady_clock::time_point{};
            tooltipQuick = TooltipPolicy::quickReshow(
                std::chrono::duration<double, std::milli>(now - tooltipLastVisible).count(), shownBefore);
            tooltipKey = key;
            tooltipHoverStart = now;
            tooltipSuppressed = false;
        }
        tooltipVisible = key >= 0 && TooltipPolicy::visible(
            std::chrono::duration<double, std::milli>(now - tooltipHoverStart).count(), tooltipSuppressed, tooltipQuick);
        if (tooltipVisible) tooltipLastVisible = now;
    }

    const char* toolbarTooltip() const {
        const bool chinese = isChineseUI();
        switch (cursorPos) {
        case CursorPos::toolbarPrevious: return tr("上一张", "Previous", "上一張");
        case CursorPos::toolbarPlayPause: return slideshowPlaying ?
            (tr("暂停播放", "Pause slideshow", "暫停播放")) :
            (tr("播放幻灯片", "Play slideshow", "播放投影片"));
        case CursorPos::toolbarNext: return tr("下一张", "Next", "下一張");
        case CursorPos::toolbarRotateLeft: return tr("左旋转 90°", "Rotate left", "左旋轉 90°");
        case CursorPos::toolbarRotateRight: return tr("右旋转 90°", "Rotate right", "右旋轉 90°");
        case CursorPos::toolbarFlipHorizontal: return tr("左右镜像", "Flip horizontal", "左右鏡像");
        case CursorPos::toolbarFlipVertical: return tr("上下镜像", "Flip vertical", "上下鏡像");
        case CursorPos::toolbarZoomFit: return tr("适应窗口", "Fit to window", "適應視窗");
        case CursorPos::toolbarFitImage: return tr("适应图片", "Fit window to image", "適應圖片");
        case CursorPos::toolbarZoomActual: return tr("实际大小 (1:1)", "Actual size (1:1)", "實際大小 (1:1)");
        case CursorPos::toolbarFullscreen: return presentationMode ?
            (tr("退出沉浸", "Exit immersive", "退出沉浸")) : (tr("沉浸显示", "Immersive view", "沉浸顯示"));
        case CursorPos::toolbarSetting: return tr("设置", "Settings", "設定");
        case CursorPos::toolbarZoomOut: return tr("缩小", "Zoom out", "縮小");
        case CursorPos::toolbarZoomText: return tr("输入缩放倍率", "Enter zoom percentage", "輸入縮放倍率");
        case CursorPos::toolbarZoomIn: return tr("放大", "Zoom in", "放大");
        case CursorPos::toolbarScreenPicker: return tr("取色（左键取色，右键颜色面板）", "Pick color (left: pick; right: color panel)", "取色（左鍵取色，右鍵色彩面板）");
        default: return nullptr;
        }
    }

    void drawToolbarButton(cv::Mat& canvas, const OverlayLayout::Rect& rect,
        const cv::Mat& icon, CursorPos expectedCursor, bool active = false,
        bool danger = false, bool compactControl = false) {
        const bool hovered = cursorPos == expectedCursor;
        if (hovered || active) {
            const uint32_t background = active ? 0x383B82F6u :
                (danger ? 0x1FEF4444u : 0x12FFFFFFu);
            auto surface = roundedSurface(rect.width, rect.height,
                std::max(4, rect.width / 3), background);
            jarkUtils::overlayImg(canvas, surface, rect.x, rect.y);
        }
        drawOverlayIcon(canvas, icon, rect, active ? 0xFF60A5FAu : 0,
            compactControl);
        if (active) {
            cv::circle(canvas, { rect.x + rect.width / 2, rect.y + rect.height - 4 },
                2, jarkUtils::to_cv_scalar(0xFF60A5FAu), -1, cv::LINE_AA);
        }
    }

    void drawViewerToolbar(cv::Mat& canvas) {
        if(CanBrowseLayers()){
            const auto r=OverlayLayout::layerButtonRect(canvas.cols,canvas.rows,overlayDpi());
            const bool hover=r.contains(mousePos.x,mousePos.y);
            const auto surface=roundedSurface(r.width,r.height,std::max(2,r.height/5),hover?0xEF395A88u:0xD10D0F14u);
            jarkUtils::overlayImg(canvas,surface,r.x,r.y);
            textDrawer.setSize(std::max(10,r.height/2));
            textDrawer.putAlignCenter(canvas,toCvRect(r),tr("图层","Layers","圖層"),0xFFFFFFFFu);
        }
        const auto toolbar = OverlayLayout::toolbarRect(canvas.cols, canvas.rows, overlayDpi());
        auto pill = roundedSurface(toolbar.width, toolbar.height,
            std::max(8, toolbar.height / 3), 0xD10D0F14u, OverlayLayout::TOOLBAR_BORDER);
        jarkUtils::overlayImg(canvas, pill, toolbar.x, toolbar.y);

        const int scale = OverlayLayout::toolbarScale(canvas.cols, overlayDpi());
        for (const int baseX : OverlayLayout::TOOLBAR_SEPARATORS) {
            const int x = toolbar.x + OverlayLayout::scaled(
                OverlayLayout::BASE_TOOLBAR_PADDING + baseX, scale);
            const int half = OverlayLayout::scaled(10, scale);
            cv::line(canvas, { x, toolbar.y + toolbar.height / 2 - half },
                { x, toolbar.y + toolbar.height / 2 + half },
                jarkUtils::to_cv_scalar(HintLayout::SEPARATOR_COLOR), 1, cv::LINE_AA);
        }

        drawToolbarButton(canvas, OverlayLayout::settingsRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.setting, CursorPos::toolbarSetting);
        drawToolbarButton(canvas, OverlayLayout::rotateLeftRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.leftRotate, CursorPos::toolbarRotateLeft);
        drawToolbarButton(canvas, OverlayLayout::rotateRightRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.rightRotate, CursorPos::toolbarRotateRight);
        drawToolbarButton(canvas, OverlayLayout::flipHorizontalRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.flipHorizontal, CursorPos::toolbarFlipHorizontal, curPar.flipHorizontal);
        drawToolbarButton(canvas, OverlayLayout::flipVerticalRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.flipVertical, CursorPos::toolbarFlipVertical, curPar.flipVertical);

        drawToolbarButton(canvas, OverlayLayout::toolbarPreviousRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.leftArrow, CursorPos::toolbarPrevious);
        drawToolbarButton(canvas, OverlayLayout::toolbarPlayPauseRect(canvas.cols, canvas.rows, overlayDpi()),
            slideshowPlaying ? extraUIRes.pause : extraUIRes.play,
            CursorPos::toolbarPlayPause, slideshowPlaying);
        drawToolbarButton(canvas, OverlayLayout::toolbarNextRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.rightArrow, CursorPos::toolbarNext);

        // 高亮判定改成按当前缩放比对，不再看缓存索引——索引会因为 zoomList 重建而指偏。
        drawToolbarButton(canvas, OverlayLayout::zoomFitRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.fitWindow, CursorPos::toolbarZoomFit,
            curPar.zoomTarget == curPar.fitWindowZoom(fitBox().width, fitBox().height));
        drawToolbarButton(canvas, OverlayLayout::fitImageRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.fitImage, CursorPos::toolbarFitImage);
        drawToolbarButton(canvas, OverlayLayout::zoomActualRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.actualSize, CursorPos::toolbarZoomActual,
            curPar.zoomTarget == curPar.ZOOM_BASE);
        drawToolbarButton(canvas, OverlayLayout::fullscreenRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.fullscreen, CursorPos::toolbarFullscreen, presentationMode);
        drawToolbarButton(canvas, OverlayLayout::zoomOutRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.zoomOut, CursorPos::toolbarZoomOut, false, false, true);
        drawToolbarButton(canvas, OverlayLayout::zoomInRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.zoomIn, CursorPos::toolbarZoomIn, false, false, true);
        drawToolbarButton(canvas, OverlayLayout::screenPickerRect(canvas.cols, canvas.rows, overlayDpi()),
            extraUIRes.screenPicker, CursorPos::toolbarScreenPicker);

        const auto zoomTextLayout = OverlayLayout::zoomTextRect(canvas.cols, canvas.rows, overlayDpi());
        if (zoomTextEditing) {
            auto editSurface = roundedSurface(zoomTextLayout.width, zoomTextLayout.height,
                std::max(4, zoomTextLayout.height / 4), 0x263B82F6u);
            jarkUtils::overlayImg(canvas, editSurface, zoomTextLayout.x, zoomTextLayout.y);
            cv::line(canvas,
                { zoomTextLayout.x + 4, zoomTextLayout.y + zoomTextLayout.height - 1 },
                { zoomTextLayout.x + zoomTextLayout.width - 5,
                  zoomTextLayout.y + zoomTextLayout.height - 1 },
                jarkUtils::to_cv_scalar(0xFF60A5FAu), 1, cv::LINE_AA);
        }

        // 文字跟着工具栏一起按 DPI 缩放，否则放大后的工具栏里挤着一行小字。
        textDrawer.setSize(OverlayLayout::scaled(OverlayLayout::TOOLBAR_TEXT_SIZE, scale));
        const std::string zoomText = zoomTextEditing ?
            std::format("{}%", zoomEditText) :
            std::format("{}%", curPar.displayZoomPercent());
        const auto zoomTextRect = toCvRect(zoomTextLayout);
        textDrawer.putAlignCenter(canvas, zoomTextRect,
            zoomText.c_str(), zoomTextEditing ? 0xFFFFFFFFu : 0xFFDDE1E9u);
        if (!zoomTextEditing && OverlayLayout::TOOLBAR_TEXT_BOLD_OFFSET > 0) {
            auto boldRect = zoomTextRect;
            boldRect.x += OverlayLayout::TOOLBAR_TEXT_BOLD_OFFSET;
            textDrawer.putAlignCenter(canvas, boldRect,
                zoomText.c_str(), 0xBFDDE1E9u);
        }

        const char* tooltip = tooltipVisible ? toolbarTooltip() : nullptr;
        if (tooltip) {
            textDrawer.setSize(HintLayout::scale(TooltipPolicy::TEXT_SIZE, overlayDpi()));
            OverlayLayout::Rect hovered{};
            switch (cursorPos) {
            case CursorPos::toolbarPrevious: hovered = OverlayLayout::toolbarPreviousRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarPlayPause: hovered = OverlayLayout::toolbarPlayPauseRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarNext: hovered = OverlayLayout::toolbarNextRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarRotateLeft: hovered = OverlayLayout::rotateLeftRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarRotateRight: hovered = OverlayLayout::rotateRightRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarFlipHorizontal: hovered = OverlayLayout::flipHorizontalRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarFlipVertical: hovered = OverlayLayout::flipVerticalRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarZoomFit: hovered = OverlayLayout::zoomFitRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarFitImage: hovered = OverlayLayout::fitImageRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarZoomActual: hovered = OverlayLayout::zoomActualRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarFullscreen: hovered = OverlayLayout::fullscreenRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarSetting: hovered = OverlayLayout::settingsRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarZoomOut: hovered = OverlayLayout::zoomOutRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarZoomText: hovered = OverlayLayout::zoomTextRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarZoomIn: hovered = OverlayLayout::zoomInRect(canvas.cols, canvas.rows, overlayDpi()); break;
            case CursorPos::toolbarScreenPicker: hovered = OverlayLayout::screenPickerRect(canvas.cols, canvas.rows, overlayDpi()); break;
            default: break;
            }
            const auto hint = HintLayout::tooltip(canvas.cols, canvas.rows,
                hovered.x + hovered.width / 2, toolbar.y,
                textDrawer.measureWidth(tooltip, true), textDrawer.getSize(), overlayDpi());
            auto surface = roundedSurface(hint.width, hint.height, HintLayout::scale(7, overlayDpi()),
                0xE6000000u, 0x1AFFFFFFu);
            jarkUtils::overlayImg(canvas, surface, hint.x, hint.y);
            textDrawer.putAlignCenter(canvas,
                { hint.x, hint.y, hint.width, hint.height }, tooltip, 0xFFE8EAF0u);
        }
    }

    // 顶部中央的静态标记：真图还在后台解码。
    // 显示模糊预览时尤其需要它——没有标记的话，那张图看上去就只是画质差，
    // 用户无从判断还要不要等。刻意不做动画：解码没有进度回调，动起来只是装样子。
    void drawLoadingBadge(cv::Mat& canvas) {
        if (pendingImagePath.empty())
            return;

        const int dpi = overlayDpi();
        const auto scale = [dpi](int value) { return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI); };

        // 有预览图时说明「原图」还在路上；没有预览时只能说「正在加载」。
        // 倒计时数字按图片尺寸估出来（见 DecodeEstimate.h），解码没有进度回调。
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - loadingStartedAt).count();
        const std::string label = LoadingBadge::compose(
            getUIString(showingPreview() ? 72 : 71),
            imgDB.estimatedDecodeMs(pendingImagePath), elapsedMs);

        const char* text = label.c_str();
        textDrawer.setSize(TextRenderingPolicy::scaledPixelSize(
            TextRenderingPolicy::LOGICAL_FONT_SIZE, static_cast<uint32_t>(dpi)));
        const int width = std::min(canvas.cols - scale(16),
            std::max(scale(96), textDrawer.measureWidth(text, true) + scale(26)));
        const int height = scale(28);
        if (canvas.cols < width + scale(16) || canvas.rows < height * 3)
            return;

        const int x = (canvas.cols - width) / 2;
        const int y = scale(14);
        auto surface = roundedSurface(width, height, scale(7), 0xE6000000u, 0x1AFFFFFFu);
        jarkUtils::overlayImg(canvas, surface, x, y);

        textDrawer.setSize(TextRenderingPolicy::scaledPixelSize(
            TextRenderingPolicy::LOGICAL_FONT_SIZE, static_cast<uint32_t>(dpi)));
        textDrawer.putAlignCenter(canvas, { x, y, width, height }, text, 0xFFE8EAF0u);
    }

    // 复制 / 移动 / 无确认删除共用的顶部 Toast。样式与「正在加载」标记一致；
    // 两个同时出现时让到下面一行，不互相压住。
    void drawToast(cv::Mat& canvas) {
        if (toastMessage.empty())
            return;
        if (std::chrono::steady_clock::now() >= toastUntil) {
            // 生命周期只由 DrawScene 更新并安排刷新。若绘制刚好跨过到期时刻，
            // 在此清空会让下一帧误以为无需刷新，留下上一帧的提示。
            return;
        }

        const int dpi = overlayDpi();
        const auto scale = [dpi](int value) { return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI); };

        textDrawer.setSize(TextRenderingPolicy::scaledPixelSize(
            TextRenderingPolicy::LOGICAL_FONT_SIZE, static_cast<uint32_t>(dpi)));
        if (toastTextCanvasWidth != canvas.cols || toastTextDpi != dpi) {
            const auto measure = [this](const std::wstring& value) {
                return textDrawer.measureWidth(jarkUtils::wstringToUtf8(value).c_str(), true);
            };
            const int maxTextWidth = std::min(canvas.cols - scale(16), scale(560)) - 2 * scale(13);
            toastText = jarkUtils::wstringToUtf8(
                OperationToast::fitText(toastMessage, maxTextWidth, measure));
            toastTextWidth = textDrawer.measureWidth(toastText.c_str(), true);
            toastTextCanvasWidth = canvas.cols;
            toastTextDpi = dpi;
        }

        const auto rect = OperationToast::place(canvas.cols, canvas.rows, dpi,
            toastTextWidth, !pendingImagePath.empty());
        if (rect.empty())
            return;

        auto surface = roundedSurface(rect.width, rect.height, scale(7), 0xE6103A1Fu, 0x3F4ADE80u);
        jarkUtils::overlayImg(canvas, surface, rect.x, rect.y);

        const int padding = scale(13);
        textDrawer.putAlignCenter(canvas,
            { rect.x + padding, rect.y, rect.width - padding * 2, rect.height },
            toastText.c_str(), 0xFFE8F7EDu);
    }

    // 当前图片在画布上的显示区域，与 drawCanvas 的定位算法一致
    LivePhotoBadge::Rect currentImageRectOnCanvas(const cv::Mat& canvas) const {
        const bool upright = curPar.rotation == 0 || curPar.rotation == 2;
        const int srcW = upright ? curPar.width : curPar.height;
        const int srcH = upright ? curPar.height : curPar.width;
        const double renderedW = (double)srcW * curPar.zoomCur / curPar.ZOOM_BASE;
        const double renderedH = (double)srcH * curPar.zoomCur / curPar.ZOOM_BASE;
        return {
            curPar.slideCur.x + (int)std::round((canvas.cols - renderedW) / 2.0),
            curPar.slideCur.y + (int)std::round((canvas.rows - renderedH) / 2.0),
            (int)std::round(renderedW),
            (int)std::round(renderedH),
        };
    }

    // 实况照片左上角的「实况」标记：仿 macOS 的同心圆图标加文字，半透明胶囊底。
    // 位置记进 liveBadgeRect，鼠标移入即连同声音播放。
    // 全屏和沉浸预览没有标题栏，把标题那一行画在画面左上角。
    // 普通窗口有标题栏，不重复显示。
    bool fullscreenInfoBarVisible() const {
        return ViewerOptions::fullscreenInfoBar(GlobalVar::settingParameter.reserve) &&
            (presentationMode || jarkUtils::IsFullScreen(m_hWnd));
    }

    // 量文字宽度要建字体、建 DC、跑一次 DrawText，逐帧做太贵（实测拖慢到按键都来不及
    // 处理）。标题和 DPI 不变时结果也不会变，缓存住即可。
    std::wstring infoBarMeasuredTitle;
    std::string infoBarUtf8Title;
    int infoBarMeasuredDpi = 0;
    int infoBarMeasuredCanvas = 0;
    int infoBarTextWidth = 0;

    void drawFullscreenInfoBar(cv::Mat& canvas) {
        if (!fullscreenInfoBarVisible() || currentTitleText.empty())
            return;

        const int dpi = overlayDpi();
        textDrawer.setSize(TextRenderingPolicy::scaledPixelSize(
            TextRenderingPolicy::LOGICAL_FONT_SIZE, static_cast<uint32_t>(dpi)));
        if (infoBarMeasuredTitle != currentTitleText || infoBarMeasuredDpi != dpi || infoBarMeasuredCanvas != canvas.cols) {
            // 放不下时把文件名中间省略（保留开头和扩展名），序号、尺寸、倍率始终完整显示
            const int maxText = FullscreenInfoBar::maxTextWidth(canvas.cols, dpi);
            const auto widthOf = [&](const std::wstring& text) {
                const auto utf8 = jarkUtils::wstringToUtf8(text);
                const int measured = textDrawer.measureWidth(utf8.c_str());
                return measured > 0 ? FullscreenInfoBar::measuredTextWidth(measured, dpi) : static_cast<int>(text.size()) * 8;
            };
            std::wstring shown = currentTitleText;
            int width = widthOf(shown);
            const std::wstring name = hasCurrentImagePath() ?
                std::filesystem::path(imgFileList[curFileIdx]).filename().wstring() : std::wstring{};
            if (width > maxText && name.size() > 6) {
                std::size_t lo = 4, hi = name.size() - 1;   // 二分：能放下的最多保留字符数
                std::wstring best = FullscreenInfoBar::shortenFileName(currentTitleText, name, lo);
                while (lo <= hi) {
                    const std::size_t mid = (lo + hi) / 2;
                    auto candidate = FullscreenInfoBar::shortenFileName(currentTitleText, name, mid);
                    if (widthOf(candidate) <= maxText) { best = std::move(candidate); lo = mid + 1; }
                    else { if (mid == 0) break; hi = mid - 1; }
                }
                shown = best;
                width = widthOf(shown);
            }
            infoBarUtf8Title = jarkUtils::wstringToUtf8(shown);
            infoBarTextWidth = width;
            infoBarMeasuredTitle = currentTitleText;
            infoBarMeasuredDpi = dpi;
            infoBarMeasuredCanvas = canvas.cols;
        }
        const std::string& utf8Title = infoBarUtf8Title;
        const int textWidth = infoBarTextWidth;
        const auto rect = FullscreenInfoBar::place(canvas.cols, canvas.rows, dpi, textWidth);
        if (rect.empty())
            return;

        auto surface = roundedSurface(rect.width, rect.height, rect.height / 3,
            0x8C000000u, 0x33FFFFFFu);
        jarkUtils::overlayImg(canvas, surface, rect.x, rect.y);
        const int padding = FullscreenInfoBar::scaled(FullscreenInfoBar::LOGICAL_PADDING_X, dpi);
        textDrawer.putAlignLeft(canvas,
            { rect.x + padding, rect.y, rect.width - padding * 2, rect.height },
            utf8Title.c_str(), 0xFFFFFFFFu);
    }

    // 实况图标：实心圆点、细圆环、外圈一圈小点（仿系统相册的实况标识）。
    void drawLiveIcon(cv::Mat& canvas, double centerX, double centerY, int dpi) {
        // 坐标按 1/16 像素定点，小尺寸下也圆润。
        constexpr int SHIFT = 4;
        const auto fixed = [](double value) { return (int)std::lround(value * (1 << SHIFT)); };
        const double unit = dpi / (double)USER_DEFAULT_SCREEN_DPI;
        const cv::Scalar white(255, 255, 255, 255);
        cv::circle(canvas, { fixed(centerX), fixed(centerY) }, fixed(2.1 * unit),
            white, cv::FILLED, cv::LINE_AA, SHIFT);
        cv::circle(canvas, { fixed(centerX), fixed(centerY) }, fixed(4.6 * unit),
            white, std::max(1, (int)std::lround(1.2 * unit)), cv::LINE_AA, SHIFT);
        for (int dot = 0; dot < 16; ++dot) {
            const double angle = dot * CV_PI / 8.0;
            cv::circle(canvas,
                { fixed(centerX + std::cos(angle) * 7.2 * unit), fixed(centerY + std::sin(angle) * 7.2 * unit) },
                fixed(0.75 * unit), white, cv::FILLED, cv::LINE_AA, SHIFT);
        }

    }

    void dismissLayerHint() {
        if (layerHintPath.empty()) return;
        layerHintPath.clear(); layerHintRect = {}; layerHintHovered = false;
        operateQueue.push({ ActionENUM::refresh });
    }

    void updateLayerHint(std::chrono::steady_clock::time_point now) {
        const std::wstring path = hasCurrentImagePath() ? imgFileList[curFileIdx] : L"";
        if (!layerHintPath.empty() && (path != layerHintPath || psdDock.opened() || readingEnabled()))
            dismissLayerHint();
        if (layerHintPath.empty() && !path.empty() && CanBrowseLayers() && !psdDock.opened() &&
            !readingEnabled() && layerHintShown.insert(path).second) {
            layerHintPath = path; layerHintStart = now; layerHintDrawnOpacity = 0;
        }
        if (layerHintPath.empty()) return;
        if (layerHintHovered) layerHintStart = now - std::chrono::milliseconds(LayerHint::hoverElapsed());
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - layerHintStart).count();
        if (LayerHint::finished(elapsed)) dismissLayerHint();
        else if (LayerHint::opacity(elapsed) != layerHintDrawnOpacity) operateQueue.push({ ActionENUM::refresh });
    }

    void drawLayerHint(cv::Mat& canvas) {
        layerHintRect = {};
        if (layerHintPath.empty()) { layerHintDrawnOpacity = 0; return; }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - layerHintStart).count();
        const int opacity = LayerHint::opacity(elapsed);
        layerHintDrawnOpacity = opacity;
        if (opacity <= 0) return;

        const int dpi = overlayDpi();
        const auto S = [dpi](int v) { return LayerHint::scaled(v, dpi); };
        textDrawer.setSize(TextRenderingPolicy::scaledPixelSize(
            TextRenderingPolicy::LOGICAL_FONT_SIZE, static_cast<uint32_t>(dpi)));
        const std::string count = std::to_string(std::max(1, psdCapability.layers()));
        const std::string text = std::string(tr("含 ", "", "含 ")) + count +
            tr(" 个图层 · 点击查看", " layers · Click to view", " 個圖層 · 點擊查看");
        const int textWidth = textDrawer.measureWidth(text.c_str()) + S(2);
        LayerHint::Rect avoid{};
        if (presentationCloseVisible()) {
            const auto close = OverlayLayout::presentationCloseRect(canvas.cols, canvas.rows, dpi);
            avoid = { close.x, close.y, close.width, close.height };
        }
        const auto r = LayerHint::place(canvas.cols, canvas.rows, dpi, textWidth,
            FullscreenInfoBar::badgeTopOffset(fullscreenInfoBarVisible(), dpi), avoid);
        if (r.empty()) return;
        layerHintRect = r;

        // 整体淡入淡出：先在画布上画好，再按不透明度和原来那块混回去。
        const cv::Rect roi(r.x, r.y, r.width, r.height);
        const cv::Mat before = opacity < 255 ? canvas(roi).clone() : cv::Mat();
        auto surface = roundedSurface(r.width, r.height, r.height / 2,
            layerHintHovered ? LayerHint::SURFACE_HOVER_ARGB : LayerHint::SURFACE_ARGB);
        jarkUtils::overlayImg(canvas, surface, r.x, r.y);

        // 图层图标：上面一块菱形，下面一道折线，像两张叠着的纸
        const int pad = S(LayerHint::LOGICAL_PADDING), icon = S(LayerHint::LOGICAL_ICON);
        const int shift = 4, k = 1 << shift;
        const double cx = r.x + pad + icon / 2.0, cy = r.y + r.height / 2.0, half = icon / 2.0;
        const auto P = [k](double x, double y) { return cv::Point(int(std::lround(x * k)), int(std::lround(y * k))); };
        const auto color = jarkUtils::to_cv_scalar(LayerHint::TEXT_ARGB);
        const int stroke = std::max(1, S(1));
        std::vector<cv::Point> top{ P(cx, cy - half * 0.75), P(cx + half, cy - half * 0.25), P(cx, cy + half * 0.25), P(cx - half, cy - half * 0.25) };
        cv::polylines(canvas, top, true, color, stroke, cv::LINE_AA, shift);
        std::vector<cv::Point> under{ P(cx - half, cy + half * 0.2), P(cx, cy + half * 0.7), P(cx + half, cy + half * 0.2) };
        cv::polylines(canvas, under, false, color, stroke, cv::LINE_AA, shift);

        const int textX = r.x + pad + icon + S(LayerHint::LOGICAL_ICON_GAP);
        textDrawer.putAlignCenter(canvas, { textX, r.y, r.x + r.width - pad - textX + S(2), r.height },
            text.c_str(), LayerHint::TEXT_ARGB);

        if (!before.empty()) {
            const double a = opacity / 255.0;
            cv::Mat blended;
            cv::addWeighted(canvas(roi), a, before, 1.0 - a, 0.0, blended);
            blended.copyTo(canvas(roi));
        }
    }

    void drawLivePhotoBadge(cv::Mat& canvas) {
        liveBadgeRect = {};
        const bool rawPreview = curPar.imageAssetPtr && curPar.imageAssetPtr->embeddedRawPreview;
        if (!currentIsLivePhoto() && !rawPreview)
            return;

        const int dpi = overlayDpi();
        const char* label = rawPreview ? tr("RAW 内嵌预览", "Embedded RAW preview", "RAW 內嵌預覽") : getUIString(82);
        textDrawer.setSize(TextRenderingPolicy::scaledPixelSize(
            TextRenderingPolicy::LOGICAL_FONT_SIZE, static_cast<uint32_t>(dpi)));
        // 按实际字形量出文字宽度（物理像素），换回逻辑像素交给布局；量不出来才按字符估算。
        // 多留 2 个逻辑像素：换算舍入后若刚好差一点，DrawText 会把文字截成省略号。
        const int measuredWidth = textDrawer.measureWidth(label);
        const int labelWidth = measuredWidth > 0 ?
            MulDiv(measuredWidth, USER_DEFAULT_SCREEN_DPI, dpi) + 2 :
            LivePhotoBadge::logicalTextWidth(jarkUtils::utf8ToWstring(label));
        // 实况：只画一个圆形图标，尽量放在图片外面（LivePhotoBadge::placeIcon），不压照片。
        if (!rawPreview) {
            const int infoBand = FullscreenInfoBar::badgeTopOffset(fullscreenInfoBarVisible(), dpi);
            const auto rect = LivePhotoBadge::placeIcon(currentImageRectOnCanvas(canvas), canvas.cols, canvas.rows, dpi,
                infoBand > 0 ? LivePhotoBadge::Rect{ 0, 0, canvas.cols, infoBand } : LivePhotoBadge::Rect{});
            if (rect.empty()) return;
            liveBadgeRect = rect;
            const bool emphasized = liveBadgeHovered || (livePlayback.active && livePlayback.withSound);
            // 圆形底：抗锯齿实心圆 + 一圈半透明白描边（roundedSurface 带的是矩形描边，小尺寸下看着是个方块）
            cv::Mat chip(rect.height, rect.width, CV_8UC4, cv::Scalar(0, 0, 0, 0));
            const int sub = 16, center = rect.width * sub / 2, radius = rect.width * sub / 2 - sub;
            cv::circle(chip, { center, center }, radius, jarkUtils::to_cv_scalar(emphasized ? 0xD9000000u : 0x8C000000u),
                cv::FILLED, cv::LINE_AA, 4);
            cv::circle(chip, { center, center }, radius, jarkUtils::to_cv_scalar(0x40FFFFFFu),
                std::max(1, dpi / USER_DEFAULT_SCREEN_DPI), cv::LINE_AA, 4);
            jarkUtils::overlayImg(canvas, chip, rect.x, rect.y);
            drawLiveIcon(canvas, rect.x + rect.width / 2.0, rect.y + rect.height / 2.0, dpi);
            return;
        }
        // 信息条也在左上角，两个叠一起谁都看不清：标记整体往下让一行。
        auto imageRect = currentImageRectOnCanvas(canvas);
        imageRect.y += FullscreenInfoBar::badgeTopOffset(fullscreenInfoBarVisible(), dpi);
        const auto rect = LivePhotoBadge::place(imageRect, canvas.cols, canvas.rows,
            dpi, labelWidth);
        if (rect.empty())
            return;
        if (!rawPreview) liveBadgeRect = rect;

        // 悬停或正在出声播放时底色加深，示意这是个可操作的东西
        const bool emphasized = liveBadgeHovered || (livePlayback.active && livePlayback.withSound);
        auto surface = roundedSurface(rect.width, rect.height, rect.height / 2,
            emphasized ? 0xD9000000u : 0x8C000000u, 0x33FFFFFFu);
        jarkUtils::overlayImg(canvas, surface, rect.x, rect.y);

        drawLiveIcon(canvas, rect.x + (LivePhotoBadge::LOGICAL_PADDING_LEFT + LivePhotoBadge::LOGICAL_ICON_SIZE / 2.0) * (dpi / (double)USER_DEFAULT_SCREEN_DPI),
            rect.y + rect.height / 2.0, dpi);

        const int textX = rect.x + LivePhotoBadge::scaled(LivePhotoBadge::LOGICAL_PADDING_LEFT +
            LivePhotoBadge::LOGICAL_ICON_SIZE + LivePhotoBadge::LOGICAL_GAP, dpi);
        const int textRight = rect.x + rect.width - LivePhotoBadge::scaled(LivePhotoBadge::LOGICAL_PADDING_RIGHT, dpi);
        textDrawer.putAlignCenter(canvas, { textX, rect.y, textRight - textX, rect.height }, label, 0xFFFFFFFFu);
    }

    // 仅测试环境变量启用：记录实际生产状态，普通运行不做任何探针文件 I/O。
    void writeInteractionProbe() {
        if (interactionProbePath.empty()) return;
        std::ostringstream state;
        const auto put = [&](const char* name, auto value) { state << name << '=' << value << '\n'; };
        put("image", hasCurrentImagePath() ? curFileIdx + 1 : 0);
        put("count", imgFileList.size());
        put("width", winWidth); put("height", winHeight); put("dpi", overlayDpi());
        put("shape", presentationMode ? 1 : (jarkUtils::IsFullScreen(m_hWnd) ? 2 : 0));
        put("maximized", IsZoomed(m_hWnd) ? 1 : 0);
        {const auto h=OverlayLayout::flipHorizontalRect(imageViewportWidth(),winHeight,overlayDpi());
            const auto v=OverlayLayout::flipVerticalRect(imageViewportWidth(),winHeight,overlayDpi());
            put("flipHX",h.x+h.width/2);put("flipHY",h.y+h.height/2);
            put("flipVX",v.x+v.width/2);put("flipVY",v.y+v.height/2);}
        put("zoom", curPar.displayZoomPercent());
        put("dockOpen",psdDock.opened()?1:0);put("dockBusy",psdDock.busy()?1:0);
        put("layerEntry",CanBrowseLayers()?1:0);
        put("layerHint",layerHintRect.empty()?0:1);put("layerHintX",layerHintRect.x+layerHintRect.width/2);put("layerHintY",layerHintRect.y+layerHintRect.height/2);
        {const auto r=OverlayLayout::layerButtonRect(imageViewportWidth(),winHeight,overlayDpi());put("layerButtonX",r.x+r.width/2);put("layerButtonY",r.y+r.height/2);}
        put("screenPickerBusy",ScreenPickerSession::isRunning()?1:0);
        put("screenPickerWorker",ScreenPickerSession::workerThreadId());
        put("colorPanelBusy",ScreenColorWindow::isRunning()?1:0);
        // 与绘制同一线程、在一帧边界记录，避免外部探针数到TextDrawer正在使用的临时DC/字体/位图。
        // 仅探针启用时清点真实菜单，普通运行不创建额外菜单。
        static int auditedCapability=-1;
        static bool tools=false,layers=false,backgroundMenuValid=false,colorMenuIcons=false;
        if(auditedCapability!=int(CanBrowseLayers())) {
            auditedCapability=int(CanBrowseLayers());tools=layers=false;
            const HMENU context=CreateContextMenu(m_hWnd);
            MENUITEMINFOW pickerIcon{sizeof(pickerIcon)},paletteIcon{sizeof(paletteIcon)};pickerIcon.fMask=paletteIcon.fMask=MIIM_BITMAP;
            colorMenuIcons=GetMenuItemInfoW(context,UINT(ContextMenu::screenColorPicker),FALSE,&pickerIcon)&&GetMenuItemInfoW(context,UINT(ContextMenu::colorEditor),FALSE,&paletteIcon)&&pickerIcon.hbmpItem&&paletteIcon.hbmpItem&&pickerIcon.hbmpItem!=paletteIcon.hbmpItem;
            for(int i=0;i<GetMenuItemCount(context);++i) {
                wchar_t label[256]{};GetMenuStringW(context,i,label,256,MF_BYPOSITION);
                tools|=std::wstring_view(label)==L"轻工具"||std::wstring_view(label)==L"輕工具"||std::wstring_view(label)==L"Image tools";
                layers|=GetMenuItemID(context,i)==UINT(ContextMenu::psdLayers);
                if(const auto menu=GetSubMenu(context,i);menu&&GetMenuItemID(menu,0)==1100) {
                    const auto checker=GetSubMenu(menu,4);
                    wchar_t checkerName[64]{};GetMenuStringW(menu,4,checkerName,64,MF_BYPOSITION);
                    backgroundMenuValid=GetMenuItemCount(menu)==5&&checker&&GetMenuItemCount(checker)==3&&
                        std::wstring_view(checkerName)==trW(L"棋盘格",L"Checkerboard",L"棋盤格")&&
                        GetMenuItemID(checker,0)==1104&&GetMenuItemID(checker,2)==1106;
                }
            }
            DestroyMenu(context);
        }
        put("contextTools",tools?1:0);put("contextLayers",layers?1:0);
        put("backgroundMenuValid",backgroundMenuValid?1:0);
        put("colorMenuIcons",colorMenuIcons?1:0);
        put("gdiObjects",GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS));
        put("currentColor",CurrentColor::pack(CurrentColor::get()));put("currentAlpha",CurrentColor::alpha());
        put("dockLayers",psdDock.layerCount());put("dockVisible",psdDock.visibleCount());
        put("dockIssue",psdDock.issue());put("dockOverride",psdDock.image().empty()?0:1);put("dockBackend",psdDock.usesPhotocraft()?1:0);
        put("dockX",imageViewportWidth());
        put("dockListTop",MulDiv(PsdTree::LIST_TOP,overlayDpi(),96));
        put("dockRowHeight",MulDiv(PsdTree::ROW_HEIGHT,overlayDpi(),96));
        if(!psdDock.image().empty()) {
            const auto pixel=psdDock.image().at<cv::Vec4b>(0,0);
            put("dockB",int(pixel[0]));put("dockG",int(pixel[1]));put("dockR",int(pixel[2]));put("dockA",int(pixel[3]));
        }
        put("zoomRaw", curPar.zoomTarget); put("zoomIndex", curPar.zoomIndex);
        put("zoomCurRaw", curPar.zoomCur);   // 正在显示的倍率（动画中途的值），缩放动画探针用
        put("zoomPrevious", curPar.zoomIndex > 0 ? curPar.zoomList[curPar.zoomIndex - 1] : 0);
        put("wheelCount", probeWheelCount); put("wheelIntent", probeWheelIntent);
        put("rightZoomReleases", probeRightZoomReleases); put("rightZoomHeld", rightZoom.held()?1:0);
        put("readerEnlargement", readerEnlargement);
        put("zoomExact", double(curPar.zoomTarget) / curPar.ZOOM_BASE /
            (curPar.previewToSource > 0 ? curPar.previewToSource : 1));
        put("slideX", curPar.slideCur.x); put("slideY", curPar.slideCur.y);
        put("pressCount", probePressCount); put("pressRoute", probePressRoute);
        put("pressX", probePressX); put("pressY", probePressY);
        put("actualMouseX", probeActualX); put("actualMouseY", probeActualY);
        put("imageDragging", mouseIsPressing ? 1 : 0);
        put("windowDragging", windowDragActive ? 1 : 0);
        put("panMoves",panMoveCount); put("panDeltaX",lastPanDelta.x); put("panDeltaY",lastPanDelta.y);
        for (int index = 0; index < 3; ++index)
            put(("readerWheel" + std::to_string(index)).c_str(),
                static_cast<uint32_t>(ShortcutConfig::getReaderWheelAction(GlobalVar::settingParameter.reserve, index)));
        put("readerAnchor",readerAnchor); put("readerDirty",readerDirty ? 1 : 0);
        put("toolbarVisible", extraUIFlag == ShowExtraUI::bottomToolbar ? 1 : 0);
        put("tooltipVisible", tooltipVisible ? 1 : 0);
        { const auto r = OverlayLayout::rotateLeftRect(imageViewportWidth(), winHeight, overlayDpi());
          put("rotateLeftX", r.x + r.width / 2); put("rotateLeftY", r.y + r.height / 2); }
        put("slideshowSeconds", GlobalVar::settingParameter.pptTimeout);
        put("openAnimating", openAnimating ? 1 : 0); put("settingRequests", probeSettingRequests.load()); put("settingLaunches", probeSettingLaunches.load());
        put("settingActivations", probeSettingActivations.load()); put("settingThreads", probeSettingThreads.load());
        put("settingDeferred", probeSettingDeferred.load()); put("settingWorking", Setting::isWorking ? 1 : 0); put("settingHwnd", Setting::hwnd ? 1 : 0); put("settingCreateFailures", Setting::createFailures.load()); put("settingCreateError", static_cast<uint32_t>(Setting::lastCreateError.load())); put("settingLastLifetimeMs", Setting::lastLifetimeMs.load()); put("settingCloseReason", Setting::lastCloseReason.load()); put("inertiaActive", kineticMotion.active() ? 1 : 0); put("inertiaStarts", kineticStarts);
        put("inertiaStartX", kineticImageAnchor.x); put("inertiaStartY", kineticImageAnchor.y);
        put("inertiaVX", kineticLastVelocity.x); put("inertiaVY", kineticLastVelocity.y);
        put("inertiaDuration", kineticMotion.duration());
        put("panReleases", panReleases); put("inertiaReleaseY", kineticReleaseY);
        put("inertiaReleaseReaderOffset", kineticReleaseReaderOffset);
        const auto& setting = GlobalVar::settingParameter;
        put("settingRotateAnimation", setting.isAllowRotateAnimation ? 1 : 0);
        put("settingZoomAnimation", setting.isAllowZoomAnimation ? 1 : 0);
        put("settingDeleteConfirm", setting.isNoteBeforeDelete ? 1 : 0);
        put("settingColor", setting.enableColorManagement ? 1 : 0);
        put("settingActualPreferred", setting.isOneToOnePreferred ? 1 : 0);
        put("settingRememberMonitor", setting.rememberLastMonitor ? 1 : 0);
        put("settingSwitchAnimation", setting.switchImageAnimationMode);
        put("settingTheme", setting.UI_Mode); put("settingLanguage", setting.UI_LANG);
        put("themeDark", GlobalVar::isCurrentUIDarkMode);
        put("backgroundMode", setting.backgroundMode);
        put("checkerboardTone", static_cast<uint32_t>(BackgroundOptions::tone(setting.reserve)));
        put("compositionAlpha", IsCompositionAlphaActive());
        put("frostedActive", IsFrostedGlassActive());
        put("blurCompatibility",IsCompatibilityBlurActive());put("backgroundRemoteSession",IsBackgroundRemoteSession());
        put("settingRightClick", setting.rightClickAction);
        for (size_t index=0; index<ShortcutConfig::DEFAULT_BINDINGS.size(); ++index)
            state << "binding" << index << '=' << setting.reserve[ShortcutConfig::BINDING_BASE_INDEX+index] << '\n';
        for (int index=0; index<3; ++index)
            state << "wheel" << index << '=' << setting.reserve[ShortcutConfig::WHEEL_BASE_INDEX+index] << '\n';
        for (size_t slot = ViewerOptions::STORAGE_BASE; slot < ViewerOptions::STORAGE_BASE + ViewerOptions::SLOT_COUNT; ++slot)
            state << "pref" << slot << '=' << setting.reserve[slot] << '\n';
        const auto rect = currentImageRect();
        put("left", rect.left); put("top", rect.top); put("right", rect.right); put("bottom", rect.bottom);
        put("loading", curPar.imageAssetPtr->isLoading || !pendingImagePath.empty() ? 1 : 0); put("rotation", curPar.rotation); put("flipH", curPar.flipHorizontal); put("invertDisplay", invertDisplay ? 1 : 0); put("flipV", curPar.flipVertical);
        // 开场动画期间画面还在长大，读屏的测试要等它放完才算稳定。
        put("viewSettled", curPar.zoomCur == curPar.zoomTarget && curPar.slideCur == curPar.slideTarget &&
            !openAnimating ? 1 : 0);
        for (size_t slot = ViewingOptions::BASE; slot < ViewingOptions::BASE + ViewingOptions::SLOTS; ++slot)
            put(("pref" + std::to_string(slot)).c_str(), GlobalVar::settingParameter.reserve[slot]);
        put("lock", viewingLocked() ? 1 : 0); put("long", currentIsLongImage() ? 1 : 0);
        // 退出阅读 = 底部阅读条第 7 格（浮动按钮 1.40.0 起去掉，压住了内容）
        {const int slot=std::max(1,(winWidth-16)/7);
            put("readerButtonX",8+slot*6+slot/2);put("readerButtonY",winHeight-22);
            put("readerButtonVisible",hasCurrentImagePath()&&readingEnabled());
            put("readerButtonHovered",readerToggleHovered);}
        put("wheel3",static_cast<uint32_t>(ShortcutConfig::getWheelAction(setting.reserve,3)));
        put("readerWheel3",static_cast<uint32_t>(ShortcutConfig::getReaderWheelAction(setting.reserve,3)));
        put("reader", readingEnabled() ? 1 : 0); put("axis", readerHorizontal() ? 1 : 0);
        put("double", readerDouble() ? 1 : 0); put("shift", readerShift);
        put("readerOffset", readerOffset); put("readerCross", readerCross);
        put("readerTotal", readerLayout.total); put("readerWaiting", readerWaiting ? 1 : 0);
        put("tiles", readerTiles.size());
        const int group = ReadingPolicy::groupForPage(curFileIdx, readerDouble(), readerShift);
        put("group", group);
        if (readingEnabled() && group < static_cast<int>(readerLayout.groups.size())) {
            for (int i = 0; i < 2; ++i) {
                const auto& page = readerLayout.groups[group].pages[i];
                const std::string prefix = i == 0 ? "pageLeft" : "pageRight";
                put((prefix + "Index").c_str(), page.index + 1);
                put((prefix + "X").c_str(), page.x - (readerHorizontal() ? readerOffset : 0) +
                    (readerHorizontal() ? 0 : readerCross));
                put((prefix + "Y").c_str(), page.y - (readerHorizontal() ? 0 : readerOffset) +
                    (readerHorizontal() ? readerCross : 0));
                put((prefix + "W").c_str(), page.width); put((prefix + "H").c_str(), page.height);
            }
        }
        put("frames", curPar.imageAssetPtr->frames.size()); put("frame", curPar.curFrameIdx + 1);
        put("paused", curPar.isAnimationPause ? 1 : 0); put("frameBar", frameControlsVisible() ? 1 : 0);
        const auto bar = AnimationControls::bar(winWidth, overlayDpi());
        put("frameBarX", bar.x); put("frameBarY", bar.y); put("frameBarW", bar.width); put("frameBarH", bar.height);
        put("info", showExif ? 1 : 0); put("histogram", showExif &&
            ViewerOptions::infoHistogramEnabled(GlobalVar::settingParameter.reserve) &&
            !currentImageHistogram().empty() ? 1 : 0);
        put("footer", ImageInfoPresentation::LOGICAL_FOOTER_HEIGHT);
        put("heldKey", heldZoomKey); put("ctrl", ctrlIsPressing ? 1 : 0);
        put("keyboardPanActive", keyboardPanning() ? 1 : 0);
        put("zoomLevels", curPar.zoomList.size());
        put("reserveOffset", offsetof(SettingParameter, reserve));
        const auto text = state.str();
        if (text == interactionProbeLast) return;
        const std::wstring temporary = interactionProbePath + L".tmp";
        std::ofstream file(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
        if (!file) return;
        file << text;
        file.close();
        if (MoveFileExW(temporary.c_str(), interactionProbePath.c_str(), MOVEFILE_REPLACE_EXISTING))
            interactionProbeLast = text;
    }

    void drawFrameControls(cv::Mat& canvas) {
        if (!frameControlsVisible()) return;
        const auto rect = AnimationControls::bar(canvas.cols, overlayDpi());
        const int padding = std::max(1, 12 * overlayDpi() / 96);
        auto surface = roundedSurface(rect.width, rect.height, padding, 0xE51B202Au, 0xFF526077u);
        jarkUtils::overlayImg(canvas, surface, rect.x, rect.y);
        const char* labels[] = {tr("上一帧", "Previous", "上一影格"),
            curPar.isAnimationPause ? tr("播放", "Play", "播放") : tr("暂停", "Pause", "暫停"),
            tr("下一帧", "Next", "下一影格"), tr("保存帧", "Save frame", "儲存影格")};
        for (int i = 0; i < 4; ++i)
            textDrawer.putAlignCenter(canvas, {rect.x + rect.width * i / 4, rect.y,
                rect.width / 4, rect.height / 2}, labels[i], 0xFFF0F3F8);
        const int left = rect.x + padding;
        const int width = std::max(1, rect.width - padding * 2 - 80 * overlayDpi() / 96);
        const int y = rect.y + rect.height * 3 / 4;
        cv::line(canvas, {left, y}, {left + width - 1, y}, jarkUtils::to_cv_scalar(0xFF667080), std::max(2, padding / 3));
        const int current = curPar.curFrameIdxMax > 0 ? left + width * curPar.curFrameIdx / curPar.curFrameIdxMax : left;
        cv::line(canvas, {left, y}, {current, y}, jarkUtils::to_cv_scalar(0xFF62B8FF), std::max(2, padding / 3));
        cv::circle(canvas, {current, y}, std::max(3, padding / 3), jarkUtils::to_cv_scalar(0xFFEAF4FF), -1, cv::LINE_AA);
        const auto count = std::format("{} / {}", curPar.curFrameIdx + 1, curPar.curFrameIdxMax + 1);
        textDrawer.putAlignCenter(canvas, {left + width, rect.y + rect.height / 2,
            rect.width - width - padding, rect.height / 2}, count.c_str(), 0xFFF0F3F8);
    }

    void drawExtraUI(cv::Mat& canvas) {
        const int canvasHeight = canvas.rows;
        const int canvasWidth = canvas.cols;
        if (canvasWidth < 100 || canvasHeight < 100)
            return;

        drawLoadingBadge(canvas);
        drawFrameControls(canvas);
        drawReaderControls(canvas);
        drawToast(canvas);
        drawTransformSavePrompt(canvas);
        drawLivePhotoBadge(canvas);
        drawLayerHint(canvas);

        // 空占位图只有 1×1，工具栏、翻页箭头这些都无从谈起。
        // 模糊预览是张真图，照常画 UI。
        if (curPar.imageAssetPtr && curPar.imageAssetPtr->isLoading &&
            curPar.imageAssetPtr->primaryFrame.cols <= 1) {
            return;
        }

        switch (extraUIFlag) {
        case ShowExtraUI::bottomToolbar: {
            if (readingEnabled()) break;
            if(psdDock.opened()) {
                auto content=canvas(cv::Rect(0,0,imageViewportWidth(),canvas.rows)).clone();
                drawViewerToolbar(content);content.copyTo(canvas(cv::Rect(0,0,content.cols,content.rows)));
            } else drawViewerToolbar(canvas);
        } break;
        case ShowExtraUI::leftArrow:
        case ShowExtraUI::rightArrow: {
            const bool previous = extraUIFlag == ShowExtraUI::leftArrow;
            const auto target = previous ?
                OverlayLayout::edgePreviousRect(canvasWidth, canvasHeight, overlayDpi()) :
                OverlayLayout::edgeNextRect(canvasWidth, canvasHeight, overlayDpi());
            auto surface = roundedSurface(target.width, target.height,
                target.width / 3, 0xD10D0F14u, OverlayLayout::TOOLBAR_BORDER);
            jarkUtils::overlayImg(canvas, surface, target.x, target.y);
            // 按钮是竖向长方形，图标按较窄的一边取尺寸并居中，免得被拉长。
            const int iconSize = std::min(target.width, target.height) * 2 / 3;
            const OverlayLayout::Rect iconBox{
                target.x + (target.width - iconSize) / 2,
                target.y + (target.height - iconSize) / 2, iconSize, iconSize };
            drawOverlayIcon(canvas, previous ? extraUIRes.leftArrow : extraUIRes.rightArrow,
                iconBox);
        } break;
        case ShowExtraUI::animationBar: {
            // 新控制栏统一绘制，包含逐帧按钮、帧号与进度条。
        } break;
        case ShowExtraUI::none:
            break;
        }

        psdDock.draw(canvas,textDrawer);
        if (presentationCloseVisible()) {
            const auto close = OverlayLayout::presentationCloseRect(canvasWidth, canvasHeight, overlayDpi());
            const cv::Point center{ close.x + close.width / 2, close.y + close.height / 2 };
            cv::rectangle(canvas, toCvRect(close),
                cv::Scalar(33, 32, 32, 255), cv::FILLED);
            // 叉号跟着按钮尺寸走，按钮已按 DPI 放大，固定臂长会显得越来越小。
            const int arm = std::max(3,
                close.width * 9 / OverlayLayout::PRESENTATION_CLOSE_SIZE);
            const int strokeWidth = std::max(1,
                close.width * 3 / OverlayLayout::PRESENTATION_CLOSE_SIZE);
            cv::line(canvas, { center.x - arm, center.y - arm },
                { center.x + arm, center.y + arm }, cv::Scalar(255, 255, 255, 255), strokeWidth, cv::LINE_AA);
            cv::line(canvas, { center.x + arm, center.y - arm },
                { center.x - arm, center.y + arm }, cv::Scalar(255, 255, 255, 255), strokeWidth, cv::LINE_AA);
        }
    }

    void drawZoomIndicator(cv::Mat& canvas) {
        if (zoomIndicatorStartedAt == std::chrono::steady_clock::time_point{})
            return;

        const int elapsedMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - zoomIndicatorStartedAt).count());
        const int alpha = ZoomPolicy::indicatorAlpha(elapsedMs);
        if (alpha <= 0) {
            zoomIndicatorStartedAt = {};
            return;
        }

        const auto rect = OverlayLayout::zoomIndicatorRect(canvas.cols, canvas.rows, overlayDpi());
        const uint32_t surfaceColor = static_cast<uint32_t>(150 * alpha / 255) << 24;
        auto surface = roundedSurface(rect.width, rect.height,
            std::max(6, rect.height / 5), surfaceColor);
        jarkUtils::overlayImg(canvas, surface, rect.x, rect.y);

        // 指示器本体已按 DPI 放大，字号跟着走，否则大框里是一行小字。
        textDrawer.setSize(OverlayLayout::scaled(18,
            OverlayLayout::dpiScale(overlayDpi())));
        const auto text = std::format("{}%",
            ZoomPolicy::displayPercent(curPar.zoomCur, CurImageParameter::ZOOM_BASE));
        const uint32_t textColor = (static_cast<uint32_t>(alpha) << 24) | 0x00FFFFFFu;
        textDrawer.putAlignCenter(canvas, toCvRect(rect), text.c_str(), textColor);
    }

    void updateMainCanvas() {
        PresentCanvas(mainCanvas.ptr(), mainCanvas.cols, mainCanvas.rows, (int)mainCanvas.step);
        SetFrostRegion(frostRegionForFrame());
    }

    // 毛玻璃只铺在图片所在的区域（D3D11App::SetFrostRegion）：图片外那圈透明灰背后保持清楚，
    // 和选黑色/白色/棋盘格时一样。没有图片（主页、打不开的提示图、加载占位）时整个收起。
    RECT frostRegionForFrame() const {
        if (!IsFrostedGlassActive() || !hasCurrentImagePath()) return {};
        if (readingEnabled()) return readerFrostRect;
        const auto* asset = curPar.imageAssetPtr.get();
        if (!asset || asset->primaryFrame.cols <= 1 || imgDB.isErrorTipsFrame(asset->primaryFrame)) return {};
        const int viewportW = imageViewportWidth();
        const bool upright = curPar.rotation == 0 || curPar.rotation == 2;
        const int srcW = upright ? curPar.width : curPar.height;
        const int srcH = upright ? curPar.height : curPar.width;
        if (srcW <= 0 || srcH <= 0) return {};
        const double renderedW = (double)srcW * curPar.zoomCur / curPar.ZOOM_BASE;
        const double renderedH = (double)srcH * curPar.zoomCur / curPar.ZOOM_BASE;
        const int left = curPar.slideCur.x + (int)std::round((viewportW - renderedW) / 2.0);
        const int top = curPar.slideCur.y + (int)std::round((winHeight - renderedH) / 2.0);
        RECT image{ left, top, left + (int)std::round(renderedW), top + (int)std::round(renderedH) };
        const RECT viewport{ 0, 0, viewportW, winHeight };
        RECT visible{};
        IntersectRect(&visible, &image, &viewport);
        return visible;
    }


    int64_t delayRemain = 0;
    const std::chrono::milliseconds frameDuration{ 10 };
    std::chrono::steady_clock::time_point lastTimestamp = std::chrono::steady_clock::now();


    struct TransitionCache {
        cv::Mat background, image;
        ImmersiveTransition::Rect rect{};
        bool opaque = true;
        // 图片背景是「透明」或「毛玻璃」时，图里透明的地方本来就该透出去（露出桌面或毛玻璃层）。
        // 动画里若照常把图「盖」在补好的透明灰上，这些地方整段动画都是灰的，动画一结束才突然变透——
        // 看起来就是「图先出来，透明/毛玻璃后加上」（维护者 2026-12-01）。这时改成交叉淡入，透明处一路保持透明。
        bool keepAlpha = false;
        const void* source = nullptr;
    };

    bool transitionKeepsAlpha() const {
        if (!IsCompositionAlphaActive()) return false;
        const auto mode = currentBackgroundMode();
        return mode == BackgroundMode::Transparent || (mode == BackgroundMode::FrostedGlass && IsFrostedGlassActive());
    }

    // 动画这一帧图片实际所在的矩形（客户区坐标），毛玻璃层跟着它走
    static RECT transitionImageRect(const TransitionCache& cache, double scale) {
        const auto dst = ImmersiveTransition::scaledAboutCenter(cache.rect, scale);
        return RECT{ dst.x, dst.y, dst.x + dst.width, dst.y + dst.height };
    }

    // 沉浸打开/关闭动画（ImmersiveTransition.h）。合成办法：把画面里的图片那一块抠出来，
    // 原位置用旁边的背景补上，按进度缩放图片、调背景不透明度，再盖回去。画布是预乘 alpha，
    // 四个通道乘同一个系数就是正确的整体淡出。
    // 关闭还要挡点击（CloseFadePolicy.h 讲了为什么）：动画放完窗口仍在原处、全透明，等满时长才 WM_CLOSE。
    bool closingFade = false;
    int closingLingerMs = 0;
    std::chrono::steady_clock::time_point closingStart{};
    cv::Mat closingFrame, closingCanvas;
    TransitionCache closingCache;
    bool closingCanAnimate = false;

    // 开场动画只在程序启动后第一次以沉浸显示出图时放一次。
    bool openAnimationPending = true;
    bool openAnimating = false;
    bool openBackdropShown = false; // 等图期间已经画过压暗的背景：开场只动图片，背景不再从 0 淡入
    bool openVisibleMarked = false;
    bool windowTransitionsRestored = false; // 开场动画期间关掉的系统窗口淡入，用完要还回去
    std::chrono::steady_clock::time_point openLastFrame{};
    double openElapsedMs = 0; // 已经真正上屏的动画进度，不是墙钟时间
    cv::Mat openCanvas;
    TransitionCache openCache;
    std::chrono::steady_clock::time_point settingReopenDeadline{}; // 设置窗口刚关、旧线程收尾时延后重开的期限
    std::chrono::steady_clock::time_point printerReopenDeadline{};

    ImmersiveTransition::Rect imageRectForTransition() const {
        const RECT r = currentImageRect();
        return { r.left, r.top, r.right - r.left, r.bottom - r.top };
    }

    static bool transitionAllowed() {
        return GlobalVar::settingParameter.isAllowZoomAnimation;
    }

    // 一次动画只准备一次：补好洞的背景、抠出来的图、图是否全不透明。每帧只做一次背景淡出、
    // 一次缩放和一次拷贝。原先每帧整屏克隆+补洞+逐像素混合，一帧几十毫秒，再叠上交换链排队的
    // 两三帧，屏幕落后动画时钟近 100 毫秒：关闭时前 0.1 秒纹丝不动，动画放到一半窗口就没了。
    // 背景色从图片和画面边缘的正中间逐行（没有左右留白就逐列）取样：紧挨图片的是图片边框/阴影，
    // 紧挨画面边缘的可能是信息条，都不是背景。补洞时把图片四周的边框也一起盖掉。
    static void prepareTransition(const cv::Mat& frame, const ImmersiveTransition::Rect& image, TransitionCache& cache) {
        const cv::Rect src(image.x, image.y, image.width, image.height);
        constexpr int BORDER = 4;
        const cv::Rect holeRect = cv::Rect(src.x - BORDER, src.y - BORDER, src.width + 2 * BORDER, src.height + 2 * BORDER) &
            cv::Rect(0, 0, frame.cols, frame.rows);
        cache.background = frame.clone();
        cache.image = frame(src).clone();
        cache.rect = image;
        cv::Mat hole = cache.background(holeRect);
        if (src.x > 0) {
            for (int y = 0; y < holeRect.height; ++y)
                hole.row(y).setTo(frame.at<cv::Vec4b>(holeRect.y + y, src.x / 2));
        } else if (src.x + src.width < frame.cols) {
            for (int y = 0; y < holeRect.height; ++y)
                hole.row(y).setTo(frame.at<cv::Vec4b>(holeRect.y + y, (src.x + src.width + frame.cols) / 2));
        } else if (src.y > 0) {
            for (int x = 0; x < holeRect.width; ++x)
                hole.col(x).setTo(frame.at<cv::Vec4b>(src.y / 2, holeRect.x + x));
        } else {
            for (int x = 0; x < holeRect.width; ++x)
                hole.col(x).setTo(frame.at<cv::Vec4b>((src.y + src.height + frame.rows) / 2, holeRect.x + x));
        }
        std::vector<cv::Mat> channels;
        cv::split(cache.image, channels);
        double minAlpha = 0;
        cv::minMaxLoc(channels[3], &minAlpha);
        cache.opaque = minAlpha >= 255;
    }

    static void composeTransition(const TransitionCache& cache, const ImmersiveTransition::Frame& step, cv::Mat& out) {
        if (step.backdropOpacity >= 1) cache.background.copyTo(out);
        else cache.background.convertTo(out, CV_8UC4, step.backdropOpacity);

        const auto dst = ImmersiveTransition::scaledAboutCenter(cache.rect, step.imageScale);
        const cv::Rect target = cv::Rect(dst.x, dst.y, dst.width, dst.height) & cv::Rect(0, 0, out.cols, out.rows);
        if (target.empty() || step.imageOpacity <= 0) return;
        cv::Mat scaled;
        // 不用 INTER_AREA：非整数倍缩小时它走通用慢路径，整屏一帧要几十上百毫秒。
        cv::resize(cache.image, scaled, cv::Size(dst.width, dst.height), 0, 0, cv::INTER_LINEAR);
        const cv::Mat piece = scaled(cv::Rect(target.x - dst.x, target.y - dst.y, target.width, target.height));
        cv::Mat under = out(target);
        if (cache.opaque && step.imageOpacity >= 1) { piece.copyTo(under); return; }
        const int opacity = static_cast<int>(std::lround(step.imageOpacity * 256));
        if (cache.keepAlpha) {
            // 图片所在那块不垫透明灰：直接是「图×不透明度」（预乘 alpha）。图透明处从第一帧起就透出
            // 桌面/毛玻璃，不透明处从透明淡入；动画结束那一帧和最终画面逐像素一样，不会再跳一下。
            for (int y = 0; y < target.height; ++y) {
                const auto* a = piece.ptr<cv::Vec4b>(y);
                auto* b = under.ptr<cv::Vec4b>(y);
                for (int x = 0; x < target.width; ++x)
                    for (int c = 0; c < 4; ++c)
                        b[x][c] = static_cast<uchar>((a[x][c] * opacity + 128) >> 8);
            }
            return;
        }
        // 预乘 alpha 的 over：结果 = 图×不透明度 + 底 × (1 − 图的 alpha×不透明度)
        for (int y = 0; y < target.height; ++y) {
            const auto* a = piece.ptr<cv::Vec4b>(y);
            auto* b = under.ptr<cv::Vec4b>(y);
            for (int x = 0; x < target.width; ++x) {
                const int alpha = (a[x][3] * opacity) >> 8;
                const int keep = 255 - alpha;
                for (int c = 0; c < 4; ++c)
                    b[x][c] = static_cast<uchar>(((a[x][c] * opacity) >> 8) + (b[x][c] * keep + 127) / 255);
            }
        }
    }

    void beginCloseFade(bool triggeredByMouse) {
        // 没有 DirectComposition 时画布 alpha 不起作用，淡不出去，也就没法隐身挡点击：照旧立刻关。
        if (closingFade) return;
        if (!IsCompositionAlphaActive() || mainCanvas.empty()) {
            PostMessageW(m_hWnd, WM_CLOSE, 0, 0);
            return;
        }
        openAnimating = false;
        closingFade = true;
        closingLingerMs = CloseFadePolicy::lingerMs(triggeredByMouse, static_cast<int>(GetDoubleClickTime()));
        closingStart = std::chrono::steady_clock::now();
        closingFrame = mainCanvas.clone();
        const auto closingImageRect = imageRectForTransition();
        closingCanAnimate = transitionAllowed() && hasCurrentImagePath() &&
            ImmersiveTransition::canAnimate(closingImageRect, closingFrame.cols, closingFrame.rows);
        if (closingCanAnimate) {
            prepareTransition(closingFrame, closingImageRect, closingCache);
            closingCache.keepAlpha = transitionKeepsAlpha();
        }
        SetInputSuspended(true);
        stopKinetic();
        if (GetCapture() == m_hWnd) ReleaseCapture();
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        StartupTrace::mark("close.fadeBegin");
    }

    void drawCloseFade() {
        const double elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - closingStart).count();
        if (CloseFadePolicy::shouldDestroy(elapsed, closingLingerMs)) {
            closingFade = false;
            PostMessageW(m_hWnd, WM_CLOSE, 0, 0);
            return;
        }
        const auto composeStart = std::chrono::steady_clock::now();
        const auto closeStep = ImmersiveTransition::close(elapsed);
        if (closingCanAnimate)
            composeTransition(closingCache, closeStep, closingCanvas);
        else
            closingFrame.convertTo(closingCanvas, CV_8UC4, CloseFadePolicy::opacity(elapsed));
        PresentCanvas(closingCanvas.ptr(), closingCanvas.cols, closingCanvas.rows, (int)closingCanvas.step);
        // 毛玻璃层跟着缩小的图片走；图片开始淡出（最后 40%）就收起，免得图没了还剩一块模糊
        SetFrostRegion(closingCanAnimate && closingCache.keepAlpha && closeStep.imageOpacity >= 1 ?
            transitionImageRect(closingCache, closeStep.imageScale) : RECT{});
        // 查「关闭动画为什么慢」用：每帧记一次合成+上屏耗时（只在设了 HUABANG_IMAGEVIEWER_STARTUP_TRACE 时写）。
        const auto frameMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - composeStart).count();
        StartupTrace::mark(std::format("close.frame anim={:.0f} cost={:.1f}", elapsed, frameMs).c_str());
    }

    // 主绘制路径的出图口：开场动画期间先合成再交给 D3D。
    void presentMainCanvas() {
        // 第一帧出图时就决定：启动直接是沉浸才放；普通窗口启动、之后再进沉浸不放。
        // 1×1 的「加载中」占位不算出图：要等真图或系统缩略图上屏才开始，不然图出来时动画已过半。
        const bool imageOnScreen = curPar.imageAssetPtr &&
            (!curPar.imageAssetPtr->isLoading || showingPreview());
        // 不是以沉浸显示、或者根本没带图启动的，第一帧就放弃开场动画，把系统的窗口淡入还回去
        // （这一帧在 ShowWindow 之前，普通窗口启动照样有系统动画）。
        if (openAnimationPending && (!presentationMode || !hasCurrentImagePath()))
            openAnimationPending = false;
        if (openAnimationPending && presentationMode && !imageOnScreen) openBackdropShown = true;
        if (openAnimationPending && hasCurrentImagePath() && imageOnScreen && !mainCanvas.empty()) {
            openAnimationPending = false;
            const auto rect = imageRectForTransition();
            openAnimating = presentationMode && transitionAllowed() && IsCompositionAlphaActive() &&
                ImmersiveTransition::canAnimate(rect, mainCanvas.cols, mainCanvas.rows);
            openLastFrame = std::chrono::steady_clock::now();
            openElapsedMs = 0;
            if (openAnimating) StartupTrace::mark("open.animationBegin");
        }
        if (openAnimating) {
            const auto rect = imageRectForTransition();
            // 进度按上屏帧推进、每帧有上限（ImmersiveTransition::frameAdvance）：开头几帧慢时不跳段。
            // 窗口还没显示（第一帧画在 ShowWindow 之前）时不走。
            const auto now = std::chrono::steady_clock::now();
            const double frameMs = std::chrono::duration<double, std::milli>(now - openLastFrame).count();
            openLastFrame = now;
            if (IsWindowVisible(m_hWnd)) {
                if (!openVisibleMarked) { openVisibleMarked = true; StartupTrace::mark("open.windowVisible"); }
                else openElapsedMs += ImmersiveTransition::frameAdvance(frameMs);
            }
            StartupTrace::mark(std::format("open.frame anim={:.0f} wall={:.1f}", openElapsedMs, frameMs).c_str());
            auto step = ImmersiveTransition::open(openElapsedMs);
            if (openBackdropShown) step.backdropOpacity = 1;
            if (step.done || !presentationMode ||
                !ImmersiveTransition::canAnimate(rect, mainCanvas.cols, mainCanvas.rows)) {
                openAnimating = false;
            } else {
                const void* source = curPar.imageAssetPtr.get();
                if (openCache.source != source || openCache.rect.x != rect.x || openCache.rect.y != rect.y ||
                    openCache.rect.width != rect.width || openCache.rect.height != rect.height) {
                    prepareTransition(mainCanvas, rect, openCache);
                    openCache.keepAlpha = transitionKeepsAlpha();
                    openCache.source = source;
                }
                composeTransition(openCache, step, openCanvas);
                PresentCanvas(openCanvas.ptr(), openCanvas.cols, openCanvas.rows, (int)openCanvas.step);
                // 毛玻璃层跟着放大的图片走，和图片同时出现
                SetFrostRegion(openCache.keepAlpha ? transitionImageRect(openCache, step.imageScale) : RECT{});
                return;
            }
        }
        if (!openAnimationPending && !openAnimating && !windowTransitionsRestored) {
            windowTransitionsRestored = true;
            SetWindowTransitionsDisabled(false);
        }
        updateMainCanvas();
    }

    void DrawScene() {
        if (closingFade) { drawCloseFade(); return; }
        // 后续逻辑大量直接解引用 imageAssetPtr，这里兜底避免任何路径下的空指针访问
        if (!curPar.imageAssetPtr)
            curPar.imageAssetPtr = imgDB.makeErrorAsset();

        // 占位期间轮询后台解码结果，一就绪立刻换成真图。
        adoptPendingImageIfReady();

        if (GlobalVar::isNeedUpdateTheme) {
            GlobalVar::isNeedUpdateTheme = false;
            BOOL themeMode = GlobalVar::isCurrentUIDarkMode;
            DwmSetWindowAttribute(m_hWnd, 20, &themeMode, sizeof(BOOL));
            ApplyWindowBackgroundMode();
            operateQueue.push({ ActionENUM::refresh });
        }
        if (ViewingOptions::changed && !Setting::isWorking) {
            stopKinetic();
            const uint32_t changes = ViewingOptions::changed;
            ViewingOptions::changed = 0;
            auto* options = GlobalVar::settingParameter.reserve;
            if ((changes & 8) && viewingLocked() && !lockWasApplied) {
                if (!(changes & 16)) options[ViewingOptions::SHAPE] = static_cast<uint32_t>(presentationMode ?
                    ViewingOptions::Shape::Immersive : (jarkUtils::IsFullScreen(m_hWnd) ?
                        ViewingOptions::Shape::Fullscreen : ViewingOptions::Shape::Normal));
                if (!(changes & 32)) options[ViewingOptions::SCALE] = lastExplicitScale;
            }
            if (changes & 32) lastExplicitScale = options[ViewingOptions::SCALE];
            lockWasApplied = viewingLocked();
            if (changes & 1) { fittedGeometryPath.clear(); applyConfiguredOpenMode(); applyViewingScale(true); }
            if (changes & 2) readerAnchor = curFileIdx;
            readerDirty = true; readerTiles.clear(); qualityCache.release(); qualitySource = nullptr;
            operateQueue.push({ActionENUM::refresh});
        }

        if (GlobalVar::isNeedReloadImageCache) {
            GlobalVar::isNeedReloadImageCache = false;
            psdDock.close();
            if (curFileIdx >= 0 && curFileIdx < (int)imgFileList.size()) {
                const auto currentPath = imgFileList[curFileIdx];
                imgDB.clear();
                imgDB.clearPreviews();

                if (currentPath == m_wndCaption) {
                    imgDB.put(m_wndCaption, { ImageFormat::Still,
                        homeMat(), {}, {}, getUIString(32) });
                    adoptImage(imgDB.getCheckedPtr(currentPath, currentPath));
                }
                else {
                    // 缓存刚清空，这里必然是未命中，走非阻塞路径免得大图卡住整个主循环
                    switchToImage(curFileIdx, neighborIndexAfter(curFileIdx));
                }

                operateQueue.push({ ActionENUM::refresh });
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const auto documentPath=hasCurrentImagePath()?imgFileList[curFileIdx]:L"";
        if(psdCapability.poll(documentPath))operateQueue.push({ActionENUM::refresh});
        updateLayerHint(now);
        if(psdDock.poll(hasCurrentImagePath()?imgFileList[curFileIdx]:L"",m_hWnd)) {
            psdDock.layout(winWidth,winHeight,overlayDpi());
            operateQueue.push({ActionENUM::refresh});
        }
        if(exportTask.valid()&&exportTask.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            std::pair<bool,std::wstring> completed{false,L""};
            try{completed=exportTask.get();}catch(...){completed.second=trW(L"处理失败，请检查文件；未报告保存成功",L"Processing failed; save not reported successful",L"處理失敗，請檢查檔案；未報告儲存成功");}
            const auto& [okay,name]=completed;
            if(exportReplacing){
                exportReplacing=false;
                if(okay){const auto source=replacingSource;rotationStore.erase(source);rotationStore.save();imgDB.erase(source);
                    if(hasCurrentImagePath()&&imgFileList[curFileIdx]==source){bakedReload=BakedView{source,curPar.zoomCur,curPar.slideCur};initOpenFile(source);transformHintPending=false;}
                    showToast(std::wstring(trW(L"已保存原图，备份：",L"Original saved; backup: ",L"已儲存原圖，備份："))+name);
                }else showToast(std::wstring(trW(L"保存未完成；备份/恢复信息：",L"Save incomplete; backup/recovery: ",L"儲存未完成；備份/復原資訊："))+name);
                replacingSource.clear();
            }else{
            if(okay&&hasCurrentImagePath()&&imgFileList[curFileIdx]==exportSource&&curPar.rotation==exportRotation&&curPar.flipHorizontal==exportHorizontal&&curPar.flipVertical==exportVertical)transformHintPending=false;
            showToast((okay?std::wstring(trW(L"已保存副本：",L"Saved copy: ",L"已儲存副本：")):
                std::wstring(trW(L"保存失败（已有文件受保护或无法写入）：",L"Save failed (existing file protected or write failed): ",L"儲存失敗（既有檔案受保護或無法寫入）：")))+name);
            }
        }
        if (!toastMessage.empty() && now >= toastUntil) {
            toastMessage.clear();
            operateQueue.push({ ActionENUM::refresh });
        }
        const bool slideshowElapsed = slideshowNextAt != std::chrono::steady_clock::time_point{} &&
            now >= slideshowNextAt;
        if (SlideshowPolicy::shouldAdvance(
            slideshowPlaying, imgFileList.size(), slideshowElapsed)) {
            scheduleSlideshowNext();
            operateQueue.push({ ActionENUM::nextImg });
        }

        // 只在「该不该显示」本身变了的那一帧重画：工具栏没在画时不能每帧都推重画，那会空转。
        const bool tooltipWasVisible = tooltipVisible;
        updateTooltipVisibility();
        if (tooltipVisible != tooltipWasVisible) operateQueue.push({ ActionENUM::refresh });
        auto operateAction = operateQueue.get();
        if (operateAction.action != ActionENUM::none && operateAction.action != ActionENUM::refresh) {
            stopKinetic(); stopKeyboardPan(); openAnimating = false;
        }
        const int64_t oldReaderZoom = curPar.zoomTarget;
        if (operateAction.action == ActionENUM::none &&
            curPar.zoomCur == curPar.zoomTarget &&
            curPar.slideCur == curPar.slideTarget &&
            zoomIndicatorStartedAt == std::chrono::steady_clock::time_point{} &&
            heldZoomKey == 0 && !keyboardPanning() &&
            !kineticMotion.active() && !openAnimating &&
            (!readingEnabled() || !readerWaiting) &&
            (curPar.imageAssetPtr->format != ImageFormat::Animated || 
                (curPar.imageAssetPtr->format == ImageFormat::Animated && curPar.isAnimationPause))) {

            writeInteractionProbe();
            Sleep(1); // Windows机制限制，实际时长最小只能 15.6ms
            return;
        }

        if (operateAction.action == ActionENUM::printImage) {
            if (!requireCurrentPixels()) return;
            // 与设置窗口同一个坑：打印窗口刚关、线程还在收尾时，激活旧窗口等于什么都不做。
            const HWND existingPrinter = Printer::hwnd;
            if (Printer::isWorking && !(existingPrinter && IsWindow(existingPrinter))) {
                const auto now = std::chrono::steady_clock::now();
                if (printerReopenDeadline == std::chrono::steady_clock::time_point{})
                    printerReopenDeadline = now + std::chrono::seconds(3);
                if (now < printerReopenDeadline) {
                    operateQueue.push(operateAction);
                    Sleep(1);
                    return;
                }
            }
            printerReopenDeadline = {};
            if (Printer::isWorking) {
                jarkUtils::activateWindow(Printer::hwnd);
            }
            else {
                cv::Mat srcImg;
                if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                    srcImg = curPar.imageAssetPtr->primaryFrame;
                else
                    srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

                if(!psdDock.image().empty())srcImg=psdDock.image();
                std::thread printerThread([](cv::Mat image, int rotation) {
                    cv::Mat rotatedImage;

                    switch (rotation) {
                    case 1:
                        cv::rotate(image, rotatedImage, cv::ROTATE_90_COUNTERCLOCKWISE);
                        break;
                    case 2:
                        cv::rotate(image, rotatedImage, cv::ROTATE_180);
                        break;
                    case 3:
                        cv::rotate(image, rotatedImage, cv::ROTATE_90_CLOCKWISE);
                        break;
                    default:
                        rotatedImage = image;
                        break;
                    }

                    Printer printer(rotatedImage);
                    }, srcImg, curPar.rotation);
                printerThread.detach();
            }
            return;
        }

        if (operateAction.action == ActionENUM::setting) {
            // 计数器给窗口测试的超时诊断用：请求到了没有、走的哪条分支、线程起没起来。
            // 设置窗口已经销毁、线程还在收尾（写设置文件）时 isWorking 仍是 true：这时去「激活」
            // 那个已不存在的窗口，请求就丢了——关掉设置马上再开，点了没反应。全量闸门里实测抓到过
            // （请求 2、新开 1、激活旧窗 1，之后没有任何设置窗口）。改成等旧线程收完尾再开新的，最多等 3 秒。
            const HWND existingSetting = Setting::hwnd;
            if (Setting::isWorking && !(existingSetting && IsWindow(existingSetting))) {
                const auto now = std::chrono::steady_clock::now();
                if (settingReopenDeadline == std::chrono::steady_clock::time_point{})
                    settingReopenDeadline = now + std::chrono::seconds(3);
                if (now < settingReopenDeadline) {
                    ++probeSettingDeferred;
                    operateQueue.push(operateAction);
                    Sleep(1);
                    return;
                }
            }
            settingReopenDeadline = {};
            if (Setting::isWorking) {
                ++probeSettingActivations;
                Setting::curTabIdx = operateAction.value1;
                PostMessageW(Setting::hwnd, MatWindow::WM_MATWINDOW_DRAW_REQUEST, 0, 0);
                jarkUtils::activateWindow(Setting::hwnd);
            }
            else {
                ++probeSettingLaunches;
                std::thread settingThread([](int tabIdx, HWND placementWindow) {
                    ++probeSettingThreads;
                    Setting setting(tabIdx, placementWindow);
                    }, operateAction.value1, m_hWnd);
                settingThread.detach();
            }
            return;
        }

        if (operateAction.action == ActionENUM::toggleFullScreen) {
            if (presentationMode)
                exitPresentationMode();
            else
                enterPresentationMode();
            return;
        }

        if (operateAction.action == ActionENUM::copyImage) {
            if (!requireCurrentPixels()) return;
            cv::Mat source;
            if (curPar.imageAssetPtr->format == ImageFormat::None ||
                curPar.imageAssetPtr->format == ImageFormat::Still)
                source = curPar.imageAssetPtr->primaryFrame;
            else
                source = curPar.imageAssetPtr->frames[curPar.curFrameIdx];
            if(!psdDock.image().empty())source=psdDock.image();
            jarkUtils::copyImageToClipboard(source);
            return;
        }

        // 以下action均需要刷新画面
        auto clampSlideForZoom = [&](Cood slide, int64_t zoom) {
            const int srcW = (curPar.rotation == 0 || curPar.rotation == 2) ? curPar.width : curPar.height;
            const int srcH = (curPar.rotation == 0 || curPar.rotation == 2) ? curPar.height : curPar.width;
            const int slideXMax = (int)(srcW * zoom / 2 / curPar.ZOOM_BASE);
            const int slideYMax = (int)(srcH * zoom / 2 / curPar.ZOOM_BASE);

            slide.x = std::clamp(slide.x, -slideXMax, slideXMax);
            slide.y = std::clamp(slide.y, -slideYMax, slideYMax);
            return slide;
        };

        // 缩放锚点：滚轮以光标为锚点（手感自然），工具栏按钮和快捷键以窗口中心为锚点。
        // 工具栏是浮在图片上的，一律用光标当锚点的话，点「+」就成了绕着按钮缩放，
        // 图片会一路往右下角的按钮跑。
        const Cood zoomAnchor = (operateAction.value1 == ZOOM_ANCHOR_CURSOR) ?
            mousePos : Cood{ winWidth / 2, winHeight / 2 };
        auto computeZoomSlide = [&](int64_t zoomNext) {
            const int srcW = (curPar.rotation == 0 || curPar.rotation == 2) ? curPar.width : curPar.height;
            const int srcH = (curPar.rotation == 0 || curPar.rotation == 2) ? curPar.height : curPar.width;
            const double halfDiffW_old = (winWidth - (double)srcW * curPar.zoomCur / curPar.ZOOM_BASE) / 2.0;
            const double halfDiffH_old = (winHeight - (double)srcH * curPar.zoomCur / curPar.ZOOM_BASE) / 2.0;

            const int imgLeft = (int)std::round(curPar.slideCur.x + halfDiffW_old);
            const int imgTop = (int)std::round(curPar.slideCur.y + halfDiffH_old);
            const int imgRight = (int)std::round(imgLeft + (double)srcW * curPar.zoomCur / curPar.ZOOM_BASE);
            const int imgBottom = (int)std::round(imgTop + (double)srcH * curPar.zoomCur / curPar.ZOOM_BASE);

            Cood slideNext = curPar.slideCur;
            if (zoomAnchor.x >= imgLeft && zoomAnchor.x < imgRight &&
                zoomAnchor.y >= imgTop && zoomAnchor.y < imgBottom) {
                const double halfDiffW_new = (winWidth - (double)srcW * zoomNext / curPar.ZOOM_BASE) / 2.0;
                const double halfDiffH_new = (winHeight - (double)srcH * zoomNext / curPar.ZOOM_BASE) / 2.0;
                const double srcX = ((double)zoomAnchor.x - curPar.slideCur.x - halfDiffW_old) * curPar.ZOOM_BASE / curPar.zoomCur;
                const double srcY = ((double)zoomAnchor.y - curPar.slideCur.y - halfDiffH_old) * curPar.ZOOM_BASE / curPar.zoomCur;
                slideNext.x = (int)std::round(zoomAnchor.x - halfDiffW_new - srcX * zoomNext / curPar.ZOOM_BASE);
                slideNext.y = (int)std::round(zoomAnchor.y - halfDiffH_new - srcY * zoomNext / curPar.ZOOM_BASE);
                zoomAnchorFrame.active = true;
                zoomAnchorFrame.screenX = zoomAnchor.x; zoomAnchorFrame.screenY = zoomAnchor.y;
                zoomAnchorFrame.sourceX = srcX; zoomAnchorFrame.sourceY = srcY;
            }
            else zoomAnchorFrame.active = false;
            curPar.slideTarget = clampSlideForZoom(slideNext, zoomNext);
            zoomAnchorFrame.slideTarget = curPar.slideTarget;
            nextPanSeconds = nextZoomSeconds;
        };

        switch (operateAction.action) {
        case ActionENUM::preImg: {
            if (imgFileList.size() <= 1)
                break;

            if (GlobalVar::settingParameter.switchImageAnimationMode) {// 开动画时才需要
                cv::Mat srcImg;
                if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                    srcImg = curPar.imageAssetPtr->primaryFrame;
                else
                    srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

                drawCanvas(srcImg, mainCanvas); //先更新无额外按钮UI的原图
                drawExifInfo(mainCanvas);
            }

            const int targetIdx = neighborIndexBefore(curFileIdx);
            if (targetIdx == curFileIdx) { showBrowseBoundary(false); break; }
            if (switchToImage(targetIdx, neighborIndexBefore(targetIdx))) {
                if (GlobalVar::settingParameter.switchImageAnimationMode == 1)
                    mainCanvasSlideToPreAnimationVertical();      // 竖直滑动
                else if (GlobalVar::settingParameter.switchImageAnimationMode == 2)
                    mainCanvasSlideToPreAnimationHorizontal();    // 水平滑动
            }

            lastTimestamp = std::chrono::steady_clock::now();
            delayRemain = 0;
            if (slideshowPlaying)
                scheduleSlideshowNext();
        } break;

        case ActionENUM::nextImg: {
            if (imgFileList.size() <= 1)
                break;

            if (GlobalVar::settingParameter.switchImageAnimationMode) {// 开动画时才需要
                cv::Mat srcImg;
                if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                    srcImg = curPar.imageAssetPtr->primaryFrame;
                else
                    srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

                drawCanvas(srcImg, mainCanvas); //先更新无额外按钮UI的原图
                drawExifInfo(mainCanvas);
            }

            const int targetIdx = neighborIndexAfter(curFileIdx);
            if (targetIdx == curFileIdx) { showBrowseBoundary(true); break; }
            if (switchToImage(targetIdx, neighborIndexAfter(targetIdx))) {
                if (GlobalVar::settingParameter.switchImageAnimationMode == 1)
                    mainCanvasSlideToNextAnimationVertical();   // 竖直滑动
                else if (GlobalVar::settingParameter.switchImageAnimationMode == 2)
                    mainCanvasSlideToNextAnimationHorizontal(); // 水平滑动
            }

            lastTimestamp = std::chrono::steady_clock::now();
            delayRemain = 0;
            if (slideshowPlaying)
                scheduleSlideshowNext();
        } break;

        case ActionENUM::firstImg: {
            if (imgFileList.size() == 1 or curFileIdx == 0)
                break;

            if (GlobalVar::settingParameter.switchImageAnimationMode) {// 开动画时才需要
                cv::Mat srcImg;
                if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                    srcImg = curPar.imageAssetPtr->primaryFrame;
                else
                    srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

                drawCanvas(srcImg, mainCanvas); //先更新无额外按钮UI的原图
                drawExifInfo(mainCanvas);
            }

            if (switchToImage(0, neighborIndexBefore(0))) {
                if (GlobalVar::settingParameter.switchImageAnimationMode == 1)
                    mainCanvasSlideToPreAnimationVertical();      // 竖直滑动
                else if (GlobalVar::settingParameter.switchImageAnimationMode == 2)
                    mainCanvasSlideToPreAnimationHorizontal();    // 水平滑动
            }

            lastTimestamp = std::chrono::steady_clock::now();
            delayRemain = 0;
        } break;

        case ActionENUM::finalImg: {
            if (imgFileList.size() == 1 or curFileIdx == ((int)imgFileList.size() - 1))
                break;

            if (GlobalVar::settingParameter.switchImageAnimationMode) {// 开动画时才需要
                cv::Mat srcImg;
                if (curPar.imageAssetPtr->format == ImageFormat::None || curPar.imageAssetPtr->format == ImageFormat::Still)
                    srcImg = curPar.imageAssetPtr->primaryFrame;
                else
                    srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];

                drawCanvas(srcImg, mainCanvas); //先更新无额外按钮UI的原图
                drawExifInfo(mainCanvas);
            }

            const int lastIdx = (int)imgFileList.size() - 1;
            if (switchToImage(lastIdx, neighborIndexAfter(lastIdx))) {
                if (GlobalVar::settingParameter.switchImageAnimationMode == 1)
                    mainCanvasSlideToNextAnimationVertical();   // 竖直滑动
                else if (GlobalVar::settingParameter.switchImageAnimationMode == 2)
                    mainCanvasSlideToNextAnimationHorizontal(); // 水平滑动
            }

            lastTimestamp = std::chrono::steady_clock::now();
            delayRemain = 0;
        } break;

        case ActionENUM::slide: {
            curPar.slideTarget = clampSlideForZoom({
                curPar.slideTarget.x + operateAction.x,
                curPar.slideTarget.y + operateAction.y
                }, curPar.zoomTarget);
        } break;

        case ActionENUM::toggleSlideshow: {
            if (!SlideshowPolicy::canPlay(imgFileList.size())) {
                stopSlideshow();
                break;
            }
            slideshowPlaying = !slideshowPlaying;
            if (slideshowPlaying)
                scheduleSlideshowNext();
            else
                slideshowNextAt = {};
        } break;

        case ActionENUM::toggleExif: {
            if(psdDock.opened()){psdDock.close();psdDock.layout(winWidth,winHeight,overlayDpi());}
            showExif = !showExif;
            imageInfoScrollOffset = 0;
        } break;

        case ActionENUM::zoomIn:
        case ActionENUM::zoomOut: {
            const bool zoomingIn = operateAction.action == ActionENUM::zoomIn;
            const auto& levels = curPar.zoomList;
            if (levels.empty()) break;
            int64_t zoomNext = 0;
            if (operateAction.value2 != 0) {
                // 滚轮：一格 ×1.15，从目标倍率往上累（动画中继续滚不会回头）；0.4 秒内连续快滚，
                // 在「适合窗口」和「100%」两档停住，停手再滚才越过去（维护者 2026-12-01 照 Picasa）。
                const auto now = std::chrono::steady_clock::now();
                const bool rapid = lastWheelZoomAt.time_since_epoch().count() != 0 &&
                    std::chrono::duration<double>(now - lastWheelZoomAt).count() <= ZoomAnimation::SNAP_WINDOW_SECONDS;
                lastWheelZoomAt = now;
                const double notches = std::abs(operateAction.value2) / double(WHEEL_DELTA) * (zoomingIn ? 1 : -1);
                const double next = ZoomAnimation::nextWheelZoom(double(curPar.zoomTarget), notches,
                    double(curPar.fitWindowZoom(fitBox().width, fitBox().height)), double(curPar.ZOOM_BASE), rapid,
                    double(levels.front()), double(levels.back()));
                zoomNext = std::max<int64_t>(1, std::llround(next));
                nextZoomSeconds = ZoomAnimation::WHEEL_SECONDS;
            }
            else {
                // 按钮 / 快捷键：档位表里比当前目标大（小）的那一档。按目标找，不依赖可能过期的 zoomIndex。
                if (zoomingIn) {
                    const auto it = std::upper_bound(levels.begin(), levels.end(), curPar.zoomTarget);
                    if (it != levels.end()) zoomNext = *it;
                }
                else {
                    const auto it = std::lower_bound(levels.begin(), levels.end(), curPar.zoomTarget);
                    if (it != levels.begin()) zoomNext = *std::prev(it);
                }
                nextZoomSeconds = ZoomAnimation::STEP_SECONDS;
            }
            if (zoomNext <= 0 || zoomNext == curPar.zoomTarget) break;
            if (curPar.zoomTarget) computeZoomSlide(zoomNext);
            curPar.zoomTarget = zoomNext;
            // zoomIndex 指向不超过目标的最大一档。滚轮倍率不插进档位表，免得档位表越滚越长、按钮步进变碎。
            curPar.zoomIndex = std::max(0, static_cast<int>(std::distance(levels.begin(),
                std::upper_bound(levels.begin(), levels.end(), zoomNext))) - 1);
            curPar.zoomUserAdjusted = true;
            curPar.viewingTemporaryZoom = true;
            smoothShift = true;
            showZoomIndicator();
        } break;

        case ActionENUM::zoomPercent: {
            const int percent = std::clamp(
                operateAction.value1,
                ZoomEditPolicy::MIN_PERCENT,
                ZoomEditPolicy::MAX_PERCENT);
            const auto zoomNext = std::max<int64_t>(1, static_cast<int64_t>(std::llround(
                percent * CurImageParameter::ZOOM_BASE / 100.0)));
            nextZoomSeconds = ZoomAnimation::STEP_SECONDS;
            if (curPar.zoomTarget && zoomNext != curPar.zoomTarget)
                computeZoomSlide(zoomNext);
            curPar.selectZoomTarget(zoomNext);
            curPar.viewingTemporaryZoom = true;
            smoothShift = true;
            showZoomIndicator();
        } break;

        // 这三个都改成当场按窗口算，不再读缓存的 zoomIndexFix / zoomIndex100percent：
        // 那两个索引指向的是随时会被重建的 zoomList，重建后就指到别的档位上了。
        case ActionENUM::zoomFix: {
            const auto fitZoom = curPar.fitWindowZoom(fitBox().width, fitBox().height);
            const auto zoomNext = (curPar.zoomTarget == curPar.ZOOM_BASE) ?
                fitZoom : curPar.ZOOM_BASE;
            nextZoomSeconds = ZoomAnimation::STEP_SECONDS;
            if (curPar.zoomTarget && zoomNext != curPar.zoomTarget)
                computeZoomSlide(zoomNext);
            curPar.selectZoomTarget(zoomNext);
            curPar.zoomUserAdjusted = true;
            curPar.viewingTemporaryZoom = true;
            smoothShift = true;
        } break;

        case ActionENUM::zoomFit: {
            rememberViewingRule(ViewingOptions::SCALE, static_cast<uint32_t>(ViewingOptions::Scale::Fit));
            const auto zoomNext = curPar.fitWindowZoom(fitBox().width, fitBox().height);
            nextZoomSeconds = ZoomAnimation::STEP_SECONDS;
            if (curPar.zoomTarget && zoomNext != curPar.zoomTarget)
                computeZoomSlide(zoomNext);
            curPar.selectZoomTarget(zoomNext);
            curPar.zoomUserAdjusted = true;
            curPar.viewingTemporaryZoom = false;
            // 完整显示就该居中，不留偏移。平移用一半时间先归位、缩放随后落定（Picasa 的「先对准再缩」），
            // 不再把 slideCur 直接清零——那样拖开过的图会先瞬移回中间再缩。
            curPar.slideTarget = Cood{};
            zoomAnchorFrame.active = false;
            nextPanSeconds = ZoomAnimation::STEP_SECONDS / 2;
            smoothShift = true;
            showZoomIndicator();
        } break;

        case ActionENUM::zoomActual: {
            rememberViewingRule(ViewingOptions::SCALE, static_cast<uint32_t>(ViewingOptions::Scale::Actual));
            const auto zoomNext = curPar.ZOOM_BASE;
            nextZoomSeconds = ZoomAnimation::STEP_SECONDS;
            if (curPar.zoomTarget && zoomNext != curPar.zoomTarget)
                computeZoomSlide(zoomNext);
            curPar.selectZoomTarget(zoomNext);
            curPar.zoomUserAdjusted = true;
            curPar.viewingTemporaryZoom = false;
            smoothShift = true;
            showZoomIndicator();
        } break;

        case ActionENUM::rotateLeft: {
            if(exportReplacing){showToast(trW(L"请等待原图保存完成",L"Wait for the original save",L"請等待原圖儲存完成"));break;}
            if (GlobalVar::settingParameter.isAllowRotateAnimation) {
                rotateLeftAnimation();
            }
            curPar.rotation = (curPar.rotation + 1) & 0b11;
            curPar.slideTargetRotateLeft();
            if (presentationMode)
                applyPresentationImageLayout();
            else if (framedWindowAnchored)
                applyAnchoredWindowImageLayout();
            else
                curPar.updateZoomList(fitBox().width, fitBox().height);
            persistCurrentRotation();
            transformHintPending=curPar.rotation||curPar.flipHorizontal||curPar.flipVertical;
        } break;

        case ActionENUM::rotateRight: {
            if(exportReplacing){showToast(trW(L"请等待原图保存完成",L"Wait for the original save",L"請等待原圖儲存完成"));break;}
            if (GlobalVar::settingParameter.isAllowRotateAnimation) {
                rotateRightAnimation();
            }
            curPar.rotation = (curPar.rotation + 4 - 1) & 0b11;
            curPar.slideTargetRotateRight();
            if (presentationMode)
                applyPresentationImageLayout();
            else if (framedWindowAnchored)
                applyAnchoredWindowImageLayout();
            else
                curPar.updateZoomList(fitBox().width, fitBox().height);
            persistCurrentRotation();
            transformHintPending=curPar.rotation||curPar.flipHorizontal||curPar.flipVertical;
        } break;

        case ActionENUM::flipHorizontal: {
            if(exportReplacing)break;
            curPar.flipHorizontal = !curPar.flipHorizontal;
            persistCurrentRotation();
            transformHintPending=curPar.rotation||curPar.flipHorizontal||curPar.flipVertical;
        } break;

        case ActionENUM::flipVertical: {
            if(exportReplacing)break;
            curPar.flipVertical = !curPar.flipVertical;
            persistCurrentRotation();
            transformHintPending=curPar.rotation||curPar.flipHorizontal||curPar.flipVertical;
        } break;

        case ActionENUM::toggleFavorite: {
            if (!hasCurrentImagePath())
                break;
            const auto& path = imgFileList[curFileIdx];
            if (favoritePaths.contains(path))
                favoritePaths.erase(path);
            else
                favoritePaths.insert(path);
        } break;

        case ActionENUM::deleteImg: {
            if (imgFileList.empty() || curFileIdx < 0 || curFileIdx >= (int)imgFileList.size()) { break; }

            std::wstring_view target = imgFileList[curFileIdx];
            if (target == m_wndCaption || !std::filesystem::exists(target)) {
                break;
            }

            bool shouldDelete = true;
            if (GlobalVar::settingParameter.isNoteBeforeDelete) {
                auto tips = std::format(L"{}\n\n{}", getUIStringW(7), target);
                shouldDelete = MessageBoxW(m_hWnd, tips.c_str(), getUIStringW(1),
                    MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) == IDYES;
            }

            if (!shouldDelete)
                break;

            const std::wstring deletedFileName =
                std::filesystem::path(target).filename().wstring();
            std::wstring pathBuffer(target);
            pathBuffer.push_back(L'\0'); // SHFileOperation 需要双零终止

            SHFILEOPSTRUCTW fileOp{};
            fileOp.hwnd = m_hWnd;
            fileOp.wFunc = FO_DELETE;
            fileOp.pFrom = pathBuffer.c_str();
            fileOp.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;

            int opResult = SHFileOperationW(&fileOp);
            if (opResult != 0 || fileOp.fAnyOperationsAborted) {
                DWORD lastError = opResult != 0 ? (DWORD)opResult : GetLastError();
                auto errMsg = std::format(L"{} 0x{:08X}", getUIStringW(8), lastError);
                MessageBoxW(m_hWnd, errMsg.c_str(), getUIStringW(1), MB_OK | MB_ICONERROR);
                break;
            }

            if (!GlobalVar::settingParameter.isNoteBeforeDelete) {
                showToast(OperationToast::success(
                    OperationToast::Action::Recycle, deletedFileName,
                    GlobalVar::settingParameter.UI_LANG));
            }
            removeCurrentImageEntry();
        } break;

        case ActionENUM::dropImgFromList: {
            removeCurrentImageEntry();
        } break;

        case ActionENUM::requestExit: {
            // value1 == 1：由鼠标点击触发（关闭键、右键退出、右键菜单「退出」），要挡住随后那一下。
            if (presentationMode) beginCloseFade(operateAction.value1 == 1);
            else PostMessageW(m_hWnd, WM_CLOSE, 0, 0);
        } break;
        }

        updateHeldZoom();
        updateKeyboardPan();
        applyReaderZoom(oldReaderZoom, operateAction.action);
        if (curPar.zoomCur != curPar.zoomTarget || curPar.slideCur != curPar.slideTarget) {
            if (GlobalVar::settingParameter.isAllowZoomAnimation && smoothShift) {
                const double now = animationNow();
                // 目标变了：在轨道上追加一段「旧目标 → 新目标」。轨道空闲时先对齐到正在显示的值。
                if (curPar.zoomTarget != trackedZoomTarget) {
                    if (zoomTrack.idle()) zoomTrack.jumpTo(std::log(double(std::max<int64_t>(1, curPar.zoomCur))));
                    zoomTrack.animateTo(std::log(double(std::max<int64_t>(1, curPar.zoomTarget))), now, nextZoomSeconds);
                    trackedZoomTarget = curPar.zoomTarget;
                }
                if (curPar.slideTarget != trackedSlideTarget) {
                    if (panXTrack.idle()) { panXTrack.jumpTo(curPar.slideCur.x); panYTrack.jumpTo(curPar.slideCur.y); }
                    panXTrack.animateTo(curPar.slideTarget.x, now, nextPanSeconds);
                    panYTrack.animateTo(curPar.slideTarget.y, now, nextPanSeconds);
                    trackedSlideTarget = curPar.slideTarget;
                }
                if (zoomAnchorFrame.active && curPar.slideTarget != zoomAnchorFrame.slideTarget)
                    zoomAnchorFrame.active = false;   // 动画中被拖动或别处改了平移：不再钉锚点

                const bool zoomDone = zoomTrack.finished(now);
                const double zoomValue = zoomDone ? double(curPar.zoomTarget) : std::exp(zoomTrack.value(now));
                curPar.zoomCur = zoomDone ? curPar.zoomTarget : std::max<int64_t>(1, std::llround(zoomValue));
                if (zoomAnchorFrame.active && !zoomDone) {
                    const bool upright = curPar.rotation == 0 || curPar.rotation == 2;
                    const auto slide = ZoomAnimation::anchoredSlide(zoomAnchorFrame.screenX, zoomAnchorFrame.screenY,
                        zoomAnchorFrame.sourceX, zoomAnchorFrame.sourceY, zoomValue, double(curPar.ZOOM_BASE),
                        winWidth, winHeight, upright ? curPar.width : curPar.height, upright ? curPar.height : curPar.width);
                    curPar.slideCur = clampSlideForZoom(
                        Cood{ static_cast<int>(std::lround(slide.x)), static_cast<int>(std::lround(slide.y)) }, curPar.zoomCur);
                    // 平移轨道跟着锚点走，锚点一结束（或被打断）就从这里接着动，不跳
                    panXTrack.jumpTo(curPar.slideCur.x);
                    panYTrack.jumpTo(curPar.slideCur.y);
                    trackedSlideTarget = curPar.slideTarget;
                }
                else {
                    const bool panDone = panXTrack.finished(now) && panYTrack.finished(now);
                    curPar.slideCur = panDone ? curPar.slideTarget : Cood{
                        static_cast<int>(std::lround(panXTrack.value(now))),
                        static_cast<int>(std::lround(panYTrack.value(now))) };
                }
                if (zoomDone) zoomAnchorFrame.active = false;
                zoomTrack.prune(now);
                panXTrack.prune(now);
                panYTrack.prune(now);
                if (curPar.zoomCur == curPar.zoomTarget && curPar.slideCur == curPar.slideTarget)
                    smoothShift = false;
            }
            else {
                curPar.zoomCur = curPar.zoomTarget;
                curPar.slideCur = curPar.slideTarget;
            }
        }
        if (curPar.zoomCur == curPar.zoomTarget && curPar.slideCur == curPar.slideTarget) {
            // 停稳了（或被别处直接设定了倍率 / 平移）：轨道清空对齐，下一段从这里起
            if (!zoomTrack.idle() || trackedZoomTarget != curPar.zoomTarget)
                zoomTrack.jumpTo(std::log(double(std::max<int64_t>(1, curPar.zoomTarget))));
            if (!panXTrack.idle() || !panYTrack.idle() || trackedSlideTarget != curPar.slideTarget) {
                panXTrack.jumpTo(curPar.slideTarget.x);
                panYTrack.jumpTo(curPar.slideTarget.y);
            }
            trackedZoomTarget = curPar.zoomTarget;
            trackedSlideTarget = curPar.slideTarget;
            zoomAnchorFrame.active = false;
        }

        constrainLongImage();
        constrainPanAfterTransform();
        updateKinetic();
        cv::Mat srcImg;
        if (curPar.imageAssetPtr->format == ImageFormat::None ||
            curPar.imageAssetPtr->format == ImageFormat::Still) {
            srcImg = curPar.imageAssetPtr->primaryFrame;
        }
        else {
            srcImg = curPar.imageAssetPtr->frames[curPar.curFrameIdx];
            curPar.curFrameDelay = curPar.imageAssetPtr->frameDurations[curPar.curFrameIdx];
        }

        const bool pausedAnimation = curPar.imageAssetPtr->format == ImageFormat::Animated &&
            curPar.isAnimationPause;
        std::wstring fileSize;
        for (const auto& row : currentImageInfoModel().basic) {
            if (row.label == "文件大小" || row.label == "Size") {
                fileSize = jarkUtils::utf8ToWstring(row.value);
                break;
            }
        }
        // 显示预览图期间，像素尺寸要报真图的，不是缩略图的；
        // 文件大小此时还没解析出来，直接问文件系统拿。
        const bool showingPreviewSize = curPar.sourceWidth > 0 && curPar.sourceHeight > 0;
        if (showingPreviewSize && fileSize.empty() && hasCurrentImagePath()) {
            std::error_code sizeError;
            const auto bytes = std::filesystem::file_size(imgFileList[curFileIdx], sizeError);
            if (!sizeError)
                fileSize = jarkUtils::utf8ToWstring(jarkUtils::size2Str(bytes));
        }

        WindowTitlePresentation::Model titleModel{
            .state = pausedAnimation ? std::wstring(getUIStringW(9)) : std::wstring{},
            .current = pausedAnimation ? curPar.curFrameIdx + 1 : curFileIdx + 1,
            .total = pausedAnimation ? curPar.curFrameIdxMax + 1 : static_cast<int>(imgFileList.size()),
            .zoomPercent = curPar.displayZoomPercent(),
            .pixelWidth = showingPreviewSize ? curPar.sourceWidth : curPar.width,
            .pixelHeight = showingPreviewSize ? curPar.sourceHeight : curPar.height,
            .fileSize = std::move(fileSize),
            .fileName = hasCurrentImagePath() ?
                std::filesystem::path(imgFileList[curFileIdx]).filename().wstring() : m_wndCaption,
            .rotation = curPar.rotation ? std::wstring(curPar.rotation == 1 ? getUIStringW(10) :
                (curPar.rotation == 3 ? getUIStringW(11) : getUIStringW(12))) : std::wstring{},
        };
        const auto title = WindowTitlePresentation::build(titleModel);
        SetWindowTextW(m_hWnd, title.c_str());

        // 画面要在标题算完之后再画：全屏信息条显示的就是这一行标题，
        // 内容由同一个 build() 生成，两处永远不会写成两种格式。
        currentTitleText = title;
        if (readingEnabled()) drawReadingCanvas(mainCanvas);
        else drawCanvas(srcImg, mainCanvas);
        drawExifInfo(mainCanvas);
        drawExtraUI(mainCanvas);
        drawFullscreenInfoBar(mainCanvas);
        drawZoomIndicator(mainCanvas);

        presentMainCanvas();
        if (configuredWindowReady && viewingLocked() && hasCurrentImagePath() && !applyingViewingSettings &&
            !Setting::isWorking && ViewingOptions::changed == 0)
            GlobalVar::settingParameter.reserve[ViewingOptions::SHAPE] = static_cast<uint32_t>(presentationMode ?
                ViewingOptions::Shape::Immersive : (jarkUtils::IsFullScreen(m_hWnd) ?
                    ViewingOptions::Shape::Fullscreen : ViewingOptions::Shape::Normal));
        writeInteractionProbe();

        if (curPar.imageAssetPtr->format == ImageFormat::Animated && curPar.isAnimationPause == false) {
            if (delayRemain <= 0)
                delayRemain = curPar.curFrameDelay;

            auto nowTimestamp = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(nowTimestamp - lastTimestamp);
            lastTimestamp = nowTimestamp;

            if (frameDuration > elapsed)
                std::this_thread::sleep_for(frameDuration - elapsed);

            if (livePlayback.active) {
                // 实况按时间轴取帧，与声音同步。逐帧累加延时会把每一帧的超时都攒下来，
                // 几秒下来画面就落后声音一截。
                const int frameIndex = MotionTiming::frameIndexAt(
                    curPar.imageAssetPtr->frameDurations, livePlaybackElapsedMs());
                if (frameIndex < 0)
                    finishLivePlayback();
                else
                    curPar.curFrameIdx = frameIndex;
            }
            else {
                delayRemain -= elapsed.count();
                if (delayRemain <= 0) {
                    delayRemain = curPar.curFrameDelay;
                    curPar.curFrameIdx++;
                    if (curPar.curFrameIdx > curPar.curFrameIdxMax) {
                        curPar.curFrameIdx = 0;

                        // 动态帧播放完，若有主图，则是当前实况图像
                        if (!curPar.imageAssetPtr->primaryFrame.empty()) {
                            curPar.imageAssetPtr->format = ImageFormat::Still;
                            initCurrentImageParameters(true);
                            operateQueue.push({ ActionENUM::refresh });
                        }
                    }
                }
            }
        }
    }

    bool CanBrowseLayers() const override {
        return hasCurrentImagePath() && psdCapability.available(imgFileList[curFileIdx]);
    }
    bool invertDisplay = false; // 「反色显示」：会话内有效，切图保留，不持久化
    bool IsDisplayInverted() const override { return invertDisplay; }
    bool CanInvertDisplay() const override { return hasCurrentImagePath() && !readingEnabled(); }
    bool HasViewTransform() const override {
        return hasCurrentImagePath() && (curPar.rotation % 4 != 0 || curPar.flipHorizontal || curPar.flipVertical);
    }
    void openScreenPicker() {
        ScreenPickerSession::open(m_hWnd, std::filesystem::path(GlobalVar::settingPath).parent_path() / L"huabang-imageviewer.color-picker.ini",
            GlobalVar::isCurrentUIDarkMode);
    }
    void openColorPanel(bool edit=false){prepareColorPanelImage();if(!ScreenColorWindow::open(edit))showToast(trW(L"颜色面板未能启动或响应，请重试",L"Color panel did not start or respond; retry",L"色彩面板未能啟動或回應，請重試"));}
    void prepareColorPanelImage(){
        if(!curPar.imageAssetPtr||curPar.imageAssetPtr->isLoading){ColorCatalog::setCurrent({});return;}
        const auto& asset=*curPar.imageAssetPtr;
        const auto& image=asset.format==ImageFormat::Animated&&!asset.frames.empty()?asset.frames[(std::min)(size_t(curPar.curFrameIdx),asset.frames.size()-1)]:asset.primaryFrame;
        ColorCatalog::setCurrent(image);
    }

    void OnScreenPickerResult(WPARAM result, LPARAM) override {
        if(result==ScreenPickerSession::Selected)openColorPanel(true);
        if (result == ScreenPickerSession::Copied)
            showToast(trW(L"颜色已复制", L"Color copied", L"色彩已複製"));
        else if (result == ScreenPickerSession::CaptureFailed || result == ScreenPickerSession::StartFailed)
            showToast(trW(L"无法读取当前桌面，取色已退出", L"Cannot capture this desktop; picker closed", L"無法讀取目前桌面，取色已結束"));
    }

    void OnRequestExitOtherWindows() {
        ScreenPickerSession::requestExit();
        // 颜色工作台是独立单实例；关闭看图窗口不关闭用户正在使用的颜色面板。
        Printer::requestExit();
        Setting::requestExit();

        // 等后台导出把文件写完再退出，否则进程终止会留下被截断的 PNG。
        // 设 10 秒上限，避免异常情况下卡住关闭流程。
        for (int waited = 0; waited < 200 && activeExportTasks.load() > 0; ++waited)
            Sleep(50);
    }
};

void test();

// 探针给了导出目录时，把实况的时间轴和声音写出来，供测试脚本验证音画对齐：
//   frames.csv  帧序号, 起始毫秒, 时长毫秒, 平均亮度
//   audio.wav   解码并与画面对齐后的 16 位 PCM
static void dumpMotionForProbe(const ImageAsset& asset, const std::filesystem::path& directory) {
    std::error_code error;
    std::filesystem::create_directories(directory, error);

    std::ofstream csv(directory / "frames.csv", std::ios::trunc);
    csv << "index,startMs,durationMs,meanLuma\n";
    int64_t startMs = 0;
    for (size_t i = 0; i < asset.frames.size(); ++i) {
        const int durationMs = i < asset.frameDurations.size() ? asset.frameDurations[i] : 0;
        cv::Mat gray;
        const cv::Mat& frame = asset.frames[i];
        if (frame.channels() == 4)
            cv::cvtColor(frame, gray, cv::COLOR_BGRA2GRAY);
        else if (frame.channels() == 3)
            cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
        else
            gray = frame;
        csv << i << ',' << startMs << ',' << durationMs << ',' << cv::mean(gray)[0] << '\n';
        startMs += durationMs;
    }

    if (!asset.audio || asset.audio->empty())
        return;
    const AudioClip& audio = *asset.audio;
    std::ofstream wav(directory / "audio.wav", std::ios::binary | std::ios::trunc);
    const auto put32 = [&](uint32_t value) { wav.write(reinterpret_cast<const char*>(&value), 4); };
    const auto put16 = [&](uint16_t value) { wav.write(reinterpret_cast<const char*>(&value), 2); };
    const auto dataBytes = static_cast<uint32_t>(audio.samples.size() * sizeof(int16_t));
    wav.write("RIFF", 4);
    put32(36 + dataBytes);
    wav.write("WAVEfmt ", 8);
    put32(16);
    put16(1);   // PCM
    put16(static_cast<uint16_t>(audio.channels));
    put32(static_cast<uint32_t>(audio.sampleRate));
    put32(static_cast<uint32_t>(audio.sampleRate * audio.channels * 2));
    put16(static_cast<uint16_t>(audio.channels * 2));
    put16(16);
    wav.write("data", 4);
    put32(dataBytes);
    wav.write(reinterpret_cast<const char*>(audio.samples.data()), dataBytes);
}


// 色彩管理自检：并行与串行必须逐字节一致，恒等变换必须被跳过。
//
// 为什么做成程序里的一个模式而不是单元测试：applyToMat 吃的是 cv::Mat，
// 而测试工程没有链接 OpenCV，为这一条把 OpenCV 引进去代价太大。
// 这里用的是和正式路径完全相同的那份代码。

// PNG 快路径自检：对同一批文件，快路径和 OpenCV 必须给出逐字节相同的结果。
//
// 这是整条快路径唯一的安全网。PNG 的边角多（滤波器组合、行尾、16 位字节序、
// 通道顺序、奇数宽度），解错了不会崩也不会报错，只会把图画歪。
// 所以比的是「和生产路径完全一样的那个调用」——cv::imdecodeanimation，
// 而不是 cv::imdecode：静态 PNG 在产品里走的就是前者。
//
// 自检会绕过快路径的文件大小门槛，好让语料里那些小 PNG 也进来一起比。
static int runPngDecodeSelfTest(const std::wstring& directory, const std::wstring& resultPath) {
    std::ofstream result(std::filesystem::path(resultPath), std::ios::trunc);
    if (!result)
        return 3;

    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) {
        result << "SKIPPED\t目录不存在：" << jarkUtils::wstringToUtf8(directory) << '\n';
        return 0;
    }

    int compared = 0, skipped = 0, failed = 0;
    std::wstring firstFailure;

    for (std::filesystem::recursive_directory_iterator it(directory,
             std::filesystem::directory_options::skip_permission_denied, error), end;
         it != end; it.increment(error)) {
        if (error)
            break;
        if (!it->is_regular_file(error))
            continue;
        auto extension = it->path().extension().wstring();
        std::transform(extension.begin(), extension.end(), extension.begin(), ::towlower);
        if (extension != L".png" && extension != L".apng")
            continue;

        std::ifstream file(it->path(), std::ios::binary | std::ios::ate);
        if (!file)
            continue;
        const auto size = static_cast<std::size_t>(file.tellg());
        if (size == 0 || size > (512u << 20))
            continue;
        std::vector<std::uint8_t> bytes(size);
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
            continue;

        if (!PngFastDecode::isSupported(bytes, /*ignoreSizeLimit*/ true)) {
            ++skipped;
            continue;
        }

        cv::Mat fast;
        if (!PngFastDecode::decode(bytes, fast, /*ignoreSizeLimit*/ true)) {
            // isSupported 说行、decode 说不行，这本身就是个要查的不一致
            ++failed;
            if (firstFailure.empty())
                firstFailure = it->path().wstring() + L"：isSupported 通过但 decode 失败";
            continue;
        }

        cv::Animation animation;
        if (!cv::imdecodeanimation(
                cv::Mat(1, static_cast<int>(bytes.size()), CV_8UC1, bytes.data()), animation) ||
            animation.frames.empty()) {
            ++skipped;      // OpenCV 自己都解不了，没有可比的基准
            continue;
        }
        const cv::Mat& reference = animation.frames.front();

        const bool sameShape = fast.rows == reference.rows && fast.cols == reference.cols &&
            fast.type() == reference.type();
        bool samePixels = sameShape;
        if (sameShape) {
            const std::size_t rowBytes = static_cast<std::size_t>(fast.cols) * fast.elemSize();
            for (int y = 0; y < fast.rows && samePixels; ++y) {
                samePixels = std::memcmp(fast.ptr(y), reference.ptr(y), rowBytes) == 0;
            }
        }

        if (!sameShape || !samePixels) {
            ++failed;
            if (firstFailure.empty()) {
                firstFailure = it->path().wstring() +
                    (sameShape ? L"：像素不一致" : L"：尺寸或类型不一致");
            }
        }
        ++compared;
    }

    if (failed > 0) {
        result << "ERROR\tcompared=" << compared << "\tfailed=" << failed
            << "\tfirst=" << jarkUtils::wstringToUtf8(firstFailure) << '\n';
        return 2;
    }
    result << "OK\tcompared=" << compared << "\tskipped=" << skipped << '\n';
    return 0;
}

// 固定菜单键的生产路由自检。
// 修改的只是自检线程的键盘状态，不向用户桌面发送按键；仍走生产 OnKeyDown。
static int runMenuKeySelfTest(const std::wstring& resultPath) {
    std::ofstream result(std::filesystem::path(resultPath), std::ios::trunc);
    if (!result)
        return 3;
    MSG message{};
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE); // 建立本线程消息队列
    BYTE original[256]{};
    if (!GetKeyboardState(original))
        return 3;
    struct RestoreKeys {
        BYTE* state;
        ~RestoreKeys() { SetKeyboardState(state); }
    } restore{ original };
    auto app = std::make_unique<HuabangImageViewerApp>();
    auto* bindings = GlobalVar::settingParameter.reserve;
    for (std::size_t index = 0; index < ShortcutConfig::DEFAULT_BINDINGS.size(); ++index)
        bindings[ShortcutConfig::BINDING_BASE_INDEX + index] = 0;
    // 直接制造旧配置冲突，验证即使绕过校验，固定入口仍先于「退出」执行。
    bindings[ShortcutConfig::BINDING_BASE_INDEX +
        ShortcutConfig::actionIndex(ShortcutConfig::Action::CloseViewer)] =
        ShortcutConfig::binding(VK_F10, ShortcutConfig::MODIFIER_SHIFT);
    int failures = 0;
    int cases = 0;
    for (uint32_t rightClickAction : { 0u, 1u }) {
        GlobalVar::settingParameter.rightClickAction = rightClickAction;
        for (uint32_t modifiers : { ShortcutConfig::MODIFIER_SHIFT, 0u,
            ShortcutConfig::MODIFIER_SHIFT | ShortcutConfig::MODIFIER_CONTROL,
            ShortcutConfig::MODIFIER_SHIFT | ShortcutConfig::MODIFIER_ALT }) {
            BYTE keys[256]{};
            keys[VK_SHIFT] = (modifiers & ShortcutConfig::MODIFIER_SHIFT) ? 0x80 : 0;
            keys[VK_CONTROL] = (modifiers & ShortcutConfig::MODIFIER_CONTROL) ? 0x80 : 0;
            keys[VK_MENU] = (modifiers & ShortcutConfig::MODIFIER_ALT) ? 0x80 : 0;
            const bool set = SetKeyboardState(keys) != FALSE;
            app->ctrlIsPressing = keys[VK_CONTROL] != 0;
            app->OnKeyDown(VK_F10);
            const bool posted = PeekMessageW(&message, nullptr,
                WM_CONTEXTMENU, WM_CONTEXTMENU, PM_REMOVE) != FALSE;
            const bool expected = modifiers == ShortcutConfig::MODIFIER_SHIFT;
            const bool passed = set && posted == expected &&
                (!posted || message.lParam == -1) &&
                app->operateQueue.get().action == ActionENUM::none;
            result << (passed ? "PASS" : "FAIL") << '\t' << rightClickAction
                << '\t' << modifiers << '\n';
            ++cases;
            if (!passed) ++failures;
        }
    }
    result << "SUMMARY\t" << cases << '\t' << failures << '\n';
    return failures == 0 ? 0 : 2;
}

// 用真实字体与真实绘制路径验证：按测得宽度绘制不得把完整提示变成末尾省略号。
static int runToastTextSelfTest(const std::wstring& resultPath) {
    std::ofstream result(std::filesystem::path(resultPath), std::ios::trunc);
    if (!result)
        return 3;
    TextDrawer drawer;
    int failures = 0;
    int cases = 0;
    for (const int size : { 16, 20, 32 }) {
        drawer.setSize(size);
        for (uint32_t language = 0; language < 3; ++language) {
            const auto text = jarkUtils::wstringToUtf8(OperationToast::success(
                OperationToast::Action::Recycle, L"three.png", language));
            const int width = drawer.measureWidth(text.c_str(), true);
            cv::Mat reference(size * 3, 2048, CV_8UC4, cv::Scalar(20, 40, 20, 255));
            cv::Mat bounded = reference.clone();
            drawer.putAlignLeft(reference, { 0, 0, reference.cols, reference.rows },
                text.c_str(), 0xFFE8F7EDu);
            drawer.putAlignLeft(bounded, { 0, 0, width, bounded.rows },
                text.c_str(), 0xFFE8F7EDu);
            const bool equal = cv::norm(reference, bounded, cv::NORM_INF) == 0;
            result << (equal ? "PASS" : "FAIL") << '\t' << size << '\t' << language
                << '\t' << width << '\n';
            ++cases;
            if (!equal)
                ++failures;
        }
    }
    result << "SUMMARY\t" << cases << '\t' << failures << '\n';
    return failures == 0 ? 0 : 2;
}

// 信息面板「纯文字」模式在沉浸显示里留下黑色条块（论坛 126）的生产路径自检。
// 照 drawExifInfo 的画法：整宽矩形、先画黑色投影再画白字，底是沉浸显示图外那层半透明黑（预乘 alpha）。
// 文字右边、没有字形的像素必须原样不动——原先 drawNativeText 把整块矩形的 alpha 都写成 255，
// 半透明的黑就成了一整条不透明的黑。
static int runTextOverlaySelfTest(const std::wstring& resultPath) {
    std::ofstream out(std::filesystem::path(resultPath), std::ios::binary);
    int failures = 0;
    const auto check = [&](bool ok, const std::string& name) {
        out << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };
    const cv::Vec4b translucent(0, 0, 0, 153), opaqueImage(40, 120, 200, 255);
    cv::Mat canvas(120, 900, CV_8UC4, cv::Scalar(translucent[0], translucent[1], translucent[2], translucent[3]));
    canvas(cv::Rect(0, 0, 120, canvas.rows)).setTo(cv::Scalar(opaqueImage[0], opaqueImage[1], opaqueImage[2], opaqueImage[3]));
    const cv::Mat before = canvas.clone();
    TextDrawer drawer;
    drawer.setSize(14);
    const char* rows[] = { "IMG_0001.png", "1920 x 1080  2.4 MB", "2026-11-30 16:04" };
    const int margin = 16, line = 24;
    int y = margin, textRight = 0;
    for (const char* value : rows) {
        const cv::Rect r{ margin, y, canvas.cols - margin * 2, line };
        drawer.putAlignLeft(canvas, { r.x + 1, r.y + 1, r.width, r.height }, value, 0xFF000000u);
        drawer.putAlignLeft(canvas, r, value, 0xFFFFFFFFu);
        textRight = std::max(textRight, margin + 1 + drawer.measureWidth(value));
        y += line;
    }
    const int clearFrom = textRight + 6;
    int changedClear = 0, opaqueTranslucent = 0, total = 0;
    for (int row = margin; row < y + 1 && row < canvas.rows; ++row) {
        for (int x = clearFrom; x < canvas.cols; ++x) {
            ++total;
            if (canvas.at<cv::Vec4b>(row, x) != before.at<cv::Vec4b>(row, x)) ++changedClear;
        }
        for (int x = 120; x < canvas.cols; ++x)
            if (canvas.at<cv::Vec4b>(row, x)[3] == 255) ++opaqueTranslucent;
    }
    out << "clearFrom=" << clearFrom << " changedClear=" << changedClear << "/" << total
        << " opaqueOverTranslucent=" << opaqueTranslucent << '\n';
    check(total > 0 && changedClear == 0,
        "text rows leave the translucent backdrop right of the text untouched (no black band)");
    check(opaqueTranslucent < (y - margin) * (clearFrom - 120),
        "only glyph pixels become opaque over the translucent backdrop");
    bool imageKept = true;
    for (int row = 0; row < canvas.rows; ++row)
        for (int x = 0; x < margin; ++x)
            imageKept = imageKept && canvas.at<cv::Vec4b>(row, x) == opaqueImage;
    check(imageKept, "opaque image pixels left of the text are untouched");
    bool glyphsDrawn = false;
    for (int row = margin; row < y && !glyphsDrawn; ++row)
        for (int x = margin; x < clearFrom && !glyphsDrawn; ++x) {
            const auto p = canvas.at<cv::Vec4b>(row, x);
            glyphsDrawn = p[3] == 255 && p[0] > 200 && p[1] > 200 && p[2] > 200;
        }
    check(glyphsDrawn, "white glyphs are still drawn opaque");
    out << (failures ? "FAIL" : "PASS") << '\n';
    return failures ? 1 : 0;
}

static int runColorSelfTest(const std::wstring& resultPath) {
    // 造一张有层次的图。纯色看不出变换有没有生效，也掩盖得了分块错位。
    const int width = 1920;
    const int height = 1200;          // 230 万像素，越过 applyToMat 的并行门槛
    cv::Mat source(height, width, CV_8UC3);
    for (int y = 0; y < height; ++y) {
        auto* row = source.ptr<uchar>(y);
        for (int x = 0; x < width; ++x) {
            row[x * 3 + 0] = static_cast<uchar>((x * 7 + y * 3) & 0xFF);
            row[x * 3 + 1] = static_cast<uchar>((x * 3 + y * 11) & 0xFF);
            row[x * 3 + 2] = static_cast<uchar>((x * 13 + y * 5) & 0xFF);
        }
    }

    // 一份和 sRGB 不同的 profile：宽色域原色 + gamma 2.2
    std::vector<uint8_t> wideGamut;
    {
        cmsCIExyY whitePoint{ 0.3127, 0.3290, 1.0 };
        cmsCIExyYTRIPLE primaries{
            { 0.680, 0.320, 1.0 },
            { 0.265, 0.690, 1.0 },
            { 0.150, 0.060, 1.0 } };
        cmsToneCurve* gamma = cmsBuildGamma(nullptr, 2.2);
        cmsToneCurve* curves[3]{ gamma, gamma, gamma };
        cmsHPROFILE profile = cmsCreateRGBProfile(&whitePoint, &primaries, curves);
        if (gamma)
            cmsFreeToneCurve(gamma);
        if (profile) {
            cmsUInt32Number size = 0;
            if (cmsSaveProfileToMem(profile, nullptr, &size) && size > 0) {
                wideGamut.resize(size);
                if (!cmsSaveProfileToMem(profile, wideGamut.data(), &size))
                    wideGamut.clear();
            }
            cmsCloseProfile(profile);
        }
    }

    std::ofstream result(std::filesystem::path(resultPath), std::ios::trunc);
    if (!result)
        return 3;
    if (wideGamut.empty()) {
        result << "ERROR\tcould not build a test ICC profile\n";
        return 2;
    }

    const std::vector<uint8_t> noProfile;

    // 恒等：两边都没 profile，或两边同一个 profile。整步都该被跳过，像素一个都不能动。
    cv::Mat identityBoth = source.clone();
    const bool skippedBoth = !ColorManager::applyToMat(identityBoth, noProfile, noProfile);
    cv::Mat identitySame = source.clone();
    const bool skippedSame = !ColorManager::applyToMat(identitySame, wideGamut, wideGamut);
    const bool identityUntouched =
        std::equal(source.datastart, source.dataend, identityBoth.datastart) &&
        std::equal(source.datastart, source.dataend, identitySame.datastart);

    // 整图走并行路径
    cv::Mat whole = source.clone();
    const auto wholeStart = std::chrono::steady_clock::now();
    const bool wholeApplied = ColorManager::applyToMat(whole, wideGamut, noProfile);
    const auto parallelUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - wholeStart).count();
    const bool wholeChanged = !std::equal(source.datastart, source.dataend, whole.datastart);

    // 同样内容按小块处理：每块都低于并行门槛，走的是串行路径
    cv::Mat tiled = source.clone();
    bool tiledApplied = true;
    const int tileRows = 200;         // 1920x200 = 38 万像素
    const auto tiledStart = std::chrono::steady_clock::now();
    for (int top = 0; top < height; top += tileRows) {
        const int rows = std::min(tileRows, height - top);
        cv::Mat tile = tiled(cv::Rect(0, top, width, rows)).clone();
        tiledApplied = ColorManager::applyToMat(tile, wideGamut, noProfile) && tiledApplied;
        tile.copyTo(tiled(cv::Rect(0, top, width, rows)));
    }

    const auto serialUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - tiledStart).count();
    const bool sameResult = std::equal(whole.datastart, whole.dataend, tiled.datastart);

    // 一张正正好 800x600、左上角像素又正好等于主题背景色的真图，必须照样做色彩管理。
    // 内置的「打不开」提示图原先就是靠这两个特征认的，于是这种真图（截图、UI 稿很
    // 容易撞上）会被当成提示图悄悄跳过，而且没有任何迹象。现在改成比 data 指针，
    // 只有真的是那一份母本才跳过。
    cv::Mat tipsLookalike(600, 800, CV_8UC4);
    for (int y = 0; y < tipsLookalike.rows; ++y) {
        auto* row = tipsLookalike.ptr<uint32_t>(y);
        for (int x = 0; x < tipsLookalike.cols; ++x)
            row[x] = static_cast<uint32_t>(0xFF000000u | ((x * 7 + y * 13) & 0x00FFFFFFu));
    }
    // 左上角抹成深色/浅色主题的背景色，把旧判据的两个条件都凑齐
    tipsLookalike.ptr<uint32_t>(0)[0] = deepTheme.BG;
    const cv::Mat tipsLookalikeSource = tipsLookalike.clone();
    const bool lookalikeApplied = ColorManager::applyToMat(tipsLookalike, wideGamut, noProfile);
    const bool lookalikeChanged = !std::equal(tipsLookalikeSource.datastart,
        tipsLookalikeSource.dataend, tipsLookalike.datastart);

    const bool success = skippedBoth && skippedSame && identityUntouched &&
        wholeApplied && wholeChanged && tiledApplied && sameResult &&
        lookalikeApplied && lookalikeChanged;

    result << (success ? "OK" : "ERROR")
        << "\tidentitySkipped=" << (skippedBoth && skippedSame ? 1 : 0)
        << "\tidentityUntouched=" << (identityUntouched ? 1 : 0)
        << "\ttransformApplied=" << (wholeApplied && wholeChanged ? 1 : 0)
        << "\tparallelMatchesSerial=" << (sameResult ? 1 : 0)
        << "\ttipsLookalikeStillManaged=" << (lookalikeApplied && lookalikeChanged ? 1 : 0)
        << "\tparallelUs=" << parallelUs
        << "\tserialUs=" << serialUs
        << "\n";
    return success ? 0 : 2;
}

static int runDecodeProbe(const std::wstring& imagePath, const std::wstring& resultPath,
    const std::wstring& dumpDirectory = {}) {
    ImageDatabase imageDatabase;
    const cv::Mat errorTips = imageDatabase.getErrorTipsMat();
    // 只走 myLoader：这个探针是格式语料的判定依据，结果必须与机器无关。
    // 走完整的 loader() 会把色彩管理算进去，而那一步取决于本机显示器有没有设
    // ICC profile，同一张图在不同机器上会给出不同的像素均值。
    // 想看各阶段耗时用 HUABANG_IMAGEVIEWER_STARTUP_TRACE（见 StartupTrace.h）。
    const auto decodeStarted = std::chrono::steady_clock::now();
    const ImageAsset asset = imageDatabase.myLoader(imagePath);
    const auto decodeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - decodeStarted).count();

    const cv::Mat* decodedFrame = nullptr;
    if (!asset.primaryFrame.empty()) {
        decodedFrame = &asset.primaryFrame;
    }
    else if (!asset.frames.empty()) {
        decodedFrame = &asset.frames.front();
    }

    const bool isErrorPlaceholder = decodedFrame != nullptr
        && decodedFrame->data == errorTips.data
        && decodedFrame->cols == errorTips.cols
        && decodedFrame->rows == errorTips.rows;
    const bool success = asset.format != ImageFormat::None
        && decodedFrame != nullptr
        && !decodedFrame->empty()
        && !isErrorPlaceholder;

    std::ofstream result(std::filesystem::path(resultPath), std::ios::trunc);
    if (!result) {
        return 3;
    }

    const char* format = asset.format == ImageFormat::Animated ? "animated"
        : asset.format == ImageFormat::Still ? "still"
        : "none";

    // 通道数与最小 alpha：只报尺寸的话，「带透明的图能打开」证明不了透明通道
    // 还在——解码器把 alpha 丢掉、或整层填成不透明，尺寸一样对得上。
    // minAlpha 取解码结果里最小的 alpha 值；无 alpha 通道时记 255。
    const int channels = decodedFrame ? decodedFrame->channels() : 0;
    int minAlpha = 255;
    int meanAlpha = 255;
    if (decodedFrame && channels == 4) {
        cv::Mat planes[4];
        cv::split(*decodedFrame, planes);
        double lowest = 0.0;
        cv::minMaxLoc(planes[3], &lowest, nullptr);

        // 满量程必须按 Mat 的实际深度取，不能按字节宽度猜：
        // 浮点图的 alpha 是 0~1，按 65535 归一化会把「完全不透明」算成 0，
        // 于是不透明的 32 位 PSD / EXR 会被误报成全透明。
        double fullScale = 255.0;
        switch (decodedFrame->depth()) {
        case CV_8U:  case CV_8S:  fullScale = 255.0;   break;
        case CV_16U: case CV_16S: fullScale = 65535.0; break;
        case CV_32S:              fullScale = 2147483647.0; break;
        case CV_32F: case CV_64F: fullScale = 1.0;     break;
        default:                  fullScale = 255.0;   break;
        }
        minAlpha = static_cast<int>(std::lround(
            std::clamp(lowest / fullScale, 0.0, 1.0) * 255.0));
        // 平均值用来区分「整层 alpha 都错了」和「只有少数像素偏低」，
        // 只看最小值分不出这两种情况，而它们的严重程度差很远。
        meanAlpha = static_cast<int>(std::lround(
            std::clamp(cv::mean(planes[3])[0] / fullScale, 0.0, 1.0) * 255.0));
    }

    // 各通道均值：alpha 出问题时要能立刻分清「只有 alpha 错」还是「整张图都错」，
    // 这两种情况的修法完全不同。
    int meanB = 0, meanG = 0, meanR = 0;
    if (decodedFrame && !decodedFrame->empty() && channels >= 3) {
        double fullScale = 255.0;
        switch (decodedFrame->depth()) {
        case CV_16U: case CV_16S: fullScale = 65535.0; break;
        case CV_32F: case CV_64F: fullScale = 1.0;     break;
        default: break;
        }
        const auto means = cv::mean(*decodedFrame);
        const auto scale = [fullScale](double value) {
            return static_cast<int>(std::lround(std::clamp(value / fullScale, 0.0, 1.0) * 255.0));
        };
        meanB = scale(means[0]);
        meanG = scale(means[1]);
        meanR = scale(means[2]);
    }

    // Mat 深度也报出来：alpha 归一化依赖它，出问题时不至于只能靠猜
    const char* depthName = "?";
    if (decodedFrame) {
        switch (decodedFrame->depth()) {
        case CV_8U:  depthName = "8U";  break;
        case CV_8S:  depthName = "8S";  break;
        case CV_16U: depthName = "16U"; break;
        case CV_16S: depthName = "16S"; break;
        case CV_32S: depthName = "32S"; break;
        case CV_32F: depthName = "32F"; break;
        case CV_64F: depthName = "64F"; break;
        default: break;
        }
    }

    result << (success ? "OK" : "ERROR") << '\t'
        << (decodedFrame ? decodedFrame->cols : 0) << '\t'
        << (decodedFrame ? decodedFrame->rows : 0) << '\t'
        << asset.frames.size() << '\t'
        << format << '\t'
        << channels << '\t'
        << minAlpha << '\t'
        << depthName << '\t'
        << meanAlpha << '\t'
        << meanB << ',' << meanG << ',' << meanR << '\t'
        // 第 11~14 列：实况按时间戳的总时长，以及随视频录下的声音（没有则全为 0）
        << MotionTiming::totalMs(asset.frameDurations) << '\t'
        << (asset.audio ? asset.audio->sampleRate : 0) << '\t'
        << (asset.audio ? asset.audio->channels : 0) << '\t'
        << (asset.audio ? asset.audio->durationMs() : 0) << '\t'
        << (asset.embeddedRawPreview ? 1 : 0) << '\t' << decodeMilliseconds << '\n';
    if (!dumpDirectory.empty())
        dumpMotionForProbe(asset, dumpDirectory);
    if (!dumpDirectory.empty() && decodedFrame && success) {
        std::vector<uint8_t> encoded;
        cv::imencode(".png", *decodedFrame, encoded);
        std::ofstream png(std::filesystem::path(dumpDirectory) / "primary.png", std::ios::binary);
        png.write(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        std::ofstream metadata(std::filesystem::path(dumpDirectory) / "metadata.txt", std::ios::binary);
        metadata << "embeddedRawPreview=" << (asset.embeddedRawPreview ? 1 : 0) << '\n' << asset.exifInfo;
    }
    return success ? 0 : 2;
}

int WINAPI wWinMain(
    _In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE hPrevInstance,
    _In_ LPWSTR lpCmdLine,
    _In_ int nCmdShow)
{
#ifndef NDEBUG
    AllocConsole();
    FILE* stream;
    freopen_s(&stream, "CON", "w", stdout);//重定向标准输出流
    freopen_s(&stream, "CON", "w", stderr);//重定向错误输出流

    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif

    //test();

    StartupTrace::initialize();
    StartupTrace::mark("wWinMain");
    RegistryTestSandbox registryTestSandbox;
    if (!registryTestSandbox.valid) return ERROR_INVALID_PARAMETER;

    // 限制 PPL 默认调度器最多 4 线程, 必须在任何 concurrency::parallel_* 调用之前设置。
    {
        concurrency::SchedulerPolicy policy(2,
            concurrency::MinConcurrency, 1,
            concurrency::MaxConcurrency, 4);
        concurrency::Scheduler::SetDefaultSchedulerPolicy(policy);
    }

    // OpenCV keeps OpenEXR disabled unless this opt-in is present before the
    // first image-codec call. EXR is an advertised Huabang ImageViewer format.
    ::SetEnvironmentVariableW(L"OPENCV_IO_ENABLE_OPENEXR", L"1");
    ::_wputenv_s(L"OPENCV_IO_ENABLE_OPENEXR", L"1");

    // imgcodecs 的尺寸上限不在这里设：OPENCV_IO_MAX_IMAGE_WIDTH / HEIGHT / PIXELS
    // 在 loadsave.cpp 里是命名空间作用域的 static const，CRT 早在进入本函数之前就
    // 初始化完了，这里再设环境变量没有任何作用。上限改在 OpenCV 自己的源码里，
    // 见 scripts/build-opencv-slim.ps1。

    StartupTrace::mark("beforeExiv2");
    Exiv2::enableBMFF();
    StartupTrace::mark("afterExiv2");

    // 视觉样式要先初始化公共控件，设置页的原生勾选框与单选钮才走当前系统主题。
    INITCOMMONCONTROLSEX commonControls{ sizeof(INITCOMMONCONTROLSEX),
        ICC_STANDARD_CLASSES | ICC_TAB_CLASSES | ICC_LINK_CLASS };
    ::InitCommonControlsEx(&commonControls);

    ::HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
    if (!SUCCEEDED(::CoInitialize(nullptr)))
        return 0;

    int argumentCount = 0;
    LPWSTR* arguments = ::CommandLineToArgvW(::GetCommandLineW(), &argumentCount);
    if(arguments&&argumentCount>=2&&argumentCount<=3&&(std::wstring_view(arguments[1])==L"--screen-picker"||std::wstring_view(arguments[1])==L"--color-panel")&&
        (argumentCount==2||(std::wstring_view(arguments[1])==L"--color-panel"&&std::wstring_view(arguments[2])==L"--service"))) {
        const bool panel=std::wstring_view(arguments[1])==L"--color-panel";
        const bool service=argumentCount==3;
        wchar_t module[32768]{};GetModuleFileNameW(nullptr,module,32768);
        const auto directory=std::filesystem::path(module).parent_path();
        LegacyRegistration::migrateSettingFiles(directory);
        GlobalVar::settingPath=(directory/L"huabang-imageviewer.db").wstring();
        // 只读已有语言/主题，独立工具不创建看图窗口、不迁移或改写DB。
        SettingParameter settings;
        std::ifstream file(directory/L"huabang-imageviewer.db",std::ios::binary);
        if(file.read(reinterpret_cast<char*>(&settings),sizeof(settings))){settings.ValidateParameters();GlobalVar::settingParameter=settings;}
        GlobalVar::isSystemDarkMode=jarkUtils::getSystemDarkMode();
        GlobalVar::isCurrentUIDarkMode=GlobalVar::settingParameter.UI_Mode==0?GlobalVar::isSystemDarkMode:GlobalVar::settingParameter.UI_Mode==2;
        LocalFree(arguments);
        int result=0;
        if(panel)ScreenColorWindow::runStandalone(false,service);
        else {
            const auto state=ScreenPickerSession::runStandalone(directory/L"huabang-imageviewer.color-picker.ini",GlobalVar::isCurrentUIDarkMode);
            if(state==ScreenPickerSession::Selected)ScreenColorWindow::runStandalone(true);
            else if(state==ScreenPickerSession::CaptureFailed||state==ScreenPickerSession::StartFailed){MessageBoxW(nullptr,trW(L"无法读取当前桌面",L"Cannot capture this desktop",L"無法讀取目前桌面"),L"Huabang ImageViewer",MB_OK|MB_ICONWARNING);result=2;}
        }
        StartupTrace::mark("standalone.beforeCoUninitialize");CoUninitialize();StartupTrace::mark("standalone.finished");return result;
    }
    if(arguments && argumentCount==3 && std::wstring_view(arguments[1])==L"--settings-layout-selftest") {
        const bool okay=Setting::layoutSelfTest(arguments[2]);LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments && argumentCount==3 && std::wstring_view(arguments[1])==L"--picker-layout-selftest") {
        const bool okay=ScreenPickerSession::layoutSelfTest(arguments[2]);LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments && argumentCount==3 && std::wstring_view(arguments[1])==L"--screen-picker-selftest") {
        const bool okay=ScreenPickerSession::selfTest(std::filesystem::path(arguments[2]));
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==4&&std::wstring_view(arguments[1])==L"--psd-layer-audit") {
        bool okay=false;
        try{okay=PsdDock::audit(arguments[2],std::filesystem::path(arguments[3]));}catch(...){}
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==4&&std::wstring_view(arguments[1])==L"--psd-visibility-audit") {
        bool okay=false;try{okay=PsdDock::visibilityAudit(arguments[2],std::filesystem::path(arguments[3]));}catch(...){}
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==3&&std::wstring_view(arguments[1])==L"--original-save-selftest"){
        bool okay=false;try{okay=ImageExportJob::originalSaveSelfTest(arguments[2]);}catch(...){}
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==3&&std::wstring_view(arguments[1])==L"--home-render"){
        // 首页（三语 × 浅/深色，144 DPI）渲染成 PNG，改首页外观时人工核对
        std::filesystem::create_directories(arguments[2]);bool okay=true;
        const auto savedLanguage=GlobalVar::settingParameter.UI_LANG;const bool savedDark=GlobalVar::isCurrentUIDarkMode;
        try{
            ImageDatabase db;
            db.homeVersionLine=std::format("{}  ·  {}  ·  {}",jarkUtils::wstringToUtf8(appVersion),BuildInfo::commitId(),BuildInfo::buildTime());
            for(int language=0;language<3;++language)for(bool dark:{false,true}){
                GlobalVar::settingParameter.UI_LANG=language;GlobalVar::isCurrentUIDarkMode=dark;
                const auto image=db.getHomeMat(144);
                okay&=!image.empty()&&cv::imwrite((std::filesystem::path(arguments[2])/std::format(L"home-lang{}-dark{}.png",language,dark?1:0)).string(),image);
            }
        }catch(...){okay=false;}
        GlobalVar::settingParameter.UI_LANG=savedLanguage;GlobalVar::isCurrentUIDarkMode=savedDark;
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==3&&std::wstring_view(arguments[1])==L"--color-panel-render"){
        // 把颜色面板各页（浅/深色）渲染成 PNG，供改界面时人工核对；窗口放在屏幕外，不发键鼠。
        std::filesystem::create_directories(arguments[2]);const bool okay=ScreenColorWindow::renderToDirectory(arguments[2]);
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==3&&std::wstring_view(arguments[1])==L"--color-panel-offscreen-selftest"){
        GlobalVar::settingPath=(std::filesystem::absolute(arguments[2]).parent_path()/L"huabang-imageviewer.db").wstring();
        bool okay=false;try{okay=ScreenColorWindow::offscreenSelfTest();std::ofstream report(std::filesystem::path(arguments[2]),std::ios::binary);report<<ScreenColorWindow::diagnostics();}catch(...){}
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==4&&std::wstring_view(arguments[1])==L"--transform-render-selftest"){
        bool okay=false;try{okay=HuabangImageViewerApp::transformRenderSelfTest(arguments[2],arguments[3]);}catch(...){}
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==4&&std::wstring_view(arguments[1])==L"--psd-dock-selftest") {
        bool okay=false;
        try{okay=PsdDock::selfTest(arguments[2],std::filesystem::path(arguments[3]));}catch(...){}
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if(arguments&&argumentCount==4&&std::wstring_view(arguments[1])==L"--image-tools-selftest") {
        const bool picker=ScreenColorWindow::selfTest();
        const bool layers=PsdLayersWindow::selfTest(arguments[2]);
        std::ofstream result(std::filesystem::path(arguments[3]),std::ios::binary);
        result<<"picker="<<picker<<"\nlayers="<<layers<<"\n"<<ScreenColorWindow::diagnostics()<<"\n";
        LocalFree(arguments);CoUninitialize();return picker&&layers?0:2;
    }
    if(arguments&&argumentCount==7&&std::wstring_view(arguments[1])==L"--export-copy-probe") {
        const auto target=std::filesystem::path(arguments[3]);
        const auto extension=target.extension().wstring();
        const bool okay=ImageExportJob::save(arguments[2],target,_wtoi(arguments[4]),_wtoi(arguments[5])!=0,_wtoi(arguments[6])!=0,extension==L".jpg"||extension==L".jpeg");
        LocalFree(arguments);CoUninitialize();return okay?0:2;
    }
    if (arguments != nullptr && argumentCount == 4
        && std::wstring_view(arguments[1]) == L"--png-decode-selftest") {
        const int selfTestResult = runPngDecodeSelfTest(arguments[2], arguments[3]);
        ::LocalFree(arguments);
        ::CoUninitialize();
        return selfTestResult;
    }
    if (arguments != nullptr && argumentCount == 3
        && std::wstring_view(arguments[1]) == L"--menu-key-selftest") {
        const int selfTestResult = runMenuKeySelfTest(arguments[2]);
        ::LocalFree(arguments);
        ::CoUninitialize();
        return selfTestResult;
    }
    if (arguments != nullptr && argumentCount == 3
        && std::wstring_view(arguments[1]) == L"--toast-text-selftest") {
        const int selfTestResult = runToastTextSelfTest(arguments[2]);
        ::LocalFree(arguments);
        ::CoUninitialize();
        return selfTestResult;
    }
    if (arguments != nullptr && argumentCount == 3
        && std::wstring_view(arguments[1]) == L"--text-overlay-selftest") {
        const int selfTestResult = runTextOverlaySelfTest(arguments[2]);
        ::LocalFree(arguments);
        ::CoUninitialize();
        return selfTestResult;
    }
    if (arguments != nullptr && argumentCount == 3
        && std::wstring_view(arguments[1]) == L"--color-selftest") {
        const int selfTestResult = runColorSelfTest(arguments[2]);
        ::LocalFree(arguments);
        ::CoUninitialize();
        return selfTestResult;
    }
    if (arguments != nullptr && (argumentCount == 4 || argumentCount == 5)
        && std::wstring_view(arguments[1]) == L"--decode-probe") {
        const int probeResult = runDecodeProbe(arguments[2], arguments[3],
            argumentCount == 5 ? std::wstring(arguments[4]) : std::wstring{});
        ::LocalFree(arguments);
        ::CoUninitialize();
        return probeResult;
    }
    // 安装脚本装新版时调一次：旧版（YeImageViewer）注册过的文件关联搬到这份新装的 exe 上（见 LegacyRegistration.h）
    if (arguments != nullptr && argumentCount == 2 && std::wstring_view(arguments[1]) == L"--migrate-legacy-registration") {
        const auto migrated = LegacyRegistration::migrateRegistry(jarkUtils::getCurrentAppPath(), true);
        ::LocalFree(arguments);
        ::CoUninitialize();
        return migrated.associationsOk ? 0 : 1;
    }
    // 安装脚本装完就调一次，把程序登记进右键「打开方式」，省得用户每次翻 exe 路径。
    if (arguments != nullptr && argumentCount == 2 &&
        (std::wstring_view(arguments[1]) == L"--register-open-with" ||
            std::wstring_view(arguments[1]) == L"--unregister-open-with")) {
        const bool registering = std::wstring_view(arguments[1]) == L"--register-open-with";
        std::vector<std::wstring> extensions;
        for (const auto& item : jarkUtils::splitString(SettingParameter::defaultExtList, ","))
            extensions.push_back(jarkUtils::utf8ToWstring(item));
        const auto appPath = jarkUtils::getCurrentAppPath();
        const bool ok = registering ?
            OpenWithRegistrar::registerApplication(appPath, extensions) :
            OpenWithRegistrar::unregisterApplication(appPath, extensions);
        OpenWithRegistrar::notifyShell();
        ::LocalFree(arguments);
        ::CoUninitialize();
        return ok ? 0 : 1;
    }
    if (arguments != nullptr) {
        ::LocalFree(arguments);
    }

    wstring filePath = lpCmdLine;
    if (!filePath.empty() && filePath.front() == '\"') {
        filePath = filePath.substr(1);
    }
    if (!filePath.empty() && filePath.back() == '\"') {
        filePath.pop_back();
    }

    StartupTrace::mark("beforeConstruct");
    // 改名前注册过的文件关联按新名字重做一次（只在 HKCU\Software\YeImageViewer 还在时，见 LegacyRegistration.h）
    LegacyRegistration::migrateRegistry();
    HuabangImageViewerApp app(!filePath.empty());
    app.setStartupImagePath(filePath);
    StartupTrace::mark("afterConstruct");
    if (SUCCEEDED(app.InitWindow(hInstance))) {
        StartupTrace::mark("afterInitWindow");
        app.initOpenFile(filePath, /*keepWarmCache*/ true);
        StartupTrace::mark("afterInitOpenFile");
        app.applyConfiguredOpenMode();
        app.DrawScene();
        StartupTrace::mark("afterFirstDraw");
        app.ShowInitialWindow();
        StartupTrace::mark("afterShowWindow");
        app.Run();
    }
    else {
        MessageBoxW(NULL, getUIStringW(13), getUIStringW(14), MB_ICONERROR);
    }

    ::CoUninitialize();
    return 0;
}

void test() {
    std::ifstream file("D:\\Downloads\\test\\22.wp2", std::ios::binary);
    auto buf = std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});

    exit(0);
}
