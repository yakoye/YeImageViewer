#pragma once

#include "BuildInfo.h"
#include "FileAssociationManager.h"
#include "MatWindow.h"
#include "PickerPreferences.h"
#include "SettingsPage.h"
#include "SettingsTheme.h"
#include "SvgRenderer.h"
#include "TextDrawer.h"
#include "TextInputDialog.h"
#include "RenamePolicy.h"

#include <array>
#include <cctype>
#include <map>
#include <mutex>
#include <optional>

// 设置窗口（v1.41 重构，设计见 docs/设置界面重构设计.md）：
// 左栏搜索 + 分类导航，右侧一整页连续内容（Scroll Spy），底部固定操作栏。
// 布局、滚动、命中几何都在 SettingsPage.h（纯函数、有单元测试）；颜色/字号/圆角只从 SettingsTheme.h 取；
// 图标全部是 file/icons 下同一套 Feather 风格 SVG。存储与副作用沿用旧版逐项对应（OPTION_ROWS 的 legacy 编号）。

extern std::wstring_view appVersion;
extern std::wstring_view RepositoryLink;

class Setting : public MatWindow {
private:
    using Page = SettingsPage::Rect;
    using Section = SettingsPage::Section;
    static inline const wchar_t* windowsClassName = L"YeImageViewerSettingWnd";
    static inline constexpr std::wstring_view upstreamRepository = L"https://github.com/jark006/JarkViewer";

    static inline std::vector<string> allSupportExt;
    static inline std::set<string> checkedExt;

    TextDrawer textDrawer;      // 只在绘制线程用
    TextDrawer measureDrawer;   // 布局量字用（布局可能在输入线程重建，不能和绘制共用一个字体状态）
    cv::Mat winCanvas;
    // 画布与图标缓存只在绘制线程里重建；贴图（onPaint，UI 线程）和绘制互斥。
    // 旧做法在 WM_DPICHANGED 里直接换掉画布，绘制线程正画到一半——实测按工作区收缩 DPI 时
    // 窗口变成一片底色，再来一次进程直接退出（窗口测试 -SettingsDpiOnly 抓到）。
    std::mutex canvasMutex;
    std::atomic<bool> canvasDirty{ true };

    // ---- 状态 --------------------------------------------------------------
    std::mutex layoutMutex;               // 布局在输入线程重建、在绘制线程读
    SettingsPage::Layout layout;
    bool layoutDirty = true;
    double scroll = 0, scrollTarget = 0;
    std::chrono::steady_clock::time_point lastFrame{};
    int appliedEntry = -1;                // 已经按 curTabIdx 定位过的入口

    std::string searchText;               // UTF-8
    bool searchFocused = false;
    int searchSelection = 0;
    std::vector<std::pair<Page, Section>> searchResults;  // 结果定位用的行矩形 + 所属分类
    std::vector<std::string> searchResultLabels;
    Page flashRect{};
    std::chrono::steady_clock::time_point flashUntil{};

    std::string associationFilter;
    bool associationFocused = false;
    std::optional<ShortcutConfig::Action> shortcutCapture;
    std::optional<std::size_t> editorNameCapture;
    std::wstring editorNameBuffer;
    bool editingReaderWheel = false;
    bool donateExpanded = false;
    int sliderDragging = -1, sliderFocused = -1;
    bool thumbDragging = false; int thumbGrab = 0;

    // 命中目标：悬停、按下、测试定位都用它
    enum class Target : uint8_t {
        None, Search, SearchClear, Nav, Result, Done, Thumb, Track,
        OptionRow, Segment, Slider,
        EditorAdd, EditorName, EditorPath, EditorRemove,
        TargetPath, TargetChoose, TargetClear,
        AssocFilter, AssocTag, AssocButton,
        WheelMode, WheelSegment, KeyReset, KeyCap, KeyClear,
        AboutButton, DonateToggle,
    };
    struct Hit {
        Target target = Target::None; int a = 0, b = 0;
        bool operator==(const Hit&) const = default;
    };
    Hit hover, pressed;

    const SettingsTheme::Colors& theme() const { return SettingsTheme::get(GlobalVar::isCurrentUIDarkMode); }
    int S(int value) const { return MulDiv(value, m_dpi, USER_DEFAULT_SCREEN_DPI); }

    // ---- 选项行的存储与文字（legacy 编号 → 旧版字段，一字不改）------------------
    struct OptionDef {
        int label = 0; std::vector<int> options; uint32_t* value = nullptr; bool* flag = nullptr;
        const char* text[3] = { nullptr, nullptr, nullptr };   // 不在字符串表里的标签（简 / 英 / 繁）
    };
    static const char* optionLabel(const OptionDef& def, int language = -1) {
        if (def.text[0]) return language < 0 ? tr(def.text[0], def.text[1], def.text[2]) : def.text[std::clamp(language, 0, 2)];
        return language < 0 ? getUIString(def.label) : getUIStringIn(def.label, language);
    }
    static std::filesystem::path pickerPreferencesPath() {
        return std::filesystem::path(GlobalVar::settingPath).parent_path() / L"YeImageViewer.color-picker.ini";
    }

    static OptionDef optionDef(int legacy) {
        auto& p = GlobalVar::settingParameter;
        auto R = [&](std::size_t slot) { return &p.reserve[slot]; };
        switch (legacy) {
        case 0: return { 20, {21, 22, 23}, &p.switchImageAnimationMode };
        case 1: return { 24, {25, 26, 27}, &p.UI_Mode };
        case 2: return { 28, {30, 31, 86}, &p.UI_LANG };
        case 3: return { 36, {37, 38}, &p.rightClickAction };
        case 4: return { 87, {60, 59}, R(ViewingOptions::WINDOW) };
        case 5: return { 61, {62, 63, 64, 84}, R(ViewerOptions::DOUBLE_CLICK_INDEX) };
        case 6: return { 65, {66, 67}, R(ViewerOptions::EDGE_ARROWS_INDEX) };
        case 7: return { 68, {69, 70}, R(ViewerOptions::DRAG_MOVES_WINDOW_INDEX) };
        case 8: return { 73, {66, 67}, R(ViewerOptions::INFO_HISTOGRAM_INDEX) };
        case 9: return { 74, {75, 76, 77, 78}, R(ViewerOptions::INFO_PANEL_OPACITY_INDEX) };
        case 10: return { 79, {80, 81}, R(ViewerOptions::LIVE_PHOTO_SOUND_INDEX) };
        case 11: return { 85, {66, 67}, R(ViewerOptions::FULLSCREEN_INFO_INDEX) };
        case 12: return { 88, {89, 58, 119}, R(ViewingOptions::SHAPE) };
        case 13: return { 90, {83, 91, 92}, R(ViewingOptions::SCALE) };
        case 14: return { 93, {94, 95}, R(ViewingOptions::LOCK) };
        case 15: return { 96, {94, 95}, R(ViewingOptions::UPSCALE) };
        case 16: return { 97, {94, 95}, R(ViewingOptions::LOOP) };
        case 17: return { 98, {99, 100, 101}, R(ViewingOptions::QUALITY) };
        case 18: return { 102, {66, 103, 104}, R(ViewingOptions::FRAMES) };
        case 19: return { 105, {94, 95}, R(ViewingOptions::READING) };
        case 20: return { 106, {107, 108}, R(ViewingOptions::AXIS) };
        case 21: return { 109, {110, 111}, R(ViewingOptions::DOUBLE_PAGE) };
        case 22: return { 112, {113, 83}, R(ViewingOptions::LONG_IMAGE) };
        case 23: return { 114, {94, 95}, R(ViewingOptions::CENTER_LONG) };
        case 24: return { 132, {94, 133, 134}, R(ViewerOptions::RIGHT_DRAG_INDEX) };
        case 25: return { 135, {}, R(ViewerOptions::RIGHT_DRAG_SENSITIVITY) };
        case 26: return { 136, {94, 95}, R(ViewerOptions::TRANSFORM_SAVE_HINT) };
        case 27: return { 137, {138, 139}, R(ViewerOptions::INFO_TEXT_ONLY) };
        case 28: return { 140, {141, 83}, R(ViewingOptions::FIT_ON_EXPAND) };
        case 29: return { 142, {143, 144, 145}, R(ViewingOptions::TRANSFORM_MEMORY) };
        case SettingsPage::CHECKBOX + 0: return { 12, {}, nullptr, &p.isAllowRotateAnimation };
        case SettingsPage::CHECKBOX + 1: return { 13, {}, nullptr, &p.isAllowZoomAnimation };
        case SettingsPage::CHECKBOX + 2: return { 14, {}, nullptr, &p.isNoteBeforeDelete };
        case SettingsPage::CHECKBOX + 3: return { 15, {}, nullptr, &p.enableColorManagement };
        case SettingsPage::CHECKBOX + 4: return { 54, {}, nullptr, &p.isOneToOnePreferred };
        case SettingsPage::CHECKBOX + 5: return { 56, {}, nullptr, &p.rememberLastMonitor };
        case SettingsPage::PICKER_OPEN_PANEL: {
            OptionDef def{ -1, {} };
            def.text[0] = "取色后打开颜色面板"; def.text[1] = "Open color panel after picking"; def.text[2] = "取色後開啟色彩面板";
            return def;
        }
        default: return {};
        }
    }

    static int optionValue(int legacy) {
        if (legacy == SettingsPage::PICKER_OPEN_PANEL)
            return PickerPreferences::load(pickerPreferencesPath()).openPanel;
        const auto def = optionDef(legacy);
        if (def.flag) return *def.flag ? 1 : 0;
        return def.value ? static_cast<int>(*def.value) : 0;
    }

    // 改一个选项：写字段，再做旧版对应的副作用（主题即时切换、看图方式在关闭设置后套用、色彩管理重载缓存）。
    void applyOption(int legacy, int value) {
        if (legacy == SettingsPage::PICKER_OPEN_PANEL) {
            // 取色的偏好存在它自己的 ini 里（不进 4096 字节设置），和取色右键菜单里那个勾是同一个值。
            auto picker = PickerPreferences::load(pickerPreferencesPath());
            picker.openPanel = value ? 1 : 0;
            PickerPreferences::save(pickerPreferencesPath(), picker);
            isNeedRefreshUI = true;
            return;
        }
        auto def = optionDef(legacy);
        if (def.flag) *def.flag = value != 0;
        else if (def.value) *def.value = static_cast<uint32_t>(value);
        else return;
        if (legacy == SettingsPage::CHECKBOX + 3) GlobalVar::isNeedReloadImageCache = true;
        if (legacy == SettingsPage::CHECKBOX + 4) {
            GlobalVar::settingParameter.reserve[ViewingOptions::SCALE] = value ? 1u : 0u;
            ViewingOptions::changed |= 1 | 32;
        }
        if (!def.flag && def.label >= 87) {
            const int id = def.label;
            uint32_t changes = 4;
            if (id == 87 || id == 88 || id == 90 || id == 93 || id == 96 || id == 112) changes = 1;
            if (id == 105 || id == 106 || id == 109) changes = 2;
            if (id == 93) changes |= 8;
            if (id == 88) changes |= 16;
            if (id == 90) changes |= 32;
            if (id == 90) GlobalVar::settingParameter.isOneToOnePreferred = value == 1;
            ViewingOptions::changed |= changes;
        }
        if (legacy == 1) {
            GlobalVar::isCurrentUIDarkMode = GlobalVar::settingParameter.UI_Mode == 0 ?
                GlobalVar::isSystemDarkMode : GlobalVar::settingParameter.UI_Mode == 2;
            GlobalVar::currentTheme = GlobalVar::isCurrentUIDarkMode ? deepTheme : lightTheme;
            updateWindowAttribute();
            GlobalVar::isNeedUpdateTheme = true;
        }
        if (legacy == 2) { layoutDirty = true; rebuildSearch(); }
        isNeedRefreshUI = true;
    }

    // ---- 快捷键条目（名称三语；测试从这里按行解析，格式别改）----------------------
    struct ShortcutItem {
        ShortcutConfig::Action action;
        const char* nameZH;
        const char* nameEN;
        const char* nameTW;
    };

