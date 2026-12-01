#pragma once

#include <iostream>
#include <format>
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <mutex>
#include <semaphore>
#include <string>
#include <vector>
#include <array>
#include <set>
#include <map>
#include <unordered_set>
#include <unordered_map>
#include <stdexcept>
#include <ranges>
#include <span>
#include <print>

#include "ExternalEditorConfig.h"
#include "FileTargetConfig.h"

using std::vector;
using std::string;
using std::wstring;
using std::string_view;
using std::wstring_view;
using std::set;
using std::map;
using std::unordered_set;
using std::unordered_map;

#include "framework.h"
#include "resource.h"
#include "ShortcutConfig.h"
#include "ViewerOptions.h"
#include "ViewingOptions.h"
#include "PanPolicy.h"
#include "KineticPan.h"
#include "AudioClip.h"

#include "psapi.h"
#include <dxgi.h>
#include <dxgi1_2.h>
#include <D3D11.h>
#include <dcomp.h>
#include <wincodec.h>
#include <imm.h>
#include <commdlg.h>
#include <shellapi.h>
#include <winspool.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <mfapi.h>
#include <mfidl.h>
#include <shlwapi.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wmcodecdsp.h>
#include <shlobj.h>
#include <commctrl.h>
#include <strmif.h>

#define SECURITY_WIN32
#include <sspi.h>

#pragma comment(lib, "Psapi.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "Winmm.lib")
#pragma comment(lib ,"imm32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "Shlwapi.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "wmcodecdspuuid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")

// 启用 ComCtl32 v6 视觉样式，否则原生控件是 Win95 时代的经典外观：设置页的勾选框
// 会画成方框加勾，而不是当前系统主题的样式，深色下也无法正确着色。
#pragma comment(linker, "\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "Secur32.lib")
#pragma comment(lib, "Crypt32.lib")
#pragma comment(lib, "Cfgmgr32.lib")
#pragma comment(lib, "Iphlpapi.lib")
#pragma comment(lib, "Bcrypt.lib")
#pragma comment(lib, "Strmiids.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "ntdll.lib")
#pragma comment(lib, "userenv.lib")

#include <opencv2/core.hpp>
#include <opencv2/opencv.hpp>
#include <opencv2/highgui.hpp>

#include "stringRes.h"
#include "ConfigFile.h"
#include "UiLanguage.h"
#include "BackgroundRenderer.h"
#include "BackgroundOptions.h"
#include "PrintOptions.h"
#include "EscapeBehavior.h"
#include "OverlayLayout.h"

inline const int MIN_VIDEO_BUFF_SIZE = 65536; // 64KiB 视频数据最小尺寸，过小可能是无效数据
inline const int MAX_VIDEO_FRAMES = 120;      // 最大解码帧数，过大可能导致内存占用过高

struct ThemeColor {
    uint32_t FG_LIGHT;   // 文字颜色 浅
    uint32_t FG;         // 文字颜色
    uint32_t FG_DEEP;    // 文字颜色 深
    uint32_t BG_LIGHT;   // 背景颜色 浅
    uint32_t BG;         // 背景颜色
    uint32_t BG_DEEP;    // 背景颜色 深

    uint32_t BG_TAG;     // 标签栏背景
    uint32_t BG_BTN;     // 按钮背景
    uint32_t CHECK;      // 选中背景
    uint32_t BLACK_GRID; // 深色棋盘格子
    uint32_t WHITE_GRID; // 浅色棋盘格子

    uint32_t VER;        // 版本文字颜色
};

inline constexpr ThemeColor deepTheme{
    0xFFF6F8FE, 0xFFF1F3F9, 0xFFECEEF4, 0xFF666666, 0xFF1F2024, 0xFF1A1B1F,
    0xFF3E4048, 0xFF666666, 0xFF006AA4, 0xFFEBEBEB, 0xFFF5F5F5, 0xFFBCB4EF,
};
inline constexpr ThemeColor lightTheme{
    0xFF666666, 0xFF1F2024, 0xFF1A1B1F, 0xFFF6F8FE, 0xFFF1F3F9, 0xFFECEEF4,
    0xFFCDD7E8, 0xFFCDD7E8, 0xFF4CC2FF, 0xFFEBEBEB, 0xFFF5F5F5, 0xFF3C26BA,
};

// 不要随意更改此结构体的成员顺序或大小，否则会导致设置文件无法兼容
// 设置文件大小固定为4096字节
// 界面语言的取值与三选一工具都在 UiLanguage.h 里，那边不依赖 GlobalVar，
// 纯逻辑头和单元测试也能用。
inline constexpr uint32_t UI_LANG_COUNT = UiLanguage::COUNT;

// 首次运行时按系统界面语言猜一个。台湾、香港、澳门给繁體，其余中文地区给简体。
// zh-Hant 的 SUBLANG 就这三个，没有更细的分法，够用了。
inline uint32_t defaultUILanguage() {
    const LANGID language = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(language) != LANG_CHINESE)
        return 1;
    switch (SUBLANGID(language)) {
    case SUBLANG_CHINESE_TRADITIONAL:   // 台湾
    case SUBLANG_CHINESE_HONGKONG:
    case SUBLANG_CHINESE_MACAU:
        return 2;
    default:
        return 0;
    }
}

struct SettingParameter {
    // 常见格式
    // 默认关联（新用户、点「选择常用」）：supportExt 里的全部图片格式；webm 是视频、RAW 常交给修图软件开，
    // 都不默认勾，要的话点「全选」（维护者 2026-12-01：默认应用页里要能找到 psd 等）。
    static inline std::string_view defaultExtList{ 
        "apng,avif,avifs,blp,bmp,dds,dib,exr,gif,hdr,heic,heif,ico,icon,jfif,jp2,jpe,jpeg,jpg,jxl,jxr,lep,livp,pbm,pcx,pfm,pgm,pic,png,pnm,ppm,psb,psd,psdt,pxm,qoi,ras,sr,svg,tga,tif,tiff,webp,wp2" };

    uint8_t header[32];
    RECT rect{};                           // 窗口大小位置
    uint32_t showCmd = SW_NORMAL;          // 窗口模式

    uint32_t printerBrightness = 100;      // 亮度调整 (0 ~ 200)
    uint32_t printerContrast = 100;        // 对比度调整 (0 ~ 200)
    uint32_t printercolorMode = 1;         // 颜色打印模式 0=彩色, 1=灰度, 2=黑白文档, 3=黑白抖动
    bool printerInvertColors = false;      // 是否反相
    bool printerBalancedBrightness = false;// 是否均衡亮度 文档优化

    bool isOneToOnePreferred = false;      // 打开图片时优先1:1
    bool escapeClosesImage = false;          // 旧字段：按 Esc 是否关闭窗口。现已改为快捷键
                                             // Action::CloseImage，只在升级旧设置时读一次。
                                             // 结构固定 4096 字节，字段不能删。

    bool isAllowRotateAnimation = true;
    bool isAllowZoomAnimation = true;
    bool enableColorManagement = true;      // ICC色彩管理
    bool isNoteBeforeDelete = true;         // 删除前提示
    uint32_t switchImageAnimationMode = 0;  // 0: 无动画  1:上下滑动  2:左右滑动

    uint32_t pptOrder = 0;                  // 幻灯片模式  0: 顺序  1:逆序  2:随机
    uint32_t pptTimeout = 5;                // 幻灯片模式  切换间隔 1 ~ 300 秒

    uint32_t UI_Mode = 0;                   // 界面主题 0:跟随系统  1:浅色  2:深色
    uint32_t UI_LANG = 0;                   // 界面语言 0:简体中文  1:English  2:繁體中文

    uint32_t rightClickAction = 0;          // 右键点击行为  0:打开菜单  1:退出程序

    uint32_t backgroundMode = static_cast<uint32_t>(BackgroundMode::Checkerboard);
    uint32_t monitorSettingsVersion = 1;
    bool rememberLastMonitor = true;
    uint8_t monitorSettingsPadding[3]{};
    wchar_t lastMonitorDevice[CCHDEVICENAME]{};
    RECT monitorRelativeRect{};
    uint32_t reserve[777]{};

    char extCheckedListStr[800];