    static constexpr std::array<ShortcutItem,
        static_cast<std::size_t>(ShortcutConfig::Action::Count)> shortcutItems{
            ShortcutItem{ ShortcutConfig::Action::OpenFile, "打开图片", "Open image", "開啟圖片" },
            ShortcutItem{ ShortcutConfig::Action::ExportFrames, "导出全部帧", "Export all frames", "匯出全部影格" },
            ShortcutItem{ ShortcutConfig::Action::CopyImage, "复制图片", "Copy image", "複製圖片" },
            ShortcutItem{ ShortcutConfig::Action::PrintImage, "打印图片", "Print image", "列印圖片" },
            ShortcutItem{ ShortcutConfig::Action::CloseImage, "关闭图片", "Close image", "關閉圖片" },
            ShortcutItem{ ShortcutConfig::Action::CloseViewer, "关闭看图窗口", "Close viewer", "關閉看圖視窗" },
            ShortcutItem{ ShortcutConfig::Action::PreviousFrame, "上一帧", "Previous frame", "上一影格" },
            ShortcutItem{ ShortcutConfig::Action::ToggleAnimation, "暂停/继续动图", "Pause/resume animation", "暫停/繼續動圖" },
            ShortcutItem{ ShortcutConfig::Action::NextFrame, "下一帧", "Next frame", "下一影格" },
            ShortcutItem{ ShortcutConfig::Action::CopyImageInfo, "复制图片信息", "Copy image information", "複製圖片資訊" },
            ShortcutItem{ ShortcutConfig::Action::ToggleFullscreen, "全屏显示", "Toggle fullscreen", "全螢幕顯示" },
            ShortcutItem{ ShortcutConfig::Action::RotateLeft, "向左旋转", "Rotate left", "向左旋轉" },
            ShortcutItem{ ShortcutConfig::Action::RotateRight, "向右旋转", "Rotate right", "向右旋轉" },
            ShortcutItem{ ShortcutConfig::Action::PanUp, "向上拖动", "Pan up", "向上拖曳" },
            ShortcutItem{ ShortcutConfig::Action::PanDown, "向下拖动", "Pan down", "向下拖曳" },
            ShortcutItem{ ShortcutConfig::Action::PanLeft, "向左拖动", "Pan left", "向左拖曳" },
            ShortcutItem{ ShortcutConfig::Action::PanRight, "向右拖动", "Pan right", "向右拖曳" },
            ShortcutItem{ ShortcutConfig::Action::ZoomIn, "放大", "Zoom in", "放大" },
            ShortcutItem{ ShortcutConfig::Action::ZoomOut, "缩小", "Zoom out", "縮小" },
            ShortcutItem{ ShortcutConfig::Action::ZoomFit, "适合窗口", "Fit window", "適合視窗" },
            ShortcutItem{ ShortcutConfig::Action::ZoomActual, "实际大小", "Actual size", "實際大小" },
            ShortcutItem{ ShortcutConfig::Action::PreviousImage, "上一张", "Previous image", "上一張" },
            ShortcutItem{ ShortcutConfig::Action::NextImage, "下一张", "Next image", "下一張" },
            ShortcutItem{ ShortcutConfig::Action::FirstImage, "第一张", "First image", "第一張" },
            ShortcutItem{ ShortcutConfig::Action::LastImage, "最后一张", "Last image", "最後一張" },
            ShortcutItem{ ShortcutConfig::Action::PlayPause, "播放/暂停", "Play/pause", "播放/暫停" },
            ShortcutItem{ ShortcutConfig::Action::ToggleImageInfo, "显示图片信息", "Toggle image information", "顯示圖片資訊" },
            ShortcutItem{ ShortcutConfig::Action::OpenSettings, "打开设置", "Open settings", "開啟設定" },
            ShortcutItem{ ShortcutConfig::Action::RenameImage, "重命名图片", "Rename image", "重新命名圖片" },
            ShortcutItem{ ShortcutConfig::Action::OpenShortcuts, "打开快捷键设置", "Open shortcuts", "開啟快速鍵設定" },
            ShortcutItem{ ShortcutConfig::Action::OpenAbout, "打开关于", "Open about", "開啟關於" },
            ShortcutItem{ ShortcutConfig::Action::DeleteImage, "删除图片", "Delete image", "刪除圖片" },
            ShortcutItem{ ShortcutConfig::Action::CopyToTarget, "复制到指定位置", "Copy to folder", "複製到指定位置" },
            ShortcutItem{ ShortcutConfig::Action::MoveToTarget, "移动到指定位置", "Move to folder", "移動到指定位置" },
            ShortcutItem{ ShortcutConfig::Action::ScreenPicker, "取色", "Pick color", "取色" },
            ShortcutItem{ ShortcutConfig::Action::ColorPanel, "颜色面板", "Color panel", "色彩面板" },
            ShortcutItem{ ShortcutConfig::Action::ToggleReader, "连续阅读开关", "Toggle continuous reading", "連續閱讀開關" },
        };
    static_assert(shortcutItems.size() == SettingsPage::KEYBOARD_ROWS);

    // ---- 文字 --------------------------------------------------------------
    static const char* sectionName(Section section) {
        switch (section) {
        case Section::General: return tr("常规", "General", "一般");
        case Section::Viewing: return tr("看图", "Viewing", "看圖");
        case Section::Motion: return tr("动画与操作", "Motion & input", "動畫與操作");
        case Section::Display: return tr("界面与信息", "Interface & info", "介面與資訊");
        case Section::Reading: return tr("连续阅读", "Continuous reading", "連續閱讀");
        case Section::Files: return tr("文件与编辑", "Files & editors", "檔案與編輯");
        case Section::Association: return tr("文件关联", "File associations", "檔案關聯");
        case Section::Shortcuts: return tr("快捷键", "Shortcuts", "快速鍵");
        case Section::About: return tr("关于", "About", "關於");
        default: return "";
        }
    }
    static int sectionIcon(Section section) {
        static constexpr std::array<int, SettingsPage::SECTION_COUNT> ids{
            IDR_SVG_SETTINGS_GENERAL, IDR_SVG_SETTINGS_VIEWING, IDR_SVG_SETTINGS_MOTION, IDR_SVG_SETTINGS_DISPLAY,
            IDR_SVG_SETTINGS_READING, IDR_SVG_SETTINGS_FILES, IDR_SVG_SETTINGS_ASSOCIATION, IDR_SVG_SETTINGS_SHORTCUTS,
            IDR_SVG_SETTINGS_ABOUT };
        return ids[static_cast<int>(section)];
    }
    const char* wheelActionName(ShortcutConfig::WheelAction action) const {
        switch (action) {
        case ShortcutConfig::WheelAction::Zoom: return tr("放大/缩小", "Zoom", "放大/縮小");
        case ShortcutConfig::WheelAction::PanVertical: return editingReaderWheel ?
            tr("沿阅读方向", "Reading axis", "沿閱讀方向") : tr("上下拖动", "Pan vertically", "上下拖曳");
        case ShortcutConfig::WheelAction::PanHorizontal: return editingReaderWheel ?
            tr("沿另一方向", "Across axis", "沿另一方向") : tr("左右拖动", "Pan horizontally", "左右拖曳");
        case ShortcutConfig::WheelAction::SwitchImage: return tr("上一张/下一张", "Prev/next image", "上一張/下一張");
        default: return "";
        }
    }
    static const char* wheelName(int index) {
        static constexpr std::array<const char*, 4> zh{ "滚轮", "Ctrl + 滚轮", "Shift + 滚轮", "Alt + 滚轮" };
        static constexpr std::array<const char*, 4> en{ "Wheel", "Ctrl + wheel", "Shift + wheel", "Alt + wheel" };
        static constexpr std::array<const char*, 4> tw{ "滾輪", "Ctrl + 滾輪", "Shift + 滾輪", "Alt + 滾輪" };
        return tr(zh[index], en[index], tw[index]);
    }