    SettingParameter() {
        memcpy(extCheckedListStr, defaultExtList.data(), defaultExtList.length() + 1);
        UI_LANG = defaultUILanguage();
        ShortcutConfig::initialize(reserve, std::size(reserve));
        ViewerOptions::initialize(reserve, std::size(reserve));
        ViewingOptions::initialize(reserve, std::size(reserve), false);
        PanOptions::initialize(reserve, std::size(reserve), false);
        KineticOptions::initialize(reserve, std::size(reserve));
        BackgroundOptions::initialize(reserve, std::size(reserve));
        PrintOptions::initialize(reserve, std::size(reserve));
    }

    SettingParameter(const SettingParameter& other) {
        memcpy(extCheckedListStr, defaultExtList.data(), defaultExtList.length() + 1);
        UI_LANG = defaultUILanguage();

        memcpy(this, &other, sizeof(SettingParameter));
        ValidateParameters();
    }

    SettingParameter& operator=(const SettingParameter& other) {
        if (this != &other) {
            memcpy(this, &other, sizeof(SettingParameter));
            ValidateParameters();
        }
        return *this;
    }

    // 检查参数
    void ValidateParameters() {
        // 窗口位置允许为负数，以兼容位于主显示器左侧或上方的显示器。
        if (rect.right <= rect.left) {
            rect.right = rect.left + 800; // 默认宽度
        }
        if (rect.bottom <= rect.top) {
            rect.bottom = rect.top + 600; // 默认高度
        }

        // 窗口模式检查 - 仅限 SW_MAXIMIZE SW_NORMAL
        if (showCmd != SW_NORMAL && showCmd != SW_MAXIMIZE) {
            showCmd = SW_NORMAL;
        }

        // 亮度调整范围检查 (0 ~ 200)
        if (printerBrightness > 200) printerBrightness = 100;

        // 对比度调整范围检查 (0 ~ 200)
        if (printerContrast > 200) printerContrast = 100;

        // 颜色模式检查 - 0=彩色, 1=灰度, 2=黑白文档, 3=黑白抖动
        if (printercolorMode > 3) printercolorMode = 1;

        // 动画模式检查 (0~2)
        if (switchImageAnimationMode > 2) switchImageAnimationMode = 0;

        // 幻灯片模式检查 (0~2)
        if (pptOrder > 2) pptOrder = 0;

        // 幻灯片切换间隔检查 (1~300秒)
        if (pptTimeout < 1) pptTimeout = 2;
        else if (pptTimeout > 300) pptTimeout = 5;

        // 界面主题检查 (0~2)
        if (UI_Mode > 2) UI_Mode = 0; // 超出范围则设为跟随系统

        // 语言检查：0 简体 / 1 English / 2 繁體
        if (UI_LANG >= UI_LANG_COUNT) UI_LANG = 0;

        // 右键点击行为检查 (0~1)
        if (rightClickAction > 1) rightClickAction = 0;

        // 背景模式检查 (0~4)，既有四个编号保持不变。
        backgroundMode = static_cast<uint32_t>(BackgroundRenderer::normalizeMode(backgroundMode));

        // 首次从旧版设置升级时启用显示器记忆；之后保留用户选择。
        if (monitorSettingsVersion != 1) {
            monitorSettingsVersion = 1;
            rememberLastMonitor = true;
            lastMonitorDevice[0] = L'\0';
            monitorRelativeRect = {};
        }
        lastMonitorDevice[CCHDEVICENAME - 1] = L'\0';

        const uint32_t previousShortcutVersion =
            ShortcutConfig::initialize(reserve, std::size(reserve));
        // 「Esc 关闭图片」以前是「行为」里的开关，现在是快捷键页里的一个动作。
        // 升级时按旧开关决定 Esc 绑不绑，否则关掉过这个开关的人会突然被 Esc 关掉窗口。
        if (previousShortcutVersion != 0 && previousShortcutVersion < 3) {
            ShortcutConfig::setBinding(reserve, ShortcutConfig::Action::CloseImage,
                escapeClosesImage ? ShortcutConfig::binding(VK_ESCAPE) : 0);
        }
        ViewerOptions::initialize(reserve, std::size(reserve));
        ViewingOptions::initialize(reserve, std::size(reserve), true, isOneToOnePreferred);
        isOneToOnePreferred = reserve[ViewingOptions::SCALE] == 1;
        PanOptions::initialize(reserve, std::size(reserve));
        KineticOptions::initialize(reserve, std::size(reserve));
        BackgroundOptions::initialize(reserve, std::size(reserve));
        PrintOptions::initialize(reserve, std::size(reserve));

        // 确保扩展名列表字符串以空字符结尾
        extCheckedListStr[sizeof(extCheckedListStr) - 1] = 0;
    }
};