    // ---- 绘制基础件 ----------------------------------------------------------
    // 圆角矩形：直边用矩形填，四角用抗锯齿圆，边缘和底色自然过渡。
    static void fillRounded(cv::Mat& m, const cv::Rect& r, uint32_t color, int radius) {
        if (r.width <= 0 || r.height <= 0) return;
        const auto c = jarkUtils::to_cv_scalar(color);
        radius = std::clamp(radius, 0, std::min(r.width, r.height) / 2);
        if (radius <= 1) { cv::rectangle(m, r, c, -1); return; }
        cv::rectangle(m, { r.x + radius, r.y, r.width - radius * 2, r.height }, c, -1);
        cv::rectangle(m, { r.x, r.y + radius, r.width, r.height - radius * 2 }, c, -1);
        // 四角按像素算覆盖率再混色。原先用 cv::circle(LINE_AA) 画四个实心圆：OpenCV 的抗锯齿实心圆
        // 会多出一圈半透明的方角像素，填充色一深（主按钮的蓝、滚动条）就看得出角是「豁」的。
        const double rr = radius;
        auto corner = [&](int x0, int y0, double cx, double cy) {
            for (int y = y0; y < y0 + radius; ++y) {
                if (y < 0 || y >= m.rows) continue;
                for (int x = x0; x < x0 + radius; ++x) {
                    if (x < 0 || x >= m.cols) continue;
                    // 2×2 超采样后再按到圆心的距离取覆盖率，边缘过渡约一个像素
                    double cover = 0;
                    for (int sy = 0; sy < 2; ++sy) for (int sx = 0; sx < 2; ++sx) {
                        const double d = std::hypot(x + 0.25 + 0.5 * sx - cx, y + 0.25 + 0.5 * sy - cy);
                        cover += std::clamp(rr - d + 0.5, 0.0, 1.0);
                    }
                    cover /= 4.0;
                    if (cover <= 0) continue;
                    uchar* px = m.ptr<uchar>(y) + x * m.channels();
                    for (int ch = 0; ch < std::min(4, m.channels()); ++ch)
                        px[ch] = cv::saturate_cast<uchar>(px[ch] + (c[ch] - px[ch]) * cover);
                }
            }
        };
        corner(r.x, r.y, r.x + rr, r.y + rr);
        corner(r.x + r.width - radius, r.y, r.x + r.width - rr, r.y + rr);
        corner(r.x, r.y + r.height - radius, r.x + rr, r.y + r.height - rr);
        corner(r.x + r.width - radius, r.y + r.height - radius, r.x + r.width - rr, r.y + r.height - rr);
    }
    // 抗锯齿实心圆，覆盖率算法与 fillRounded 的四角相同（圆心、半径都按像素边缘坐标）。
    static void fillDisc(cv::Mat& m, double cx, double cy, double radius, uint32_t color) {
        if (radius <= 0) return;
        const auto c = jarkUtils::to_cv_scalar(color);
        const int x0 = std::max(0, int(std::floor(cx - radius - 1))), x1 = std::min(m.cols, int(std::ceil(cx + radius + 1)));
        const int y0 = std::max(0, int(std::floor(cy - radius - 1))), y1 = std::min(m.rows, int(std::ceil(cy + radius + 1)));
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            double cover = 0;
            for (int sy = 0; sy < 2; ++sy) for (int sx = 0; sx < 2; ++sx)
                cover += std::clamp(radius - std::hypot(x + 0.25 + 0.5 * sx - cx, y + 0.25 + 0.5 * sy - cy) + 0.5, 0.0, 1.0);
            cover /= 4.0;
            if (cover <= 0) continue;
            uchar* px = m.ptr<uchar>(y) + x * m.channels();
            for (int ch = 0; ch < std::min(4, m.channels()); ++ch)
                px[ch] = cv::saturate_cast<uchar>(px[ch] + (c[ch] - px[ch]) * cover);
        }
    }
    // 带 1px（按 DPI）描边的圆角块：先铺描边色，再内缩铺底色。
    void fillOutlined(cv::Mat& m, const cv::Rect& r, uint32_t fill, uint32_t border, int radius, int width = 1) {
        const int w = std::max(1, S(width));
        fillRounded(m, r, border, radius);
        fillRounded(m, { r.x + w, r.y + w, r.width - 2 * w, r.height - 2 * w }, fill, std::max(0, radius - w));
    }

    // 图标：按像素尺寸渲染一次（白色线条 = 透明度蒙版），之后按颜色着色叠加。
    std::map<std::pair<int, int>, cv::Mat> iconCache;
    const cv::Mat& iconMask(int resource, int size) {
        auto& cached = iconCache[{ resource, size }];
        if (cached.empty()) {
            const auto rc = jarkUtils::GetResource(resource, L"SVG");
            if (rc.ptr && rc.size) {
                if (const auto renderer = SvgRenderer::create(std::span<const uint8_t>(static_cast<const uint8_t*>(rc.ptr), rc.size))) {
                    const auto bitmap = renderer->renderToBitmap(size, size);
                    if (!bitmap.empty()) {
                        cv::Mat bgra(bitmap.height, bitmap.width, CV_8UC4, const_cast<uint8_t*>(bitmap.bgra.data()));
                        cv::extractChannel(bgra, cached, 3);
                    }
                }
            }
            if (cached.empty()) cached = cv::Mat(1, 1, CV_8UC1, cv::Scalar(0));
        }
        return cached;
    }
    void drawIcon(cv::Mat& m, int resource, const cv::Rect& box, uint32_t color) {
        const int size = std::min(box.width, box.height);
        const cv::Mat& mask = iconMask(resource, size);
        if (mask.rows < 2) return;
        const int ox = box.x + (box.width - mask.cols) / 2, oy = box.y + (box.height - mask.rows) / 2;
        const uint8_t cb = color & 0xFF, cg = (color >> 8) & 0xFF, cr = (color >> 16) & 0xFF;
        for (int y = 0; y < mask.rows; ++y) {
            const int ty = oy + y;
            if (ty < 0 || ty >= m.rows) continue;
            const uint8_t* a = mask.ptr<uint8_t>(y);
            auto* row = m.ptr<cv::Vec4b>(ty);
            for (int x = 0; x < mask.cols; ++x) {
                const int tx = ox + x;
                if (tx < 0 || tx >= m.cols || !a[x]) continue;
                auto& p = row[tx];
                const int k = a[x];
                p[0] = uint8_t((p[0] * (255 - k) + cb * k + 127) / 255);
                p[1] = uint8_t((p[1] * (255 - k) + cg * k + 127) / 255);
                p[2] = uint8_t((p[2] * (255 - k) + cr * k + 127) / 255);
                p[3] = 255;
            }
        }
    }

    void font(int logicalSize, bool semibold = false) {
        textDrawer.setSize(S(logicalSize));
        textDrawer.setWeight(semibold ? FW_SEMIBOLD : FW_NORMAL);
    }
    void textLeft(cv::Mat& m, const cv::Rect& r, const char* text, uint32_t color) { textDrawer.putAlignLeft(m, r, text, color); }
    void textCenter(cv::Mat& m, const cv::Rect& r, const char* text, uint32_t color) { textDrawer.putAlignCenter(m, r, text, color); }

    // ---- 坐标 --------------------------------------------------------------
    int scrollPx() const { return static_cast<int>(std::lround(scroll)); }
    // 页面坐标 → 内容视口（winCanvas 右侧子图）里的物理像素矩形
    cv::Rect inView(const Page& r) const {
        const int s = scrollPx();
        return { S(r.x - SettingsPage::SIDEBAR), S(r.y - s), S(r.width), S(r.height) };
    }
    cv::Rect inWindow(const Page& r) const { return { S(r.x), S(r.y), S(r.width), S(r.height) }; }

    // ---- 布局 --------------------------------------------------------------
    SettingsPage::Layout currentLayout() {
        std::lock_guard lock(layoutMutex);
        if (layoutDirty) rebuildLayoutLocked();
        return layout;
    }
    void rebuildLayoutLocked() {
        SettingsPage::Input input;
        input.editorCount = static_cast<int>(GlobalVar::externalEditors.size());
        input.extensionCount = static_cast<int>(filteredExtensions().size());
        // 分段控件：选项超过 3 个、或按当前语言量出来放不进行内，就换到标签下方。
        measureDrawer.setSize(S(SettingsTheme::FONT_BODY));
        measureDrawer.setWeight(FW_NORMAL);
        for (int i = 0; i < SettingsPage::OPTION_ROW_COUNT; ++i) {
            const auto& row = SettingsPage::OPTION_ROWS[i];
            if (row.kind != SettingsPage::Kind::Segmented) continue;
            const auto def = optionDef(row.legacy);
            bool stacked = row.options > 3;
            const int slot = S(SettingsPage::SEG_INLINE_W) / std::max(1, row.options) - S(20);
            for (int id : def.options) stacked = stacked || measureDrawer.measureWidth(getUIString(id)) > slot;
            stacked = stacked || measureDrawer.measureWidth(optionLabel(def)) >
                S(SettingsPage::CARD_W - SettingsPage::ROW_PAD * 2 - SettingsPage::SEG_INLINE_W - 12);
            input.stacked[i] = stacked;
        }
        layout = SettingsPage::build(input);
        layoutDirty = false;
    }
    void invalidateLayout() { std::lock_guard lock(layoutMutex); layoutDirty = true; }

    std::vector<std::string_view> filteredExtensions() const {
        std::vector<std::string_view> result;
        for (const auto& ext : allSupportExt)
            if (associationFilter.empty() || ext.find(associationFilter) != string::npos) result.emplace_back(ext);
        return result;
    }

    const SettingsPage::Placed* findBlock(const SettingsPage::Layout& l, SettingsPage::Block block) const {
        for (const auto& item : l.items) if (item.block == block) return &item;
        return nullptr;
    }
    const SettingsPage::Placed* findOption(const SettingsPage::Layout& l, int optionIndex) const {
        for (const auto& item : l.items)
            if (item.block == SettingsPage::Block::Option && item.index == optionIndex) return &item;
        return nullptr;
    }
    bool isStacked(const SettingsPage::Placed& item) const { return item.rect.height == SettingsPage::STACK_H; }

    // ---- 搜索 --------------------------------------------------------------
    struct SearchEntry { std::string haystack; std::string labelZH, labelEN, labelTW; Section section; int optionIndex; SettingsPage::Block block; int sub; };
    std::vector<SearchEntry> searchIndex;
    void rebuildSearch() {
        searchIndex.clear();
        auto all = [](int id) { return std::string(getUIStringIn(id, 0)) + " " + getUIStringIn(id, 1) + " " + getUIStringIn(id, 2); };
        for (int i = 0; i < SettingsPage::OPTION_ROW_COUNT; ++i) {
            const auto& row = SettingsPage::OPTION_ROWS[i];
            const auto def = optionDef(row.legacy);
            std::string hay = std::string(optionLabel(def, 0)) + " " + optionLabel(def, 1) + " " + optionLabel(def, 2);
            for (int id : def.options) hay += " " + all(id);
            searchIndex.push_back({ hay, optionLabel(def, 0), optionLabel(def, 1), optionLabel(def, 2), row.section, i, SettingsPage::Block::Option, 0 });
        }
        auto add = [&](const char* zh, const char* en, const char* tw, const char* extra, Section s, SettingsPage::Block b, int sub = 0) {
            searchIndex.push_back({ std::string(zh) + " " + en + " " + tw + " " + extra, zh, en, tw, s, -1, b, sub });
        };
        add("外部图片编辑器", "External editors", "外部圖片編輯器", "编辑 打开方式 photoshop app", Section::Files, SettingsPage::Block::Editors);
        add("复制到 / 移动到默认位置", "Copy / move folders", "複製到 / 移動到預設位置", "复制 移动 文件夹 folder", Section::Files, SettingsPage::Block::Targets);
        add("文件关联", "File associations", "檔案關聯", "格式 默认 打开 扩展名 extension default", Section::Association, SettingsPage::Block::Association);
        add("滚轮方案", "Mouse wheel", "滾輪方案", "滚轮 wheel ctrl shift alt", Section::Shortcuts, SettingsPage::Block::Wheel);
        add("键盘快捷键", "Keyboard shortcuts", "鍵盤快速鍵", "快捷键 按键 hotkey key", Section::Shortcuts, SettingsPage::Block::Keyboard);
        for (int i = 0; i < SettingsPage::KEYBOARD_ROWS; ++i)
            add(shortcutItems[i].nameZH, shortcutItems[i].nameEN, shortcutItems[i].nameTW, "快捷键 shortcut 快速鍵", Section::Shortcuts, SettingsPage::Block::Keyboard, i + 1);
        add("关于", "About", "關於", "版本 version 作者 author 赞赏 donate", Section::About, SettingsPage::Block::About);
        updateSearchResults();
    }
    void updateSearchResults() {
        searchResults.clear();
        searchResultLabels.clear();
        if (searchText.empty()) return;
        const auto l = currentLayout();
        for (const auto& entry : searchIndex) {
            if (!SettingsPage::matches(entry.haystack, searchText)) continue;
            Page rect{};
            if (entry.block == SettingsPage::Block::Option) {
                if (const auto* item = findOption(l, entry.optionIndex)) rect = item->rect;
            } else if (const auto* item = findBlock(l, entry.block)) {
                rect = item->rect;
                if (entry.block == SettingsPage::Block::Keyboard && entry.sub > 0)
                    rect = SettingsPage::keyboardRow(item->rect, entry.sub - 1);
            }
            searchResults.push_back({ rect, entry.section });
            searchResultLabels.push_back(tr(entry.labelZH.c_str(), entry.labelEN.c_str(), entry.labelTW.c_str()));
            if (static_cast<int>(searchResults.size()) >= SettingsPage::MAX_RESULTS) break;
        }
        searchSelection = std::clamp(searchSelection, 0, std::max(0, static_cast<int>(searchResults.size()) - 1));
    }
    void jumpTo(const Page& rect, bool animate = true) {
        const auto l = currentLayout();
        // 跳到的那一行放在视口上方三分之一处，并闪一下高亮
        const int target = SettingsPage::clampScroll(l, rect.y - SettingsPage::VIEW_HEIGHT / 3);
        scrollTarget = target;
        if (!animate) scroll = target;
        flashRect = rect;
        flashUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(1200);
        isNeedRefreshUI = true;
    }
    void setSearchFocus(bool focused) {
        if (searchFocused == focused) return;
        searchFocused = focused;
        // 搜索框聚焦时临时启用输入法（中文搜索），离开即撤：快捷键录制需要按键原样送达。
        if (m_hwnd) {
            if (focused) ImmAssociateContextEx(m_hwnd, nullptr, IACE_DEFAULT);
            else ImmAssociateContext(m_hwnd, nullptr);
        }
        isNeedRefreshUI = true;
    }

    // ---- 绘制 --------------------------------------------------------------
    void drawSidebar(cv::Mat& m, const SettingsPage::Layout& l) {
        const auto& t = theme();
        cv::rectangle(m, { 0, 0, S(SettingsPage::SIDEBAR), m.rows }, jarkUtils::to_cv_scalar(t.sidebar), -1);
        // 搜索框
        const auto box = inWindow(SettingsPage::SEARCH);
        fillOutlined(m, box, t.card, searchFocused ? t.accent : (hover.target == Target::Search ? t.controlBorder : t.cardBorder),
            S(SettingsTheme::RADIUS_CONTROL), searchFocused ? 2 : 1);
        drawIcon(m, IDR_SVG_SETTINGS_SEARCH, { box.x + S(10), box.y + (box.height - S(16)) / 2, S(16), S(16) }, t.textMuted);
        font(SettingsTheme::FONT_BODY);
        const std::string shown = searchText.empty() ? (searchFocused ? "" : tr("搜索设置", "Search settings", "搜尋設定")) :
            searchText + (searchFocused ? "|" : "");
        textLeft(m, { box.x + S(34), box.y, box.width - S(34 + 32), box.height }, searchFocused && searchText.empty() ? "|" : shown.c_str(),
            searchText.empty() && !searchFocused ? t.textMuted : t.text);
        if (!searchText.empty())
            drawIcon(m, IDR_SVG_SETTINGS_CLEAR, { box.x + box.width - S(28), box.y + (box.height - S(14)) / 2, S(14), S(14) },
                hover.target == Target::SearchClear ? t.text : t.textMuted);

        if (!searchText.empty()) {
            if (searchResults.empty()) {
                font(SettingsTheme::FONT_SMALL);
                textLeft(m, inWindow({ 24, SettingsPage::NAV_TOP, SettingsPage::SIDEBAR - 48, 32 }),
                    tr("没有找到相关设置", "No matching settings", "沒有找到相關設定"), t.textMuted);
                return;
            }
            for (int i = 0; i < static_cast<int>(searchResults.size()); ++i) {
                const auto r = inWindow(SettingsPage::resultItem(i));
                if (i == searchSelection) fillRounded(m, r, t.navActive, S(SettingsTheme::RADIUS_CONTROL));
                else if (hover.target == Target::Result && hover.a == i) fillRounded(m, r, t.hover, S(SettingsTheme::RADIUS_CONTROL));
                font(SettingsTheme::FONT_BODY);
                textLeft(m, { r.x + S(12), r.y + S(4), r.width - S(20), S(20) }, searchResultLabels[i].c_str(), t.text);
                font(SettingsTheme::FONT_SMALL);
                textLeft(m, { r.x + S(12), r.y + S(23), r.width - S(20), S(17) }, sectionName(searchResults[i].second), t.textMuted);
            }
            return;
        }
        const int active = static_cast<int>(SettingsPage::activeSection(l, scrollPx()));
        for (int s = 0; s < SettingsPage::SECTION_COUNT; ++s) {
            const auto r = inWindow(SettingsPage::navItem(s));
            const bool isActive = s == active;
            if (isActive) fillRounded(m, r, t.navActive, S(SettingsTheme::RADIUS_CONTROL));
            else if (hover.target == Target::Nav && hover.a == s) fillRounded(m, r, t.hover, S(SettingsTheme::RADIUS_CONTROL));
            if (isActive) fillRounded(m, { r.x + S(4), r.y + S(10), S(3), r.height - S(20) }, t.accent, S(2));
            drawIcon(m, sectionIcon(static_cast<Section>(s)), { r.x + S(14), r.y + (r.height - S(SettingsTheme::ICON_NAV)) / 2,
                S(SettingsTheme::ICON_NAV), S(SettingsTheme::ICON_NAV) }, isActive ? t.accent : t.textMuted);
            font(SettingsTheme::FONT_BODY, isActive);
            textLeft(m, { r.x + S(44), r.y, r.width - S(52), r.height }, sectionName(static_cast<Section>(s)), t.text);
        }
    }

    void drawFooter(cv::Mat& m) {
        const auto& t = theme();
        const auto f = inWindow(SettingsPage::FOOTER_RECT);
        cv::rectangle(m, f, jarkUtils::to_cv_scalar(t.page), -1);
        cv::rectangle(m, { f.x, f.y, f.width, std::max(1, S(1)) }, jarkUtils::to_cv_scalar(t.divider), -1);
        drawIcon(m, IDR_SVG_SETTINGS_CHECK, { S(SettingsPage::CARD_X), f.y + (f.height - S(16)) / 2, S(16), S(16) }, t.textMuted);
        font(SettingsTheme::FONT_SMALL);
        textLeft(m, { S(SettingsPage::CARD_X + 24), f.y, S(360), f.height },
            tr("更改会立即保存", "Changes are saved automatically", "變更會立即儲存"), t.textMuted);
        drawButton(m, inWindow(SettingsPage::DONE_BUTTON), tr("完成", "Done", "完成"), true, Hit{ Target::Done });
    }

    void drawButton(cv::Mat& m, const cv::Rect& r, const char* label, bool primary, const Hit& self, bool enabled = true, int icon = 0) {
        const auto& t = theme();
        const bool hot = enabled && hover == self, down = hot && pressed == self;
        if (primary) fillRounded(m, r, enabled ? (down ? t.pressed : t.accent) : t.control, S(SettingsTheme::RADIUS_CONTROL));
        else fillOutlined(m, r, down ? t.pressed : hot ? t.hover : t.card, t.controlBorder, S(SettingsTheme::RADIUS_CONTROL));
        if (primary && enabled && hot && !down) fillRounded(m, r, t.accent, S(SettingsTheme::RADIUS_CONTROL));
        const uint32_t color = !enabled ? t.textMuted : primary ? t.onAccent : t.text;
        font(SettingsTheme::FONT_BODY);
        if (icon) {
            const int tw = textDrawer.measureWidth(label), iw = S(16), gap = S(8);
            const int x0 = r.x + (r.width - (tw + iw + gap)) / 2;
            drawIcon(m, icon, { x0, r.y + (r.height - iw) / 2, iw, iw }, color);
            textLeft(m, { x0 + iw + gap, r.y, r.width - (x0 - r.x) - iw - gap, r.height }, label, color);
        } else textCenter(m, r, label, color);
    }
    void drawIconButton(cv::Mat& m, const cv::Rect& r, int icon, const Hit& self, bool enabled = true, bool danger = false) {
        const auto& t = theme();
        const bool hot = enabled && hover == self;
        if (hot) fillRounded(m, r, pressed == self ? t.pressed : t.hover, S(SettingsTheme::RADIUS_CONTROL));
        const int size = S(SettingsTheme::ICON_INLINE);
        drawIcon(m, icon, { r.x + (r.width - size) / 2, r.y + (r.height - size) / 2, size, size },
            !enabled ? t.controlBorder : hot && danger ? t.danger : hot ? t.text : t.textMuted);
    }
    void drawField(cv::Mat& m, const cv::Rect& r, const std::string& text, bool placeholder, bool focused, const Hit& self) {
        const auto& t = theme();
        fillOutlined(m, r, t.control, focused ? t.accent : hover == self ? t.textMuted : t.controlBorder,
            S(SettingsTheme::RADIUS_CONTROL), focused ? 2 : 1);
        font(SettingsTheme::FONT_BODY);
        textLeft(m, { r.x + S(10), r.y, r.width - S(20), r.height }, text.c_str(), placeholder ? t.textMuted : t.text);
    }
    void drawToggle(cv::Mat& m, const cv::Rect& track, bool on, bool hot) {
        const auto& t = theme();
        const int knob = S(6);
        const double cy = track.y + track.height / 2.0;
        if (on) {
            fillRounded(m, track, t.accent, track.height / 2);
            fillDisc(m, track.x + track.width - track.height / 2.0, cy, hot ? knob + 1 : knob, t.onAccent);
        } else {
            fillOutlined(m, track, hot ? t.hover : t.card, hot ? t.text : t.textMuted, track.height / 2);
            fillDisc(m, track.x + track.height / 2.0, cy, (hot ? knob + 1 : knob) - 1, hot ? t.text : t.textMuted);
        }
    }
    void drawSegments(cv::Mat& m, const Page& group, const std::vector<std::string>& labels, int selected, Target target, int a) {
        const auto& t = theme();
        const auto g = inView(group);
        fillRounded(m, g, t.control, S(SettingsTheme::RADIUS_CONTROL));
        const int n = static_cast<int>(labels.size());
        font(SettingsTheme::FONT_BODY);
        for (int i = 0; i < n; ++i) {
            const auto seg = inView(SettingsPage::segment(group, n, i));
            const cv::Rect inner{ seg.x + S(3), seg.y + S(3), seg.width - S(6), seg.height - S(6) };
            const Hit self{ target, a, i };
            // 选中段是浮起的一块（卡片色 + 细描边 + 半粗字），不铺强调色：一屏十几个分段控件全是蓝块会很吵。
            if (i == selected) fillOutlined(m, inner, t.segmentOn, t.controlBorder, S(SettingsTheme::RADIUS_CONTROL - 2));
            else if (hover == self) fillRounded(m, inner, pressed == self ? t.pressed : t.hover, S(SettingsTheme::RADIUS_CONTROL - 2));
            font(SettingsTheme::FONT_BODY, i == selected);
            textCenter(m, { inner.x + S(4), inner.y, inner.width - S(8), inner.height }, labels[i].c_str(), i == selected ? t.text : t.textMuted);
        }
    }
    void rowHover(cv::Mat& m, const Page& row) {
        const auto r = inView({ row.x + 4, row.y + 2, row.width - 8, row.height - 4 });
        fillRounded(m, r, theme().hover, S(SettingsTheme::RADIUS_CONTROL));
    }
    void divider(cv::Mat& m, const Page& row) {
        const auto r = inView({ row.x + SettingsPage::ROW_PAD, row.y, row.width - SettingsPage::ROW_PAD * 2, 1 });
        cv::rectangle(m, { r.x, r.y, r.width, std::max(1, S(1)) }, jarkUtils::to_cv_scalar(theme().divider), -1);
    }
    void cardHeader(cv::Mat& m, const Page& card, const char* title, const char* subtitle = nullptr) {
        const auto& t = theme();
        font(SettingsTheme::FONT_BODY, true);
        const auto r = inView({ card.x + SettingsPage::ROW_PAD, card.y, card.width - SettingsPage::ROW_PAD * 2, SettingsPage::HEADER_H });
        if (subtitle) {
            textLeft(m, { r.x, r.y + S(8), r.width, S(22) }, title, t.text);
            font(SettingsTheme::FONT_SMALL);
            textLeft(m, { r.x, r.y + S(30), S(360), S(18) }, subtitle, t.textMuted);
        } else textLeft(m, r, title, t.text);
        divider(m, { card.x, card.y + SettingsPage::HEADER_H - 1, card.width, 1 });
    }

    void drawOptionRow(cv::Mat& m, const SettingsPage::Placed& item) {
        const auto& t = theme();
        const auto& row = SettingsPage::OPTION_ROWS[item.index];
        const auto def = optionDef(row.legacy);
        const bool stacked = isStacked(item);
        if (!item.firstInCard) divider(m, item.rect);
        const bool rowHot = hover.target == Target::OptionRow && hover.a == item.index;
        if (rowHot || (hover.target == Target::Slider && hover.a == item.index)) rowHover(m, item.rect);
        font(SettingsTheme::FONT_BODY);
        textLeft(m, inView(SettingsPage::labelRect(item.rect, stacked)), optionLabel(def), t.text);
        const int value = optionValue(row.legacy);
        switch (row.kind) {
        case SettingsPage::Kind::Toggle:
            drawToggle(m, inView(SettingsPage::toggleTrack(item.rect)), value != 0, rowHot);
            break;
        case SettingsPage::Kind::Segmented: {
            std::vector<std::string> labels;
            for (int id : def.options) labels.emplace_back(getUIString(id));
            drawSegments(m, SettingsPage::segmentGroup(item.rect, stacked), labels, std::clamp(value, 0, row.options - 1), Target::Segment, item.index);
            break;
        }
        case SettingsPage::Kind::Slider: {
            const auto trackPage = SettingsPage::sliderTrack(item.rect);
            const auto track = inView(trackPage);
            const int level = std::clamp(value, 0, row.options - 1);
            const int knobX = S(SettingsPage::sliderKnobX(trackPage, row.options, level) - SettingsPage::SIDEBAR);
            fillRounded(m, track, t.control == t.card ? t.controlBorder : t.controlBorder, track.height / 2);
            fillRounded(m, { track.x, track.y, std::max(1, knobX - track.x), track.height }, t.accent, track.height / 2);
            const bool hot = hover.target == Target::Slider && hover.a == item.index;
            const int radius = S(hot || sliderDragging == item.index ? 9 : 8);
            fillDisc(m, knobX + 0.5, track.y + track.height / 2.0, radius, t.accent);
            fillDisc(m, knobX + 0.5, track.y + track.height / 2.0, radius - S(4), t.card);
            if (sliderFocused == item.index)
                cv::circle(m, { knobX * 4, (track.y + track.height / 2) * 4 }, (radius + S(3)) * 4, jarkUtils::to_cv_scalar(t.accent), std::max(1, S(1)), cv::LINE_AA, 2);
            textCenter(m, inView(SettingsPage::sliderValue(item.rect)), std::format("{} / {}", level + 1, row.options).c_str(), t.textMuted);
            break;
        }
        }
    }

    void drawEditors(cv::Mat& m, const Page& card) {
        const auto& t = theme();
        const int count = static_cast<int>(GlobalVar::externalEditors.size());
        cardHeader(m, card, tr("外部图片编辑器", "External image editors", "外部圖片編輯器"),
            tr("右键菜单「编辑图片」里列出的程序，最多 10 个", "Listed under Edit image in the menu, up to 10", "右鍵選單「編輯圖片」裡列出的程式，最多 10 個"));
        drawButton(m, inView(SettingsPage::editorAdd(card)), tr("添加应用…", "Add app…", "新增應用程式…"), false,
            Hit{ Target::EditorAdd }, count < ExternalEditorConfig::MAX_EDITORS, IDR_SVG_SETTINGS_PLUS);
        if (count == 0) {
            font(SettingsTheme::FONT_BODY);
            textLeft(m, inView({ card.x + SettingsPage::ROW_PAD, card.y + SettingsPage::HEADER_H, card.width - 32, SettingsPage::ROW_H }),
                tr("还没有添加编辑器", "No editors yet", "還沒有新增編輯器"), t.textMuted);
        }
        for (int i = 0; i < count; ++i) {
            if (i > 0) divider(m, SettingsPage::editorRow(card, i));
            const auto& editor = GlobalVar::externalEditors[i];
            const bool editing = editorNameCapture && *editorNameCapture == static_cast<std::size_t>(i);
            drawField(m, inView(SettingsPage::editorName(card, i)),
                jarkUtils::wstringToUtf8(editing ? editorNameBuffer + L"|" : editor.name), false, editing, Hit{ Target::EditorName, i });
            drawField(m, inView(SettingsPage::editorPath(card, i)), jarkUtils::wstringToUtf8(editor.path), true, false, Hit{ Target::EditorPath, i });
            drawIconButton(m, inView(SettingsPage::editorRemove(card, i)), IDR_SVG_SETTINGS_TRASH, Hit{ Target::EditorRemove, i }, true, true);
        }
        font(SettingsTheme::FONT_SMALL);
        textLeft(m, inView({ card.x + SettingsPage::ROW_PAD, card.bottom() - 40, card.width - 32, 32 }),
            tr("点名称可改名；点路径可更换程序", "Click a name to rename it, or a path to choose another program", "點名稱可改名；點路徑可更換程式"), t.textMuted);
    }

    static FileTargetConfig::Operation targetOperation(int index) {
        return index == 1 ? FileTargetConfig::Operation::Move : FileTargetConfig::Operation::Copy;
    }
    void drawTargets(cv::Mat& m, const Page& card) {
        const auto& t = theme();
        cardHeader(m, card, tr("复制 / 移动的默认位置", "Default copy / move folders", "複製 / 移動的預設位置"),
            tr("快捷键「复制到 / 移动到指定位置」使用；文件夹不存在时自动创建", "Used by the copy/move shortcuts; created if missing", "快速鍵「複製到 / 移動到指定位置」使用；資料夾不存在時自動建立"));
        for (int i = 0; i < 2; ++i) {
            const auto row = SettingsPage::targetRow(card, i);
            if (i > 0) divider(m, row);
            font(SettingsTheme::FONT_BODY);
            textLeft(m, inView({ row.x + SettingsPage::ROW_PAD, row.y, 88, row.height }), i == 0 ? tr("复制到", "Copy to", "複製到") : tr("移动到", "Move to", "移動到"), t.text);
            const std::wstring target = FileTargetConfig::activeTarget(GlobalVar::fileTargets, targetOperation(i));
            drawField(m, inView(SettingsPage::targetPath(card, i)), target.empty() ? tr("点击输入路径", "Click to enter a path", "點擊輸入路徑") :
                jarkUtils::wstringToUtf8(target), target.empty(), false, Hit{ Target::TargetPath, i });
            drawIconButton(m, inView(SettingsPage::targetChoose(card, i)), IDR_SVG_SETTINGS_FILES, Hit{ Target::TargetChoose, i });
            drawIconButton(m, inView(SettingsPage::targetClear(card, i)), IDR_SVG_SETTINGS_CLEAR, Hit{ Target::TargetClear, i }, !target.empty(), true);
        }
    }

    void drawAssociation(cv::Mat& m, const Page& card) {
        const auto& t = theme();
        const auto filterRect = SettingsPage::associationFilter(card);
        const auto f = inView(filterRect);
        drawField(m, f, associationFilter.empty() ? (associationFocused ? "|" : tr("筛选格式", "Filter formats", "篩選格式")) :
            associationFilter + (associationFocused ? "|" : ""), associationFilter.empty() && !associationFocused, associationFocused, Hit{ Target::AssocFilter });
        font(SettingsTheme::FONT_SMALL);
        const auto count = std::format("{} {} / {}", tr("已选", "Selected", "已選"), checkedExt.size(), allSupportExt.size());
        textLeft(m, inView({ card.right() - SettingsPage::ROW_PAD - 160, card.y, 160, SettingsPage::HEADER_H }), count.c_str(), t.textMuted);
        const auto visible = filteredExtensions();
        font(SettingsTheme::FONT_SMALL);
        for (int i = 0; i < static_cast<int>(visible.size()); ++i) {
            const auto tagPage = SettingsPage::associationTag(card, i);
            const auto r = inView(tagPage);
            const bool on = checkedExt.contains(std::string(visible[i]));
            const bool hot = hover == Hit{ Target::AssocTag, i };
            if (on) fillOutlined(m, r, t.highlight, t.accent, S(SettingsTheme::RADIUS_CONTROL));
            else fillOutlined(m, r, hot ? t.hover : t.card, hot ? t.textMuted : t.controlBorder, S(SettingsTheme::RADIUS_CONTROL));
            textCenter(m, r, visible[i].data(), on ? t.text : t.textMuted);
        }
        if (visible.empty()) {
            font(SettingsTheme::FONT_BODY);
            textLeft(m, inView({ card.x + SettingsPage::ROW_PAD, card.y + SettingsPage::HEADER_H, card.width - 32, 30 }),
                tr("没有匹配的格式", "No matching formats", "沒有符合的格式"), t.textMuted);
        }
        font(SettingsTheme::FONT_SMALL);
        textDrawer.putWrappedLeft(m, inView(SettingsPage::associationNote(card)), getUIString(11), t.textMuted);
        constexpr std::array<int, 4> ids{ 7, 8, 9, 10 };
        for (int i = 0; i < 4; ++i)
            drawButton(m, inView(SettingsPage::associationButton(card, i)), getUIString(ids[i]), i == 3, Hit{ Target::AssocButton, i });
    }

    std::string capturePrompt() const {
        std::string held;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) held += "Ctrl + ";
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) held += "Shift + ";
        if ((GetKeyState(VK_MENU) & 0x8000) != 0) held += "Alt + ";
        if (!held.empty()) return held + tr("？", "?", "？");
        return tr("请按新组合…", "Press keys…", "請按新組合…");
    }

    void drawWheel(cv::Mat& m, const Page& card) {
        const auto& t = theme();
        cardHeader(m, card, tr("滚轮方案", "Mouse wheel", "滾輪方案"),
            tr("单图与连续阅读各自一套，互不影响", "Separate for single images and continuous reading", "單圖與連續閱讀各自一套，互不影響"));
        drawSegments(m, SettingsPage::wheelMode(card), { tr("单图", "Single image", "單圖"), tr("连续阅读", "Reading", "連續閱讀") },
            editingReaderWheel ? 1 : 0, Target::WheelMode, 0);
        for (int i = 0; i < 4; ++i) {
            const auto row = SettingsPage::wheelRow(card, i);
            if (i > 0) divider(m, row);
            font(SettingsTheme::FONT_BODY);
            textLeft(m, inView(SettingsPage::labelRect(row, true)), wheelName(i), t.text);
            const auto current = editingReaderWheel ? ShortcutConfig::getReaderWheelAction(GlobalVar::settingParameter.reserve, i) :
                ShortcutConfig::getWheelAction(GlobalVar::settingParameter.reserve, i);
            std::vector<std::string> labels;
            for (int a = 0; a < static_cast<int>(ShortcutConfig::WheelAction::Count); ++a)
                labels.emplace_back(wheelActionName(static_cast<ShortcutConfig::WheelAction>(a)));
            drawSegments(m, SettingsPage::segmentGroup(row, true), labels, static_cast<int>(current), Target::WheelSegment, i);
        }
    }

    void drawKeyboard(cv::Mat& m, const Page& card) {
        const auto& t = theme();
        cardHeader(m, card, tr("键盘快捷键", "Keyboard shortcuts", "鍵盤快速鍵"),
            tr("点按键框后按新组合，可带 Ctrl / Shift / Alt", "Click a key box, then press a new combination", "點按鍵框後按新組合，可帶 Ctrl / Shift / Alt"));
        drawButton(m, inView(SettingsPage::keyboardReset(card)), tr("恢复默认", "Reset", "恢復預設"), false, Hit{ Target::KeyReset }, true, IDR_SVG_SETTINGS_RESET);
        const int s = scrollPx();
        for (int i = 0; i < SettingsPage::KEYBOARD_ROWS; ++i) {
            const auto row = SettingsPage::keyboardRow(card, i);
            if (row.bottom() < s || row.y > s + SettingsPage::VIEW_HEIGHT) continue;
            if (i > 0) divider(m, row);
            const auto& item = shortcutItems[i];
            if (hover.target == Target::KeyCap && hover.a == i) rowHover(m, row);
            font(SettingsTheme::FONT_BODY);
            textLeft(m, inView({ row.x + SettingsPage::ROW_PAD, row.y, 300, row.height }), tr(item.nameZH, item.nameEN, item.nameTW), t.text);
            const bool capturing = shortcutCapture && *shortcutCapture == item.action;
            const uint32_t binding = ShortcutConfig::getBinding(GlobalVar::settingParameter.reserve, item.action);
            const auto cap = inView(SettingsPage::keyCap(card, i));
            fillOutlined(m, cap, t.control, capturing ? t.accent : t.controlBorder, S(SettingsTheme::RADIUS_CONTROL), capturing ? 2 : 1);
            const std::string keyText = capturing ? capturePrompt() :
                binding ? ShortcutConfig::keyName(binding, GlobalVar::settingParameter.UI_LANG) : std::string(tr("未设置", "Not set", "未設定"));
            font(SettingsTheme::FONT_SMALL, binding && !capturing);
            textCenter(m, cap, keyText.c_str(), capturing ? t.accent : binding ? t.text : t.textMuted);
            drawIconButton(m, inView(SettingsPage::keyClear(card, i)), IDR_SVG_SETTINGS_CLEAR, Hit{ Target::KeyClear, i }, binding != 0, true);
        }
        font(SettingsTheme::FONT_SMALL);
        textLeft(m, inView(SettingsPage::keyboardFooter(card)),
            tr("固定菜单：Ctrl + 右键 / Shift + F10（不可更改）", "Menu: Ctrl + right-click / Shift + F10 (fixed)", "固定選單：Ctrl + 右鍵 / Shift + F10（不可更改）"), t.textMuted);
    }

    // ---- 关于 --------------------------------------------------------------
    std::array<bool, 2> donateQrLoaded{ false, false };
    std::array<cv::Mat, 2> donateQrCache{};
    const cv::Mat& donateQrMat(int index) {
        static const std::array<int, 2> ids{ IDB_PNG_DONATE_ALIPAY, IDB_PNG_DONATE_WECHAT };
        auto& cached = donateQrCache[index];
        if (!donateQrLoaded[index]) {
            donateQrLoaded[index] = true;
            const auto rc = jarkUtils::GetResource(ids[index], L"PNG");
            if (rc.ptr != nullptr && rc.size > 0)
                cached = cv::imdecode(cv::Mat(1, static_cast<int>(rc.size), CV_8UC1, (uint8_t*)rc.ptr), cv::IMREAD_COLOR);
        }
        return cached;
    }
    bool donateCodesAvailable() { return !donateQrMat(0).empty() && !donateQrMat(1).empty(); }
    static uint32_t donateHeartColor() { return GlobalVar::isCurrentUIDarkMode ? 0xFFFF6B6B : 0xFFD93025; }

    void drawAbout(cv::Mat& m, const Page& card) {
        const auto& t = theme();
        auto line = [&](int y, int h, const char* text, uint32_t color, int size, bool bold = false) {
            font(size, bold);
            textCenter(m, inView({ card.x + 24, card.y + y, card.width - 48, h }), text, color);
        };
        if (donateExpanded && donateCodesAvailable()) {
            line(20, 32, tr("请作者喝杯咖啡", "Buy the author a coffee", "請作者喝杯咖啡"), t.text, SettingsTheme::FONT_BODY, true);
            constexpr std::array<const char*, 2> zh{ "支付宝", "微信" }, en{ "Alipay", "WeChat Pay" }, tw{ "支付寶", "微信" };
            for (int i = 0; i < 2; ++i) {
                const auto slot = inView(SettingsPage::aboutQr(card, i));
                const cv::Mat& code = donateQrMat(i);
                // 二维码底必须是白的：深色卡片上直接贴，静区会融进背景，扫码器找不到边界。
                fillRounded(m, { slot.x - S(8), slot.y - S(8), slot.width + S(16), slot.height + S(16) }, 0xFFFFFFFF, S(SettingsTheme::RADIUS_CARD));
                const cv::Rect clip = slot & cv::Rect(0, 0, m.cols, m.rows);
                if (!clip.empty()) {
                    cv::Mat resized, rgba;
                    cv::resize(code, resized, { slot.width, slot.height }, 0, 0, cv::INTER_AREA);
                    cv::cvtColor(resized, rgba, cv::COLOR_BGR2BGRA);
                    rgba(cv::Rect(clip.x - slot.x, clip.y - slot.y, clip.width, clip.height)).copyTo(m(clip));
                }
                font(SettingsTheme::FONT_SMALL);
                const auto qrPage = SettingsPage::aboutQr(card, i);
                textCenter(m, inView({ qrPage.x, qrPage.bottom() + 12, qrPage.width, 20 }), tr(zh[i], en[i], tw[i]), t.textMuted);
            }
            line(SettingsPage::aboutQr(card, 0).bottom() - card.y + 40, 20, tr("点卡片任意处返回", "Click the card to go back", "點卡片任意處返回"), t.textMuted, SettingsTheme::FONT_SMALL);
        } else {
            const int iconSize = S(64);
            const auto iconRect = inView({ card.centerX() - 32, card.y + 32, 64, 64 });
            const auto logo = jarkUtils::iconToMat(IDI_YEIMAGEVIEWER, iconSize);
            if (!logo.empty()) jarkUtils::overlayImg(m, logo, iconRect.x, iconRect.y);
            line(108, 32, "YeImageViewer", t.text, SettingsTheme::FONT_HERO, true);
            // 版本号 · 提交号前 7 位 · 编译时间：反馈问题时一眼对上是哪一次构建
            const auto versionText = std::format("{}  ·  {}  ·  {}", jarkUtils::wstringToUtf8(appVersion), BuildInfo::commitId(), BuildInfo::buildTime());
            font(SettingsTheme::FONT_SMALL);
            const int vw = textDrawer.measureWidth(versionText.c_str()) + S(32);
            const auto pill = inView({ card.centerX(), card.y + 150, 0, 28 });
            fillRounded(m, { pill.x - vw / 2, pill.y, vw, pill.height }, t.control, pill.height / 2);
            textCenter(m, { pill.x - vw / 2, pill.y, vw, pill.height }, versionText.c_str(), t.text);
            line(194, 22, tr("基于 JarkViewer 开发  ·  GNU GPL v3", "Based on JarkViewer  ·  GNU GPL v3", "基於 JarkViewer 開發  ·  GNU GPL v3"), t.textMuted, SettingsTheme::FONT_SMALL);
            line(218, 22, tr("作者  yakoye", "Author  yakoye", "作者  yakoye"), t.textMuted, SettingsTheme::FONT_SMALL);
            divider(m, { card.x + 72, card.y + 256, card.width - 144, 1 });
            line(268, 20, std::format("{}: {}", getUIString(19), BuildInfo::buildTime()).c_str(), t.textMuted, SettingsTheme::FONT_SMALL);
            line(290, 20, std::format("Commit ID: {}", BuildInfo::commitId()).c_str(), t.textMuted, SettingsTheme::FONT_SMALL);
            if (donateCodesAvailable()) {
                const auto link = SettingsPage::aboutDonateLink(card);
                const auto r = inView(link);
                const bool hot = hover.target == Target::DonateToggle;
                if (hot) fillRounded(m, { r.x + r.width / 2 - S(150), r.y, S(300), r.height }, t.hover, S(SettingsTheme::RADIUS_CONTROL));
                font(SettingsTheme::FONT_BODY);
                const char* words = tr("觉得不错？赞赏一下作者~", "Like it? Buy the author a coffee~", "覺得不錯？讚賞一下作者~");
                const int ww = textDrawer.measureWidth(words), iw = S(16), gap = S(8);
                const int x0 = r.x + (r.width - ww - iw - gap) / 2;
                drawIcon(m, IDR_SVG_SETTINGS_HEART, { x0, r.y + (r.height - iw) / 2, iw, iw }, donateHeartColor());
                textLeft(m, { x0 + iw + gap, r.y, r.width - (x0 - r.x) - iw - gap, r.height }, words, t.accent);
            }
        }
        drawButton(m, inView(SettingsPage::aboutButton(card, 0)), tr("访问本项目", "Project page", "造訪本專案"), true, Hit{ Target::AboutButton, 0 }, true, IDR_SVG_SETTINGS_EXTERNAL);
        drawButton(m, inView(SettingsPage::aboutButton(card, 1)), tr("访问上游项目", "Upstream", "造訪上游專案"), false, Hit{ Target::AboutButton, 1 }, true, IDR_SVG_SETTINGS_EXTERNAL);
    }

    void drawScrollbar(cv::Mat& m, const SettingsPage::Layout& l) {
        const int h = SettingsPage::thumbHeight(l);
        if (!h) return;
        const auto& t = theme();
        const bool hot = hover.target == Target::Thumb || hover.target == Target::Track || thumbDragging;
        const int w = hot ? SettingsPage::SCROLLBAR_W : SettingsPage::SCROLLBAR_W - 3;
        const Page thumb{ SettingsPage::SCROLLBAR_TRACK.right() - w, SettingsPage::thumbY(l, scrollPx()), w, h };
        fillRounded(m, inWindow(thumb), thumbDragging ? t.scrollPressed : hot ? t.scrollHover : t.scrollThumb, S(w) / 2);
    }

    void drawingUI() override {
        const auto now = std::chrono::steady_clock::now();
        const double dt = lastFrame == std::chrono::steady_clock::time_point{} ? 16.0 :
            std::chrono::duration<double, std::milli>(now - lastFrame).count();
        lastFrame = now;
        std::lock_guard canvasLock(canvasMutex);
        ensureCanvas();
        const auto l = currentLayout();
        applyPendingEntry(l);
        scrollTarget = SettingsPage::clampScroll(l, static_cast<int>(std::lround(scrollTarget)));
        // 平滑滚动：每帧朝目标走一段（约 120 ms 走完 90%），拖滚动条时不做动画。
        if (thumbDragging) scroll = scrollTarget;
        else if (std::abs(scrollTarget - scroll) > 0.5) {
            scroll += (scrollTarget - scroll) * (1.0 - std::exp(-std::clamp(dt, 1.0, 50.0) / 52.0));
            isNeedRefreshUI = true;
        } else scroll = scrollTarget;
        const bool flashing = now < flashUntil;
        if (flashing) isNeedRefreshUI = true;

        const auto& t = theme();
        winCanvas.setTo(jarkUtils::to_cv_scalar(t.page));
        cv::Mat view = winCanvas(cv::Rect(S(SettingsPage::SIDEBAR), 0, winCanvas.cols - S(SettingsPage::SIDEBAR), std::min(winCanvas.rows, S(SettingsPage::VIEW_HEIGHT))));
        const int s = scrollPx();
        auto visible = [&](const Page& r) { return r.bottom() >= s && r.y <= s + SettingsPage::VIEW_HEIGHT; };
        for (int sec = 0; sec < SettingsPage::SECTION_COUNT; ++sec) {
            const Page title{ SettingsPage::CARD_X, l.sectionTop[sec], SettingsPage::CARD_W, SettingsPage::TITLE_H };
            if (!visible(title)) continue;
            font(SettingsTheme::FONT_TITLE, true);
            textLeft(view, inView(title), sectionName(static_cast<Section>(sec)), t.text);
        }
        for (const auto& card : l.cards)
            if (visible(card.rect)) fillOutlined(view, inView(card.rect), t.card, t.cardBorder, S(SettingsTheme::RADIUS_CARD));
        if (flashing && visible(flashRect))
            fillRounded(view, inView({ flashRect.x + 4, flashRect.y + 2, flashRect.width - 8, flashRect.height - 4 }), t.highlight, S(SettingsTheme::RADIUS_CONTROL));
        for (const auto& item : l.items) {
            if (!visible(item.rect)) continue;
            switch (item.block) {
            case SettingsPage::Block::Option: drawOptionRow(view, item); break;
            case SettingsPage::Block::Editors: drawEditors(view, item.rect); break;
            case SettingsPage::Block::Targets: drawTargets(view, item.rect); break;
            case SettingsPage::Block::Association: drawAssociation(view, item.rect); break;
            case SettingsPage::Block::Wheel: drawWheel(view, item.rect); break;
            case SettingsPage::Block::Keyboard: drawKeyboard(view, item.rect); break;
            case SettingsPage::Block::About: drawAbout(view, item.rect); break;
            }
        }
        drawScrollbar(winCanvas, l);
        drawFooter(winCanvas);
        drawSidebar(winCanvas, l);
    }

    // 外部入口（F1/F3/F4、菜单、工具栏）指定的分类：一打开、或窗口已开时被再次唤起，都直接定位过去。
    // 绘制、命中、测试定位都先调它——否则在第一帧画出来之前的点击/定位会被第一帧的定位冲掉。
    void applyPendingEntry(const SettingsPage::Layout& l) {
        const int entry = curTabIdx;
        if (entry == appliedEntry) return;
        appliedEntry = entry;
        scroll = scrollTarget = SettingsPage::scrollTargetFor(l, SettingsPage::sectionForEntry(entry));
    }

    // ---- 命中 --------------------------------------------------------------
    Hit hitTest(int x, int y) {
        const auto l = currentLayout();
        applyPendingEntry(l);
        if (x < SettingsPage::SIDEBAR) {
            if (SettingsPage::SEARCH.contains(x, y)) {
                if (!searchText.empty() && x >= SettingsPage::SEARCH.right() - 32) return { Target::SearchClear };
                return { Target::Search };
            }
            if (!searchText.empty()) {
                for (int i = 0; i < static_cast<int>(searchResults.size()); ++i)
                    if (SettingsPage::resultItem(i).contains(x, y)) return { Target::Result, i };
                return {};
            }
            for (int s = 0; s < SettingsPage::SECTION_COUNT; ++s)
                if (SettingsPage::navItem(s).contains(x, y)) return { Target::Nav, s };
            return {};
        }
        if (y >= SettingsPage::VIEW_HEIGHT) {
            if (SettingsPage::DONE_BUTTON.contains(x, y)) return { Target::Done };
            return {};
        }
        if (SettingsPage::SCROLLBAR_HIT.contains(x, y) && SettingsPage::thumbHeight(l)) {
            const int ty = SettingsPage::thumbY(l, scrollPx());
            return { y >= ty && y < ty + SettingsPage::thumbHeight(l) ? Target::Thumb : Target::Track };
        }
        const int py = y + scrollPx();
        for (const auto& item : l.items) {
            if (!item.rect.contains(x, py)) continue;
            const auto& card = item.rect;
            switch (item.block) {
            case SettingsPage::Block::Option: {
                const auto& row = SettingsPage::OPTION_ROWS[item.index];
                if (row.kind == SettingsPage::Kind::Toggle) return { Target::OptionRow, item.index };
                if (row.kind == SettingsPage::Kind::Slider) {
                    const auto track = SettingsPage::sliderTrack(card);
                    if (Page{ track.x - 12, card.y, track.width + 24, card.height }.contains(x, py)) return { Target::Slider, item.index };
                    return {};
                }
                const auto group = SettingsPage::segmentGroup(card, isStacked(item));
                if (group.contains(x, py)) return { Target::Segment, item.index, SettingsPage::segmentAt(group, row.options, x) };
                return {};
            }
            case SettingsPage::Block::Editors: {
                if (SettingsPage::editorAdd(card).contains(x, py)) return { Target::EditorAdd };
                for (int i = 0; i < static_cast<int>(GlobalVar::externalEditors.size()); ++i) {
                    if (SettingsPage::editorName(card, i).contains(x, py)) return { Target::EditorName, i };
                    if (SettingsPage::editorPath(card, i).contains(x, py)) return { Target::EditorPath, i };
                    if (SettingsPage::editorRemove(card, i).contains(x, py)) return { Target::EditorRemove, i };
                }
                return {};
            }
            case SettingsPage::Block::Targets:
                for (int i = 0; i < 2; ++i) {
                    if (SettingsPage::targetPath(card, i).contains(x, py)) return { Target::TargetPath, i };
                    if (SettingsPage::targetChoose(card, i).contains(x, py)) return { Target::TargetChoose, i };
                    if (SettingsPage::targetClear(card, i).contains(x, py)) return { Target::TargetClear, i };
                }
                return {};
            case SettingsPage::Block::Association: {
                if (SettingsPage::associationFilter(card).contains(x, py)) return { Target::AssocFilter };
                const int n = static_cast<int>(filteredExtensions().size());
                for (int i = 0; i < n; ++i) if (SettingsPage::associationTag(card, i).contains(x, py)) return { Target::AssocTag, i };
                for (int i = 0; i < 4; ++i) if (SettingsPage::associationButton(card, i).contains(x, py)) return { Target::AssocButton, i };
                return {};
            }
            case SettingsPage::Block::Wheel: {
                const auto mode = SettingsPage::wheelMode(card);
                if (mode.contains(x, py)) return { Target::WheelMode, 0, SettingsPage::segmentAt(mode, 2, x) };
                for (int i = 0; i < 4; ++i) {
                    const auto group = SettingsPage::segmentGroup(SettingsPage::wheelRow(card, i), true);
                    if (group.contains(x, py)) return { Target::WheelSegment, i, SettingsPage::segmentAt(group, 4, x) };
                }
                return {};
            }
            case SettingsPage::Block::Keyboard: {
                if (SettingsPage::keyboardReset(card).contains(x, py)) return { Target::KeyReset };
                for (int i = 0; i < SettingsPage::KEYBOARD_ROWS; ++i) {
                    if (SettingsPage::keyClear(card, i).contains(x, py)) return { Target::KeyClear, i };
                    if (SettingsPage::keyboardRow(card, i).contains(x, py)) return { Target::KeyCap, i };
                }
                return {};
            }
            case SettingsPage::Block::About: {
                for (int i = 0; i < 2; ++i) if (SettingsPage::aboutButton(card, i).contains(x, py)) return { Target::AboutButton, i };
                if (donateExpanded) return { Target::DonateToggle };   // 背面整张卡片都能点回去
                if (donateCodesAvailable() && SettingsPage::aboutDonateLink(card).contains(x, py)) return { Target::DonateToggle };
                return {};
            }
            }
        }
        return {};
    }

    // 测试定位用：某个命中目标在页面上的矩形（Option/Segment/Slider 的 b 是选项）
    std::optional<Page> targetRect(const Hit& hit) {
        const auto l = currentLayout();
        auto block = [&](SettingsPage::Block b) -> std::optional<Page> {
            if (const auto* item = findBlock(l, b)) return item->rect; return std::nullopt; };
        switch (hit.target) {
        case Target::Search: return SettingsPage::SEARCH;
        case Target::Nav: return SettingsPage::navItem(hit.a);
        case Target::Done: return SettingsPage::DONE_BUTTON;
        case Target::OptionRow: case Target::Segment: case Target::Slider: {
            const auto* item = findOption(l, hit.a);
            if (!item) return std::nullopt;
            const auto& row = SettingsPage::OPTION_ROWS[hit.a];
            if (row.kind == SettingsPage::Kind::Toggle) return SettingsPage::toggleTrack(item->rect);
            if (row.kind == SettingsPage::Kind::Slider) {
                const auto track = SettingsPage::sliderTrack(item->rect);
                const int x = SettingsPage::sliderKnobX(track, row.options, hit.b);
                return Page{ x, track.y - 6, 1, 16 };
            }
            return SettingsPage::segment(SettingsPage::segmentGroup(item->rect, isStacked(*item)), row.options, hit.b);
        }
        case Target::EditorAdd: if (auto c = block(SettingsPage::Block::Editors)) return SettingsPage::editorAdd(*c); break;
        case Target::EditorName: if (auto c = block(SettingsPage::Block::Editors)) return SettingsPage::editorName(*c, hit.a); break;
        case Target::EditorPath: if (auto c = block(SettingsPage::Block::Editors)) return SettingsPage::editorPath(*c, hit.a); break;
        case Target::EditorRemove: if (auto c = block(SettingsPage::Block::Editors)) return SettingsPage::editorRemove(*c, hit.a); break;
        case Target::TargetPath: if (auto c = block(SettingsPage::Block::Targets)) return SettingsPage::targetPath(*c, hit.a); break;
        case Target::TargetChoose: if (auto c = block(SettingsPage::Block::Targets)) return SettingsPage::targetChoose(*c, hit.a); break;
        case Target::TargetClear: if (auto c = block(SettingsPage::Block::Targets)) return SettingsPage::targetClear(*c, hit.a); break;
        case Target::AssocFilter: if (auto c = block(SettingsPage::Block::Association)) return SettingsPage::associationFilter(*c); break;
        case Target::AssocTag: if (auto c = block(SettingsPage::Block::Association)) return SettingsPage::associationTag(*c, hit.a); break;
        case Target::AssocButton: if (auto c = block(SettingsPage::Block::Association)) return SettingsPage::associationButton(*c, hit.a); break;
        case Target::WheelMode: if (auto c = block(SettingsPage::Block::Wheel)) return SettingsPage::segment(SettingsPage::wheelMode(*c), 2, hit.b); break;
        case Target::WheelSegment: if (auto c = block(SettingsPage::Block::Wheel))
            return SettingsPage::segment(SettingsPage::segmentGroup(SettingsPage::wheelRow(*c, hit.a), true), 4, hit.b); break;
        case Target::KeyReset: if (auto c = block(SettingsPage::Block::Keyboard)) return SettingsPage::keyboardReset(*c); break;
        case Target::KeyCap: if (auto c = block(SettingsPage::Block::Keyboard)) return SettingsPage::keyCap(*c, hit.a); break;
        case Target::KeyClear: if (auto c = block(SettingsPage::Block::Keyboard)) return SettingsPage::keyClear(*c, hit.a); break;
        case Target::AboutButton: if (auto c = block(SettingsPage::Block::About)) return SettingsPage::aboutButton(*c, hit.a); break;
        case Target::DonateToggle: if (auto c = block(SettingsPage::Block::About)) return donateExpanded ? *c : SettingsPage::aboutDonateLink(*c); break;
        default: break;
        }
        return std::nullopt;
    }

    // ---- 动作 --------------------------------------------------------------
    void updateWindowAttribute() {
        if (!hwnd) return;
        BOOL themeMode = GlobalVar::isCurrentUIDarkMode;
        DwmSetWindowAttribute(hwnd, DWMWINDOWATTRIBUTE::DWMWA_USE_IMMERSIVE_DARK_MODE, &themeMode, sizeof(BOOL));
    }
    void saveExternalEditors() { ExternalEditorConfig::save(GlobalVar::externalEditorsPath, GlobalVar::externalEditors); }
    void saveFileTargets() { FileTargetConfig::save(GlobalVar::externalEditorsPath, GlobalVar::fileTargets); }

    void commitEditorName() {
        if (!editorNameCapture || *editorNameCapture >= GlobalVar::externalEditors.size()) {
            editorNameCapture.reset(); editorNameBuffer.clear(); return;
        }
        auto& editor = GlobalVar::externalEditors[*editorNameCapture];
        editor.name = ExternalEditorConfig::resolvedName(editorNameBuffer, editor.path);
        editorNameCapture.reset(); editorNameBuffer.clear();
        saveExternalEditors();
        isNeedRefreshUI = true;
    }

    void addEditor() {
        if (GlobalVar::externalEditors.size() >= ExternalEditorConfig::MAX_EDITORS) return;
        const std::wstring selected = jarkUtils::SelectExecutable(m_hwnd);
        if (selected.empty()) return;
        ExternalEditorConfig::Entry entry{ ExternalEditorConfig::defaultName(selected), selected };
        if (ExternalEditorConfig::add(GlobalVar::externalEditors, entry)) {
            const auto added = std::find_if(GlobalVar::externalEditors.begin(), GlobalVar::externalEditors.end(),
                [&](const auto& editor) { return _wcsicmp(editor.path.c_str(), selected.c_str()) == 0; });
            editorNameCapture = static_cast<std::size_t>(std::distance(GlobalVar::externalEditors.begin(), added));
            editorNameBuffer = added->name;
            saveExternalEditors();
            invalidateLayout();
        }
    }

    std::wstring pickTargetFolder(int index) {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const bool shouldUninitialize = SUCCEEDED(initialized);
        IFileOpenDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))) || !dialog) {
            if (shouldUninitialize) CoUninitialize();
            return {};
        }
        std::wstring result;
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options)))
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(index == 1 ? trW(L"选择移动默认文件夹", L"Choose the default move folder", L"選擇移動預設資料夾") :
            trW(L"选择复制默认文件夹", L"Choose the default copy folder", L"選擇複製預設資料夾"));
        if (SUCCEEDED(dialog->Show(m_hwnd))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                PWSTR rawPath = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)) && rawPath) { result.assign(rawPath); CoTaskMemFree(rawPath); }
                item->Release();
            }
        }
        dialog->Release();
        if (shouldUninitialize) CoUninitialize();
        return result;
    }

    void editTarget(int index, Target how) {
        const auto operation = targetOperation(index);
        if (how == Target::TargetClear) FileTargetConfig::clearActive(GlobalVar::fileTargets, operation);
        else {
            std::wstring selected;
            if (how == Target::TargetPath) {
                const auto entered = TextInputDialog::show(m_hwnd, FileTargetConfig::activeTarget(GlobalVar::fileTargets, operation),
                    index == 1 ? trW(L"移动默认文件夹", L"Default move folder", L"移動預設資料夾") : trW(L"复制默认文件夹", L"Default copy folder", L"複製預設資料夾"),
                    trW(L"完整路径（不存在时自动创建文件夹）：", L"Folder path (created automatically if missing):", L"完整路徑（不存在時自動建立資料夾）："), 32767);
                if (!entered) return;
                selected = RenamePolicy::trim(*entered);
                // 设置的是固定位置，不能把相对路径记成随运行目录变化的目标。
                if (selected.empty()) return;
                const std::filesystem::path path(selected);
                if (!path.is_absolute() || selected.find_first_of(L"\"<>|?*") != std::wstring::npos) {
                    MessageBoxW(m_hwnd, trW(L"请输入有效的完整文件夹路径。", L"Enter a valid absolute folder path.", L"請輸入有效的完整資料夾路徑。"),
                        getUIStringW(14), MB_OK | MB_ICONWARNING);
                    return;
                }
            } else selected = pickTargetFolder(index);
            if (selected.empty()) return;
            FileTargetConfig::addTarget(GlobalVar::fileTargets, selected, operation);
        }
        saveFileTargets();
        isNeedRefreshUI = true;
    }

    // 关联勾选清单每次改动就写回设置结构（旧版只在离开关联页/关窗时写，从外部切页会漏写）。
    void storeCheckedExtensions() {
        std::string list;
        for (const auto& ext : checkedExt) { if (!list.empty()) list += ','; list += ext; }
        const std::size_t capacity = sizeof(GlobalVar::settingParameter.extCheckedListStr);
        memset(GlobalVar::settingParameter.extCheckedListStr, 0, capacity);
        if (!list.empty()) memcpy(GlobalVar::settingParameter.extCheckedListStr, list.data(), std::min(list.size(), capacity - 1));
    }

    void associationButton(int index) {
        if (index == 0) {
            checkedExt.clear();
            for (const auto& ext : jarkUtils::splitString(SettingParameter::defaultExtList, ",")) if (!ext.empty()) checkedExt.insert(ext);
        } else if (index == 1) checkedExt.insert(allSupportExt.begin(), allSupportExt.end());
        else if (index == 2) checkedExt.clear();
        else {
            std::vector<std::wstring> checkedW, uncheckedW;
            for (const auto& ext : allSupportExt) (checkedExt.contains(ext) ? checkedW : uncheckedW).emplace_back(jarkUtils::utf8ToWstring(ext));
            FileAssociationManager manager;
            const auto result = manager.ManageFileAssociations(checkedW, uncheckedW);
            if (!result.associationSucceeded)
                MessageBoxW(m_hwnd, getUIStringW(3), getUIStringW(1), MB_OK | MB_ICONERROR);
            else if (result.defaultSelectionRequired) {
                std::wstring message = trW(
                    L"所选格式已登记到打开方式。\nWindows 10/11 需要您在系统设置中确认默认应用。\n\n现在打开默认应用设置吗？",
                    L"Selected formats are registered in Open with.\nWindows 10/11 requires you to confirm the default app in Settings.\n\nOpen Default apps now?",
                    L"所選格式已登記到開啟方式。\nWindows 10/11 需要您在系統設定中確認預設應用程式。\n\n現在開啟預設應用程式設定嗎？");
                if (result.thumbnailOperationFailed) message += L"\n\n" + std::wstring(getUIStringW(41));
                if (MessageBoxW(m_hwnd, message.c_str(), getUIStringW(1), MB_YESNO | MB_ICONINFORMATION) == IDYES) {
                    const auto opened = reinterpret_cast<INT_PTR>(ShellExecuteW(m_hwnd, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL));
                    if (opened <= 32) MessageBoxW(m_hwnd,
                        trW(L"无法打开系统设置，请手动进入 Windows 设置 → 应用 → 默认应用。",
                            L"Could not open Settings. Open Windows Settings > Apps > Default apps manually.",
                            L"無法開啟系統設定，請手動進入 Windows 設定 → 應用程式 → 預設應用程式。"),
                        getUIStringW(1), MB_OK | MB_ICONWARNING);
                }
            } else MessageBoxW(m_hwnd, result.thumbnailOperationFailed ? getUIStringW(41) :
                trW(L"已取消所选文件类型的登记。", L"Selected file types have been unregistered.", L"已取消所選檔案類型的登記。"),
                getUIStringW(1), MB_OK | (result.thumbnailOperationFailed ? MB_ICONWARNING : MB_ICONINFORMATION));
        }
        storeCheckedExtensions();
        isNeedRefreshUI = true;
    }

    void activate(const Hit& hit) {
        if (editorNameCapture && !(hit.target == Target::EditorName && hit.a == static_cast<int>(*editorNameCapture))) commitEditorName();
        if (hit.target != Target::Search && hit.target != Target::SearchClear && hit.target != Target::Result) setSearchFocus(false);
        if (hit.target != Target::AssocFilter) associationFocused = false;
        if (hit.target != Target::KeyCap) shortcutCapture.reset();
        if (hit.target != Target::Slider) sliderFocused = -1;
        const auto l = currentLayout();
        switch (hit.target) {
        case Target::Search: setSearchFocus(true); break;
        case Target::SearchClear: searchText.clear(); updateSearchResults(); setSearchFocus(true); break;
        // 点左侧分类直接跳到，不做滚动动画（维护者 2026-11-30）：动画期间右侧一路扫过别的分类，看着晃，也慢。
        case Target::Nav: scroll = scrollTarget = SettingsPage::scrollTargetFor(l, static_cast<Section>(hit.a)); break;
        case Target::Result: if (hit.a < static_cast<int>(searchResults.size())) { searchSelection = hit.a; jumpTo(searchResults[hit.a].first); } break;
        case Target::Done: PostMessageW(m_hwnd, WM_CLOSE, 0, 0); break;
        case Target::OptionRow: {
            const int legacy = SettingsPage::OPTION_ROWS[hit.a].legacy;
            applyOption(legacy, optionValue(legacy) ? 0 : 1);
            break;
        }
        case Target::Segment: applyOption(SettingsPage::OPTION_ROWS[hit.a].legacy, hit.b); break;
        case Target::EditorAdd: addEditor(); break;
        case Target::EditorName:
            editorNameCapture = static_cast<std::size_t>(hit.a);
            editorNameBuffer = GlobalVar::externalEditors[hit.a].name;
            break;
        case Target::EditorPath: {
            const std::wstring selected = jarkUtils::SelectExecutable(m_hwnd);
            if (!selected.empty()) { GlobalVar::externalEditors[hit.a].path = selected; saveExternalEditors(); }
            break;
        }
        case Target::EditorRemove:
            GlobalVar::externalEditors.erase(GlobalVar::externalEditors.begin() + hit.a);
            editorNameCapture.reset(); editorNameBuffer.clear();
            saveExternalEditors(); invalidateLayout();
            break;
        case Target::TargetPath: case Target::TargetChoose: case Target::TargetClear: editTarget(hit.a, hit.target); break;
        case Target::AssocFilter: associationFocused = true; break;
        case Target::AssocTag: {
            const auto visible = filteredExtensions();
            if (hit.a < static_cast<int>(visible.size())) {
                const std::string ext(visible[hit.a]);
                if (!checkedExt.insert(ext).second) checkedExt.erase(ext);
                storeCheckedExtensions();
            }
            break;
        }
        case Target::AssocButton: associationButton(hit.a); break;
        case Target::WheelMode: editingReaderWheel = hit.b == 1; break;
        case Target::WheelSegment: {
            const auto action = static_cast<ShortcutConfig::WheelAction>(hit.b);
            if (editingReaderWheel) ShortcutConfig::setReaderWheelAction(GlobalVar::settingParameter.reserve, hit.a, action);
            else ShortcutConfig::setWheelAction(GlobalVar::settingParameter.reserve, hit.a, action);
            break;
        }
        case Target::KeyReset: ShortcutConfig::reset(GlobalVar::settingParameter.reserve, std::size(GlobalVar::settingParameter.reserve)); break;
        case Target::KeyCap: shortcutCapture = shortcutItems[hit.a].action; break;
        case Target::KeyClear: ShortcutConfig::setBinding(GlobalVar::settingParameter.reserve, shortcutItems[hit.a].action, 0); break;
        case Target::AboutButton: jarkUtils::openUrl(hit.a == 0 ? RepositoryLink.data() : upstreamRepository.data()); break;
        case Target::DonateToggle: if (donateCodesAvailable()) donateExpanded = !donateExpanded; break;
        default: break;
        }
        isNeedRefreshUI = true;
    }

    // ---- 窗口消息 ------------------------------------------------------------
    void onPaint(HDC hdc) override {
        std::lock_guard lock(canvasMutex);
        if (!winCanvas.empty()) blitMat(hdc, winCanvas);
    }

    void setSliderFromMouse(int optionIndex) {
        const auto l = currentLayout();
        if (const auto* item = findOption(l, optionIndex)) {
            const auto& row = SettingsPage::OPTION_ROWS[optionIndex];
            applyOption(row.legacy, SettingsPage::sliderLevelAt(SettingsPage::sliderTrack(item->rect), row.options, m_x));
        }
    }

    void onLButtonDown() override {
        const auto hit = hitTest(m_x, m_y);
        pressed = hit;
        if (hit.target == Target::Thumb) {
            const auto l = currentLayout();
            thumbDragging = true; thumbGrab = m_y - SettingsPage::thumbY(l, scrollPx());
            SetCapture(m_hwnd);
        } else if (hit.target == Target::Track) {
            const auto l = currentLayout();
            const int page = SettingsPage::VIEW_HEIGHT - 48;
            scrollTarget = SettingsPage::clampScroll(l, scrollPx() + (m_y < SettingsPage::thumbY(l, scrollPx()) ? -page : page));
        } else if (hit.target == Target::Slider) {
            sliderDragging = hit.a; sliderFocused = hit.a;
            SetCapture(m_hwnd);
            setSliderFromMouse(hit.a);
        }
        isNeedRefreshUI = true;
    }

    void onMouseMove(WPARAM flags) override {
        if (thumbDragging) {
            if (!(flags & MK_LBUTTON)) { endDrags(); return; }
            const auto l = currentLayout();
            scrollTarget = scroll = SettingsPage::scrollForThumb(l, m_y - thumbGrab);
            isNeedRefreshUI = true;
            return;
        }
        if (sliderDragging >= 0) { if (flags & MK_LBUTTON) setSliderFromMouse(sliderDragging); else endDrags(); return; }
        const auto hit = hitTest(m_x, m_y);
        if (!(hit == hover)) { hover = hit; isNeedRefreshUI = true; }
    }

    void endDrags() {
        thumbDragging = false; sliderDragging = -1;
        if (GetCapture() == m_hwnd) ReleaseCapture();
        isNeedRefreshUI = true;
    }

    void onLButtonUp() override {
        if (thumbDragging || sliderDragging >= 0) { endDrags(); pressed = {}; return; }
        const auto hit = hitTest(m_x, m_y);
        const auto down = pressed;
        pressed = {};
        // 和按下时是同一个目标才算一次点击：按住拖到别处松开不触发
        if (hit == down && hit.target != Target::Thumb && hit.target != Target::Track && hit.target != Target::Slider) activate(hit);
        else if (hit.target == Target::None) activate(hit);
        isNeedRefreshUI = true;
    }

    void onMouseLeave() override { hover = {}; isNeedRefreshUI = true; }
    void onCaptureLost() override { thumbDragging = false; sliderDragging = -1; isNeedRefreshUI = true; }
    void onFocusLost() override { endDrags(); }

    void onMouseWheel(int delta) override {
        if (m_x < SettingsPage::SIDEBAR) return;
        const auto l = currentLayout();
        scrollTarget = SettingsPage::clampScroll(l, static_cast<int>(std::lround(scrollTarget)) - delta * SettingsPage::WHEEL_STEP / WHEEL_DELTA);
        if (delta != 0 && std::abs(delta) < WHEEL_DELTA) scrollTarget = SettingsPage::clampScroll(l, static_cast<int>(std::lround(scrollTarget)) - (delta > 0 ? 1 : -1));
        sliderFocused = -1;
        // 鼠标没动、内容在底下滚走了，悬停目标也要跟着换
        hover = hitTest(m_x, m_y);
        isNeedRefreshUI = true;
    }

    void recordShortcut(WPARAM key) {
        if (ShortcutConfig::isModifierKey(static_cast<uint32_t>(key))) { isNeedRefreshUI = true; return; }
        uint32_t modifiers = 0;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) modifiers |= ShortcutConfig::MODIFIER_CONTROL;
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) modifiers |= ShortcutConfig::MODIFIER_SHIFT;
        if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= ShortcutConfig::MODIFIER_ALT;
        if (ContextMenuPolicy::isFixedMenuKey(static_cast<uint32_t>(key), (modifiers & ShortcutConfig::MODIFIER_CONTROL) != 0,
            (modifiers & ShortcutConfig::MODIFIER_SHIFT) != 0, (modifiers & ShortcutConfig::MODIFIER_ALT) != 0)) {
            MessageBoxW(m_hwnd, trW(L"Shift + F10 是固定菜单快捷键，请选择其他组合。", L"Shift + F10 opens the menu. Choose another shortcut.",
                L"Shift + F10 是固定選單快速鍵，請選擇其他組合。"), getUIStringW(39), MB_OK | MB_ICONINFORMATION);
            return;
        }
        // Esc 和退格也要能录：「关闭图片」的默认键就是 Esc。取消录制是点别处，清空是点 ×。
        ShortcutConfig::setBinding(GlobalVar::settingParameter.reserve, *shortcutCapture,
            ShortcutConfig::binding(static_cast<uint16_t>(key), modifiers));
        shortcutCapture.reset();
        isNeedRefreshUI = true;
    }

    void onKeyDown(WPARAM key) override {
        if (shortcutCapture) { recordShortcut(key); return; }
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && key == 'F') { setSearchFocus(true); return; }
        if (sliderFocused >= 0) {
            const auto& row = SettingsPage::OPTION_ROWS[sliderFocused];
            int level = optionValue(row.legacy);
            if (key == VK_LEFT || key == VK_DOWN) --level;
            else if (key == VK_RIGHT || key == VK_UP) ++level;
            else if (key == VK_HOME) level = 0;
            else if (key == VK_END) level = row.options - 1;
            else { sliderFocused = -1; isNeedRefreshUI = true; }
            if (sliderFocused >= 0) { applyOption(row.legacy, std::clamp(level, 0, row.options - 1)); return; }
        }
        if (editorNameCapture) {
            if (key == VK_ESCAPE) { editorNameCapture.reset(); editorNameBuffer.clear(); isNeedRefreshUI = true; return; }
            if (key == VK_RETURN) { commitEditorName(); return; }
            return;
        }
        if (searchFocused) {
            const int n = static_cast<int>(searchResults.size());
            if (key == VK_ESCAPE) {
                if (!searchText.empty()) { searchText.clear(); updateSearchResults(); }
                else setSearchFocus(false);
                isNeedRefreshUI = true; return;
            }
            if (key == VK_DOWN && n) { searchSelection = (searchSelection + 1) % n; isNeedRefreshUI = true; return; }
            if (key == VK_UP && n) { searchSelection = (searchSelection + n - 1) % n; isNeedRefreshUI = true; return; }
            if (key == VK_RETURN && n) { jumpTo(searchResults[searchSelection].first); return; }
            return;
        }
        if (associationFocused) {
            if (key == VK_ESCAPE || key == VK_RETURN) { associationFocused = false; isNeedRefreshUI = true; }
            return;
        }
        const auto l = currentLayout();
        const int current = static_cast<int>(std::lround(scrollTarget));
        switch (key) {
        case VK_ESCAPE: lastCloseReason = 1; PostMessageW(m_hwnd, WM_CLOSE, 0, 0); return;
        case VK_PRIOR: scrollTarget = SettingsPage::clampScroll(l, current - (SettingsPage::VIEW_HEIGHT - 48)); break;
        case VK_NEXT: scrollTarget = SettingsPage::clampScroll(l, current + (SettingsPage::VIEW_HEIGHT - 48)); break;
        case VK_HOME: scrollTarget = 0; break;
        case VK_END: scrollTarget = SettingsPage::maxScroll(l); break;
        case VK_UP: scrollTarget = SettingsPage::clampScroll(l, current - SettingsPage::WHEEL_STEP); break;
        case VK_DOWN: scrollTarget = SettingsPage::clampScroll(l, current + SettingsPage::WHEEL_STEP); break;
        case VK_TAB: {
            const int next = (static_cast<int>(SettingsPage::activeSection(l, scrollPx())) + ((GetKeyState(VK_SHIFT) & 0x8000) ? SettingsPage::SECTION_COUNT - 1 : 1)) % SettingsPage::SECTION_COUNT;
            scroll = scrollTarget = SettingsPage::scrollTargetFor(l, static_cast<Section>(next)); // 与点分类一致：直接跳
            break;
        }
        default: return;
        }
        isNeedRefreshUI = true;
    }

    bool onSysKeyDown(WPARAM key) override {
        // Alt 组合键走 WM_SYSKEYDOWN：只在录制时收下，Alt+F4 始终交还系统。
        if (!shortcutCapture) return false;
        if (key == VK_F4 && (GetKeyState(VK_MENU) & 0x8000) != 0) return false;
        onKeyDown(key);
        return true;
    }

    void onChar(WPARAM character) override {
        if (editorNameCapture) {
            if (character == 8) { if (!editorNameBuffer.empty()) editorNameBuffer.pop_back(); }
            else if (character >= 32 && editorNameBuffer.size() < 80) editorNameBuffer.push_back(static_cast<wchar_t>(character));
            else return;
            isNeedRefreshUI = true; return;
        }
        if (searchFocused) {
            if (character == 8) {
                // 按 UTF-8 字符删，不是按字节删
                while (!searchText.empty() && (static_cast<unsigned char>(searchText.back()) & 0xC0) == 0x80) searchText.pop_back();
                if (!searchText.empty()) searchText.pop_back();
            } else if (character >= 32 && character != 127 && searchText.size() < 64) {
                searchText += jarkUtils::wstringToUtf8(std::wstring(1, static_cast<wchar_t>(character)));
            } else return;
            searchSelection = 0;
            updateSearchResults();
            isNeedRefreshUI = true; return;
        }
        if (associationFocused) {
            if (character == 8) { if (!associationFilter.empty()) associationFilter.pop_back(); }
            else if (character < 128 && (std::isalnum(static_cast<unsigned char>(character)) || character == '.'))
                associationFilter.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
            else return;
            invalidateLayout();
            isNeedRefreshUI = true;
        }
    }

    void onRButtonUp() override {
        if (GlobalVar::settingParameter.rightClickAction == 1) { lastCloseReason = 2; PostMessageW(m_hwnd, WM_CLOSE, 0, 0); }
    }

    // 只做标记：真正的重建在绘制线程（ensureCanvas）里做。
    void rebuildCanvasForDpi() {
        canvasDirty = true;
        invalidateLayout();
        isNeedRefreshUI = true;
    }
    void ensureCanvas() {
        const int w = S(SettingsPage::WIDTH), h = S(SettingsPage::HEIGHT);
        if (!canvasDirty && winCanvas.cols == w && winCanvas.rows == h) return;
        winCanvas = cv::Mat(h, w, CV_8UC4, jarkUtils::to_cv_scalar(theme().page));
        iconCache.clear();
        canvasDirty = false;
    }
    void onDpiChanged() override { endDrags(); rebuildCanvasForDpi(); }