static_assert(sizeof(SettingParameter) == 4096, "sizeof(SettingParameter) != 4096");
// 设置结构体就是配置文件的前 4096 字节，之后才是编辑器/目标/旋转的文本区。
// 两边对不上，文本区就会被错位读成乱码，或者被设置覆盖掉。
static_assert(sizeof(SettingParameter) == ConfigFile::HEAD_SIZE,
    "SettingParameter 的大小必须与 ConfigFile::HEAD_SIZE 一致");

struct rcFileInfo {
    uint8_t* ptr = nullptr;
    size_t size = 0;
};

union intUnion {
    uint32_t u32;
    uint8_t u8[4];
    intUnion() :u32(0) {}
    intUnion(uint32_t n) :u32(n) {}
    intUnion(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3) {
        u8[0] = b0;
        u8[1] = b1;
        u8[2] = b2;
        u8[3] = b3;
    }
    uint8_t& operator[](const int i) {
        return u8[i];
    }
    void operator=(const int i) {
        u32 = i;
    }
    void operator=(const uint32_t i) {
        u32 = i;
    }
    void operator=(const intUnion i) {
        u32 = i.u32;
    }
};

struct Cood {
    int x = 0;
    int y = 0;

    void operator+=(const Cood& other) {
        x += other.x;
        y += other.y;
    }

    void operator+=(const int num) {
        x += num;
        y += num;
    }

    Cood operator+(const Cood& other) const {
        return { x + other.x, y + other.y };
    }

    Cood operator-(const Cood& other) const {
        return { x - other.x, y - other.y };
    }

    Cood operator*(int num) const {
        return { x * num, y * num };
    }

    Cood operator/(int num) const {
        return { x / num, y / num };
    }

    bool operator==(const Cood& other) const {
        return (x == other.x) && (y == other.y);
    }

    bool operator==(const int num) const {
        return (x == num) && (y == num);
    }

    bool operator!=(const int num) const {
        return (x != num) || (y != num);
    }

    void operator=(const int num) {
        x = num;
        y = num;
    }
};

template <>
struct std::formatter<Cood> {
    constexpr auto parse(std::format_parse_context& ctx) {
        return ctx.begin();
    }
    auto format(const Cood& cood, std::format_context& ctx) const {
        return std::format_to(ctx.out(), "(x={}, y={})", cood.x, cood.y);
    }
};

enum class ImageFormat {
    None = 0,       // 解码失败
    Still,          // 静态图: jpg/bmp ...
    Animated,       // 动态图: gif/apng ...
    //LivePhoto       // 实况图: livp/MVIMG ...
};

class SvgRenderer;

struct ImageAsset {
    ImageFormat format = ImageFormat::None;  // 图像类型：静态/动图/实况
    cv::Mat primaryFrame;                    // 静态图或实况的静态图
    std::vector<cv::Mat> frames;             // 动态图或实况的视频
    std::vector<int> frameDurations;         // 每帧时长
    string exifInfo;                         // 图像EXIF等信息
    std::vector<uint8_t> iccProfile;         // 图像内嵌ICC配置文件
    std::shared_ptr<SvgRenderer> svgRenderer; // SVG文档，用于按当前视口重新渲染
    bool isLoading = false;                  // 占位图：真图仍在后台解码
    // 这是预览图时，真图的像素尺寸（取自系统属性）。0 表示不是预览，或系统报不出来。
    // 预览用的是系统缩略图，它的像素尺寸和真图可以毫无关系——一张 280x288 的 SVG，
    // 系统给的缩略图是 995x1024。不按真图尺寸算缩放的话，换成真图的那一刻画面会
    // 突然缩小三倍。标题里的尺寸也要用它，否则加载期间显示的是缩略图的尺寸。
    int sourceWidth = 0;
    int sourceHeight = 0;
    std::shared_ptr<const AudioClip> audio;  // 实况照片随视频录下的声音，没有则为空
    bool embeddedRawPreview = false;        // RAW 不可解码时的内嵌 JPEG，不能伪装成原始成像。
};

enum class ActionENUM:int64_t {
    none = 0, slide, preImg, nextImg, firstImg, finalImg,
    zoomIn, zoomOut, zoomFix, zoomFit, zoomActual, zoomPercent,
    toggleExif, toggleFullScreen, toggleSlideshow, toggleFavorite, copyImage,
    requestExit, refresh, rotateLeft, rotateRight, flipHorizontal, flipVertical,
    printImage, deleteImg, dropImgFromList, setting
};

enum class CursorPos :int {
    centerArea = 0, leftEdge, rightEdge, toolbarPrevious, toolbarPlayPause, toolbarNext,
    toolbarRotateLeft, toolbarRotateRight, toolbarFlipHorizontal, toolbarFlipVertical,
    toolbarZoomFit, toolbarFitImage, toolbarZoomActual, toolbarFullscreen, toolbarFavorite,
    toolbarCopy, toolbarDelete, toolbarSetting, toolbarZoomOut, toolbarZoomText, toolbarZoomIn, toolbarScreenPicker,
    toolbar, centerTop, presentationClose,
};

enum class ShowExtraUI :int {
    none = 0, leftArrow, rightArrow, bottomToolbar, animationBar
};

enum class ContextMenu :int {
    openNewImage = 1000, copyImageInfo, copyImagePath, copyImageData, toggleExifDisplay, openContainerFloder, deleteImage,
    openFileProperties, printImage, toggleFullScreen, openSetting, openHelp, aboutSoftware, exitSoftware,
    renameImage = 1014,
    editImageFirst = 1015,
    editImageLast = 1024,
    editImageChoose = 1025,
    backgroundTransparent = 1100, backgroundWhite, backgroundBlack, backgroundFrostedGlass,
    backgroundCheckerAutomatic = 1104, backgroundCheckerLight, backgroundCheckerDark,
    // 复制 / 移动到指定位置：每个目标一项，外加「选择位置…」
    copyToTargetFirst = 1200,
    copyToTargetLast = 1204,
    copyToTargetChoose = 1205,
    moveToTargetFirst = 1210,
    moveToTargetLast = 1214,
    moveToTargetChoose = 1215,
    readerToggle = 1300, readerVertical, readerHorizontal, readerSingle, readerDouble,
    readerPlaceLeft, readerPlaceRight, readerPrevious, readerNext,
    saveImageCopy = 1400, screenColorPicker, psdLayers,
    colorEditor,
    imageColorPicker,
    saveImageOriginal,
    invertDisplay,
    slideshowIntervalFirst=1500,
    slideshowIntervalLast=1509,
    copyImageFile = 1600,   // 复制文件（原图文件本身，CF_HDROP）
};

struct Action {
    ActionENUM action = ActionENUM::none;
    union {
        int x;
        int width;
        int value1;
    };
    union {
        int y;
        int height;
        int value2;
    };
};


class OperateQueue {
private:
    std::queue<Action> queue;
    std::mutex mtx;

public:
    ActionENUM lastAction = ActionENUM::none;

    void push(Action action) {
        std::lock_guard<std::mutex> lock(mtx);

        // 鼠标高频缩放直接更新视图状态，连续刷新只需绘制最后状态，避免积压重复整帧。
        if(!queue.empty()&&action.action==ActionENUM::refresh&&queue.back().action==ActionENUM::refresh)return;

        if (!queue.empty() && action.action == ActionENUM::slide) {
            Action& back = queue.back();

            if (back.action == ActionENUM::slide) {
                back.x += action.x;
                back.y += action.y;
            }
            else {
                queue.push(action);
            }
        }
        else {
            queue.push(action);
        }
    }

    Action get() {
        std::lock_guard<std::mutex> lock(mtx);

        if (queue.empty())
            return { ActionENUM::none };

        Action res = queue.front();
        queue.pop();
        lastAction = res.action;
        return res;
    }

    bool isNext(const ActionENUM actionEnum) {
        std::lock_guard<std::mutex> lock(mtx);

        if (queue.empty())
            return false;
        return queue.front().action == actionEnum;
    }
};

struct WinSize {
    int width = 600;
    int height = 400;
    WinSize(){}
    WinSize(int w, int h) :width(w), height(h) {}