public:
    // 窗口测试定位控件（docs/设置界面重构设计.md 第 6 节）：wParam 低 16 位 = 目标种类，高 16 位 = 序号，
    // lParam = 选项。先把目标滚到可见，返回其中心的客户区物理坐标 MAKELONG(x, y)；找不到返回 -1，
    // 开关类已经是要的值时返回 -2（测试据此不点）。
    static constexpr UINT WM_SETTINGS_LOCATE = WM_APP + 0x51;
    enum class LocateKind : int {
        LegacyRadio = 1, LegacyCheckbox = 2, Nav = 3, KeyCap = 4, KeyClear = 5, WheelSegment = 6, WheelMode = 7, KeyReset = 8,
        TargetPath = 9, TargetChoose = 10, TargetClear = 11, AssocButton = 12, AssocTag = 13, AssocFilter = 14,
        EditorAdd = 15, EditorName = 16, EditorPath = 17, EditorRemove = 18, AboutButton = 19, DonateToggle = 20,
        Search = 21, Done = 22,
    };
private:
    LRESULT locate(int kind, int index, int option) {
        Hit hit{};
        switch (static_cast<LocateKind>(kind)) {
        case LocateKind::LegacyRadio: case LocateKind::LegacyCheckbox: {
            int legacy = kind == static_cast<int>(LocateKind::LegacyRadio) ? index : SettingsPage::CHECKBOX + index;
            // 旧复选框 4（优先 1:1）已并入「默认缩放规则」：勾上 = 实际大小，取消 = 图片适应窗口。
            if (legacy == SettingsPage::CHECKBOX + 4) { legacy = 13; option = option ? 1 : 0; }
            const int row = SettingsPage::optionRowIndex(legacy);
            if (row < 0) return -1;
            const auto& def = SettingsPage::OPTION_ROWS[row];
            if (def.kind == SettingsPage::Kind::Toggle) {
                if ((optionValue(legacy) != 0) == (option != 0)) return -2;
                hit = { Target::OptionRow, row };
            } else hit = { def.kind == SettingsPage::Kind::Slider ? Target::Slider : Target::Segment, row, option };
            break;
        }
        case LocateKind::Nav: hit = { Target::Nav, index }; break;
        case LocateKind::KeyCap: hit = { Target::KeyCap, index }; break;
        case LocateKind::KeyClear: hit = { Target::KeyClear, index }; break;
        case LocateKind::WheelSegment: hit = { Target::WheelSegment, index, option }; break;
        case LocateKind::WheelMode: hit = { Target::WheelMode, 0, index }; break;
        case LocateKind::KeyReset: hit = { Target::KeyReset }; break;
        case LocateKind::TargetPath: hit = { Target::TargetPath, index }; break;
        case LocateKind::TargetChoose: hit = { Target::TargetChoose, index }; break;
        case LocateKind::TargetClear: hit = { Target::TargetClear, index }; break;
        case LocateKind::AssocButton: hit = { Target::AssocButton, index }; break;
        case LocateKind::AssocTag: hit = { Target::AssocTag, index }; break;
        case LocateKind::AssocFilter: hit = { Target::AssocFilter }; break;
        case LocateKind::EditorAdd: hit = { Target::EditorAdd }; break;
        case LocateKind::EditorName: hit = { Target::EditorName, index }; break;
        case LocateKind::EditorPath: hit = { Target::EditorPath, index }; break;
        case LocateKind::EditorRemove: hit = { Target::EditorRemove, index }; break;
        case LocateKind::AboutButton: hit = { Target::AboutButton, index }; break;
        case LocateKind::DonateToggle: hit = { Target::DonateToggle }; break;
        case LocateKind::Search: hit = { Target::Search }; break;
        case LocateKind::Done: hit = { Target::Done }; break;
        default: return -1;
        }
        applyPendingEntry(currentLayout());
        const auto rect = targetRect(hit);
        if (!rect) return -1;
        Page r = *rect;
        const bool fixed = hit.target == Target::Search || hit.target == Target::Nav || hit.target == Target::Done;
        if (!fixed) {
            const auto l = currentLayout();
            const int target = SettingsPage::scrollToReveal(l, scrollPx(), r);
            scroll = scrollTarget = target;
            r.y -= target;
        }
        isNeedRefreshUI = true;
        return MAKELONG(S(r.centerX()), S(r.centerY()));
    }

    LRESULT onCustomMessage(UINT message, WPARAM wParam, LPARAM lParam) override {
        if (message == WM_SETTINGS_LOCATE)
            return locate(static_cast<int>(LOWORD(wParam)), static_cast<int>(HIWORD(wParam)), static_cast<int>(lParam));
        return MatWindow::onCustomMessage(message, wParam, lParam);
    }

    void Init(int tabIdx = 0) {
        curTabIdx = std::clamp(tabIdx, 0, 3);
        appliedEntry = -1;
        if (allSupportExt.empty()) {
            std::set<wstring> allW;
            allW.insert(ImageDatabase::supportExt.begin(), ImageDatabase::supportExt.end());
            allW.insert(ImageDatabase::supportRaw.begin(), ImageDatabase::supportRaw.end());
            for (const auto& ext : allW) allSupportExt.emplace_back(jarkUtils::wstringToUtf8(ext));
        }
        checkedExt.clear();
        for (const auto& ext : jarkUtils::splitString(GlobalVar::settingParameter.extCheckedListStr, ",")) if (!ext.empty()) checkedExt.insert(ext);
        winCanvas = cv::Mat(SettingsPage::HEIGHT, SettingsPage::WIDTH, CV_8UC4, jarkUtils::to_cv_scalar(theme().page));
        rebuildSearch();
    }

    void windowsMainLoop(HWND placementWindow) {
        lastCloseReason = 0;
        if (!createWindow(SettingsPage::WIDTH, SettingsPage::HEIGHT, windowsClassName, getUIStringW(39), placementWindow)) {
            ++createFailures;
            lastCreateError = GetLastError();
            return;
        }
        hwnd = m_hwnd;
        const auto shownAt = std::chrono::steady_clock::now();
        rebuildCanvasForDpi();
        runMessageLoop();
        lastLifetimeMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - shownAt).count());
        if (editorNameCapture) commitEditorName();
        storeCheckedExtensions();
    }

    static void persistSettings() {
        if (GlobalVar::settingPath.empty()) return;
        memcpy(GlobalVar::settingParameter.header, GlobalVar::settingHeader.data(), GlobalVar::settingHeader.length());
        // 只改前 4096 字节，不能用 wb 截断：复制/移动目标、外部编辑器和旋转记录都在同一文件的文本尾部。
        FILE* file = _wfopen(GlobalVar::settingPath.c_str(), L"r+b");
        if (!file) file = _wfopen(GlobalVar::settingPath.c_str(), L"w+b");
        if (file) { fwrite(&GlobalVar::settingParameter, 1, sizeof(SettingParameter), file); fclose(file); }
        ExternalEditorConfig::save(GlobalVar::externalEditorsPath, GlobalVar::externalEditors);
    }

    struct Offscreen {};
    explicit Setting(Offscreen) { Init(0); }