    bool operator==(const WinSize size) const {
        return this->width == size.width && this->height == size.height;
    }
    bool operator!=(const WinSize size) const {
        return this->width != size.width || this->height != size.height;
    }
    bool isZero() const {
        return this->width == 0 && this->height == 0;
    }
};

struct MatPack {
    cv::Mat* matPtr = nullptr;
    wstring* titleStrPtr = nullptr;
    void clear() {
        matPtr = nullptr;
        titleStrPtr = nullptr;
    }
};

struct GlobalVar {
    static inline bool isNeedUpdateTheme = false;
    static inline bool isNeedReloadImageCache = false;

    static inline bool isSystemDarkMode = false;    // 系统界面主题：深色/浅色
    static inline bool isCurrentUIDarkMode = false; // 应用实时界面主题：深色/浅色
    static inline ThemeColor currentTheme = deepTheme;

    static inline wstring settingPath;
    static inline wstring externalEditorsPath;
    static inline std::vector<ExternalEditorConfig::Entry> externalEditors;
    // 复制 / 移动到指定位置的目标文件夹，和外部编辑器写在同一个配置文件里
    static inline FileTargetConfig::Model fileTargets;
    static inline string_view settingHeader{ "YeImageViewerSetting" }; // 设置文件格式标记：改名后也不能动，否则老用户的设置全部作废
    static inline SettingParameter settingParameter;
};

// 「当前界面是不是中文」。繁體也是中文，写成 UI_LANG == 0 会让繁體界面掉进英文分支，
// 所以凡是二选一的中英判断都走这里。
inline bool isChineseUI() {
    return UiLanguage::isChinese(GlobalVar::settingParameter.UI_LANG);
}

// 按当前界面语言三选一。加繁體之前这些地方写的都是 `chinese ? 简体 : English`，
// 二选一接不住第三种语言，嵌套三目又太难读，所以统一走这里。
inline const char* tr(const char* simplified, const char* english, const char* traditional) {
    return UiLanguage::pick(GlobalVar::settingParameter.UI_LANG,
        simplified, english, traditional);
}

inline const wchar_t* trW(const wchar_t* simplified, const wchar_t* english,
    const wchar_t* traditional) {
    return UiLanguage::pick(GlobalVar::settingParameter.UI_LANG,
        simplified, english, traditional);
}

#ifdef NDEBUG
#define JARK_LOG(fmt, ...)
#else
#define JARK_LOG(fmt, ...) jarkUtils::log(fmt, ##__VA_ARGS__)
#endif

class jarkUtils {
public:

    template<typename... Args>
    static void log(std::string_view fmt, Args&&... args) {
#ifndef NDEBUG
        auto now = std::chrono::system_clock::now();
        auto time = std::chrono::current_zone()->to_local(now);
        auto str = std::format("[{:%H:%M:%S}] {}", time, std::vformat(fmt, std::make_format_args(args...)));
        std::println("{}", str);
#endif
    }

    template<typename... Args>
    static void log(std::wstring_view fmt, Args&&... args) {
#ifndef NDEBUG
        auto now = std::chrono::system_clock::now();
        auto time = std::chrono::current_zone()->to_local(now);
        auto wstr = std::format(L"[{:%H:%M:%S}] {}", time, std::vformat(fmt, std::make_wformat_args(args...)));
        std::println("{}", jarkUtils::wstringToUtf8(wstr));
#endif
    }

    static string bin2Hex(const void* bytes, const size_t len);

    static cv::Scalar to_cv_scalar(uint32_t color);

    static std::wstring ansiToWstring(string_view str);

    static std::string wstringToAnsi(wstring_view wstr);

    static std::wstring utf8ToWstring(string_view str);

    static std::string wstringToUtf8(wstring_view wstr);

    static std::wstring latin1ToWstring(string_view str);

    static std::string utf8ToAnsi(string_view str);

    static std::string ansiToUtf8(string_view str);

    static std::string convertUnicodeEscapesToUTF8(string_view str);

    static rcFileInfo GetResource(unsigned int idi, const wchar_t* type);

    static string size2Str(const size_t fileSize);

    static string timeStamp2Str(time_t timeStamp);

    static WinSize getWindowSize(HWND hwnd);

    // 设置窗口图标
    static void setWindowIcon(HWND hWnd, WORD wIconId);
    // 把内嵌的应用图标取成带透明通道的 BGRA 位图，供界面里当图片画。
    static cv::Mat iconToMat(WORD wIconId, int size);
    
    // 禁止窗口调整尺寸
    static void disableWindowResize(HWND hwnd);

    static bool copyToClipboard(wstring_view text);

    static bool limitSizeTo16K(cv::Mat& image);

    // Alpha透明通道混合白色背景
    static void flattenRGBAonWhite(cv::Mat& image);

    static void copyImageToClipboard(const cv::Mat& image);

    static void ToggleFullScreen(HWND hwnd);
    static bool IsFullScreen(HWND hwnd);
    // 全屏期间取回进入全屏前的窗口位置（退出全屏时恢复的就是它）。
    static bool FullScreenRestorePlacement(HWND hwnd, WINDOWPLACEMENT& placement);

    // 假设 canvas 完全没有透明像素
    static void overlayImg(cv::Mat& canvas, const cv::Mat& img, int xOffset, int yOffset);

    // 选取文件
    static std::wstring SelectFile(HWND hWnd);

    // 选择外部图片编辑器。
    static std::wstring SelectExecutable(HWND hWnd);

    // 图像另存为 选取文件路径
    static std::pair<std::wstring, bool> saveImageDialogW(wstring_view title);

    static void openUrl(const wchar_t* url);

    static std::vector<std::string> splitString(std::string_view str, std::string_view delim);

    static void stringReplace(std::string& src, std::string_view oldBlock, std::string_view newBlock);

    static std::vector<std::wstring> splitWstring(std::wstring_view str, std::wstring_view delim);

    static void wstringReplace(std::wstring& src, std::wstring_view oldBlock, std::wstring_view newBlock);

    static void activateWindow(HWND hwnd);

    static std::wstring getCurrentAppPath();

    static void openFileLocation(wstring_view filePath);

    static void openFileProperties(wstring_view filePath);

    static bool getSystemDarkMode();

    static inline const char COMPILE_DATE_TIME[32] = {
        __DATE__[7],
        __DATE__[8],
        __DATE__[9],
        __DATE__[10],// YYYY year
        '-',

        // First month letter, Oct Nov Dec = '1' otherwise '0'
        (__DATE__[0] == 'O' || __DATE__[0] == 'N' || __DATE__[0] == 'D') ? '1' : '0',

        // Second month letter Jan, Jun or Jul
        (__DATE__[0] == 'J') ? ((__DATE__[1] == 'a') ? '1'
        : ((__DATE__[2] == 'n') ? '6' : '7'))
        : (__DATE__[0] == 'F') ? '2'// Feb
        : (__DATE__[0] == 'M') ? (__DATE__[2] == 'r') ? '3' : '5'// Mar or May
        : (__DATE__[0] == 'A') ? (__DATE__[1] == 'p') ? '4' : '8'// Apr or Aug
        : (__DATE__[0] == 'S') ? '9'// Sep
        : (__DATE__[0] == 'O') ? '0'// Oct
        : (__DATE__[0] == 'N') ? '1'// Nov
        : (__DATE__[0] == 'D') ? '2'// Dec
        : 'X',

        '-',
        __DATE__[4] == ' ' ? '0' : __DATE__[4],// First day letter, replace space with digit
        __DATE__[5],// Second day letter
        ' ',
        __TIME__[0],
        __TIME__[1],
        __TIME__[2],
        __TIME__[3],
        __TIME__[4],
        __TIME__[5],
        __TIME__[6],
        __TIME__[7],
        '\0',
    };
};

class FunctionTimeCount {
public:
#ifndef NDEBUG
    string_view funcName;
    std::chrono::system_clock::time_point start_clock;

    FunctionTimeCount(string_view funcName) : funcName(funcName) {
        reset();
    }

    ~FunctionTimeCount() {
        printTimeCount();
    }

    void reset() {
        start_clock = std::chrono::system_clock::now();
    }

    void printTimeCount() {
        JARK_LOG("{}(): {} ms", funcName, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now() - start_clock).count());
    }

    void printTimeCountAndReset() {
        auto now = std::chrono::system_clock::now();
        auto durations = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_clock).count();
        start_clock = now;
        JARK_LOG("{}(): {} ms", funcName, durations);
    }

#else
    FunctionTimeCount(string_view funcName) {}
#endif
};