public:
    // 离屏自检：用生产绘制入口按 DPI × 主题 × 语言 × 每个分类渲染，核对骨架像素并存 PNG 供目视检查。
    // 不建窗口、不读写用户配置。
    static bool layoutSelfTest(const std::filesystem::path& output) {
        std::filesystem::create_directories(output);
        std::ofstream report(output / L"result.txt");
        int passed = 0, failed = 0;
        const auto saved = GlobalVar::settingParameter;
        const bool savedDark = GlobalVar::isCurrentUIDarkMode;
        const int savedTab = curTabIdx;
        auto check = [&](bool okay, const std::string& label) { (okay ? passed : failed)++; report << (okay ? "PASS " : "FAIL ") << label << '\n'; };
        try {
            Setting panel{ Offscreen{} };
            for (int dpi : { 96, 144, 192, 288 }) for (bool dark : { false, true }) for (int language = 0; language < 3; ++language) {
                GlobalVar::isCurrentUIDarkMode = dark;
                GlobalVar::settingParameter.UI_LANG = language;
                panel.m_dpi = dpi;
                panel.rebuildCanvasForDpi();
                panel.rebuildSearch();
                for (int s = 0; s < SettingsPage::SECTION_COUNT; ++s) {
                    const auto l = panel.currentLayout();
                    panel.appliedEntry = curTabIdx;
                    panel.scroll = panel.scrollTarget = SettingsPage::scrollTargetFor(l, static_cast<Section>(s));
                    panel.drawingUI();
                    const auto& colors = panel.theme();
                    auto pixel = [&](int x, int y) { return panel.winCanvas.ptr<uint32_t>(panel.S(y))[panel.S(x)]; };
                    bool okay = panel.winCanvas.cols == panel.S(SettingsPage::WIDTH) && panel.winCanvas.rows == panel.S(SettingsPage::HEIGHT);
                    okay &= pixel(4, SettingsPage::HEIGHT - 4) == colors.sidebar;
                    okay &= pixel(SettingsPage::SIDEBAR + 4, SettingsPage::HEIGHT - 4) == colors.page;
                    okay &= static_cast<int>(SettingsPage::activeSection(l, panel.scrollPx())) == s || SettingsPage::scrollTargetFor(l, static_cast<Section>(s)) == SettingsPage::maxScroll(l);
                    const auto label = std::format("dpi{}-dark{}-lang{}-section{}", dpi, dark, language, s);
                    check(okay, label);
                    if (dpi == 144 && language != 2)
                        check(cv::imwrite((output / (label + ".png")).string(), panel.winCanvas), "保存生产绘制 " + label);
                }
                // 搜索：三种语言的标签都能搜到
                panel.searchText = language == 1 ? "theme" : "主题";
                panel.updateSearchResults();
                check(!panel.searchResults.empty(), std::format("search-dpi{}-dark{}-lang{}", dpi, dark, language));
                if (dpi == 144 && language == 0) {
                    panel.drawingUI();
                    check(cv::imwrite((output / std::format("search-dark{}.png", dark)).string(), panel.winCanvas), "保存搜索截图");
                }
                panel.searchText.clear();
                panel.updateSearchResults();
            }
        } catch (const std::exception& error) { check(false, error.what()); }
        GlobalVar::settingParameter = saved;
        GlobalVar::isCurrentUIDarkMode = savedDark;
        curTabIdx = savedTab;
        report << "SUMMARY " << passed << " passed, " << failed << " failed\n";
        return failed == 0;
    }

    static inline volatile bool isWorking = false;
    static inline volatile HWND hwnd = nullptr;
    // 外部入口：0 常规 / 1 文件关联 / 2 快捷键 / 3 关于（main.cpp 的 F1/F3/F4、菜单、工具栏写它）
    static inline volatile int curTabIdx = 0;

    explicit Setting(int tabIdx = 0, HWND placementWindow = nullptr) {
        requestExitFlag = false;
        isWorking = true;
        Init(tabIdx);
        windowsMainLoop(placementWindow);
        persistSettings();
        requestExitFlag = false;
        isWorking = false;
        hwnd = nullptr;
    }

    static void requestExit() {
        if (hwnd) { lastCloseReason = 3; PostMessageW(hwnd, WM_CLOSE, 0, 0); }
    }

    // 「设置窗口未打开」诊断（窗口测试超时读探针）：建窗失败次数、错误码、上个窗口存活时长、关闭原因。
    static inline std::atomic<int> createFailures{0};
    static inline std::atomic<unsigned long> lastCreateError{0};
    static inline std::atomic<int> lastLifetimeMs{-1};
    static inline std::atomic<int> lastCloseReason{0};
};
