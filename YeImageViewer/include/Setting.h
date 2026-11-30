#pragma once

#include "BuildInfo.h"
#include "FileAssociationManager.h"
#include "MatWindow.h"
#include "SettingCommand.h"
#include "SettingLayout.h"
#include "SettingScrollbar.h"
#include "TextDrawer.h"
#include "TextInputDialog.h"
#include "RenamePolicy.h"

#include <array>
#include <cctype>
#include <optional>

// TODO: 为 YeImageViewer 增加独立的更新检查。

extern std::wstring_view appVersion;
extern std::wstring_view RepositoryLink;

struct generalTabCheckBox {
    cv::Rect rect{};
    int stringID = 0;
    bool* valuePtr = nullptr;
};

struct generalTabRadio {
    cv::Rect rect{};
    std::vector<int> stringIDs;
    uint32_t* valuePtr = nullptr;
    int sliderLevels = 0;
};

class Setting : public MatWindow {
private:
    static constexpr int winWidth = SettingLayout::CANVAS_WIDTH;
    static constexpr int winHeight = SettingLayout::CANVAS_HEIGHT;
    static constexpr int tabHeight = SettingLayout::TAB_HEIGHT;
    static constexpr int tabWidth = SettingLayout::TAB_WIDTH;
    static inline const wchar_t* windowsClassName = L"YeImageViewerSettingWnd";
    static inline constexpr std::wstring_view upstreamRepository =
        L"https://github.com/jark006/JarkViewer";

    static inline std::vector<string> allSupportExt;
    static inline std::set<string> checkedExt;
    static inline std::vector<generalTabCheckBox> generalTabCheckBoxList;
    static inline std::vector<generalTabRadio> generalTabRadioList;

    TextDrawer textDrawer;
    cv::Mat winCanvas;
    std::array<int, 4> scrollOffsets{};
    SettingScrollbar::Gesture scrollGesture;
    bool scrollHovered = false;
    SettingPalette::Colors theme() const { return SettingPalette::get(GlobalVar::isCurrentUIDarkMode); }
    std::string associationFilter;
    bool associationSearchActive = false;
    std::optional<ShortcutConfig::Action> shortcutCapture;
    std::optional<std::size_t> editorNameCapture;
    std::wstring editorNameBuffer;
    int activeSlider = -1, focusedSlider = -1;

    uint32_t primaryText() const {
        return theme().FG_DEEP;
    }

    uint32_t secondaryText() const {
        return theme().FG;
    }

    // 赞赏入口那行的两段颜色（取值和理由都在 SettingLayout.h）
    static uint32_t donateHeartColor() {
        return GlobalVar::isCurrentUIDarkMode ?
            SettingLayout::ABOUT_DONATE_HEART_DARK : SettingLayout::ABOUT_DONATE_HEART_LIGHT;
    }

    static uint32_t donateWordsColor() {
        return GlobalVar::isCurrentUIDarkMode ?
            SettingLayout::ABOUT_DONATE_WORDS_DARK : SettingLayout::ABOUT_DONATE_WORDS_LIGHT;
    }

    // 对比度测试和实际绘制共用同一套设置页卡片底色。
    static_assert(SettingLayout::ABOUT_CARD_BACKGROUND_DARK == SettingPalette::Dark.BG);
    static_assert(SettingLayout::ABOUT_CARD_BACKGROUND_LIGHT == SettingPalette::Light.BG);

    static cv::Rect toCvRect(const SettingLayout::Rect& rect) {
        return { rect.x, rect.y, rect.width, rect.height };
    }

    // 画布按物理像素绘制、文字直接渲染在目标分辨率上，逻辑坐标一律乘以 DPI 比例。
    // 命中判定仍在逻辑坐标系里做——MatWindow 已把鼠标坐标换算回逻辑，SettingCommand
    // 也是按逻辑常量匹配——所以缓存在控件列表里的 rect 保持逻辑值不动，只有绘制这一
    // 侧缩放。
    int S(int value) const {
        return MulDiv(value, m_dpi, USER_DEFAULT_SCREEN_DPI);
    }

    cv::Rect scaleRect(const cv::Rect& rect) const {
        return { S(rect.x), S(rect.y), S(rect.width), S(rect.height) };
    }

    cv::Rect toCanvasRect(const SettingLayout::Rect& rect) const {
        return scaleRect(toCvRect(rect));
    }

    // 字号取系统界面字体的像素高度，和窗口标题栏用的是同一套度量。按逻辑 FONT_SIZE
    // 乘 DPI 会得到比标题还大一圈的字，观感不对。
    int uiFontPixelSize() const {
        NONCLIENTMETRICSW metrics{ sizeof(NONCLIENTMETRICSW) };
        if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics),
            &metrics, 0, static_cast<UINT>(m_dpi)) && metrics.lfMessageFont.lfHeight != 0) {
            return std::abs(static_cast<int>(metrics.lfMessageFont.lfHeight));
        }
        return S(12);
    }

    static void fillRoundedRect(cv::Mat& canvas, const cv::Rect& rect,
        uint32_t color, int radius = 10) {
        const cv::Scalar scalar = jarkUtils::to_cv_scalar(color);
        radius = std::clamp(radius, 0, std::min(rect.width, rect.height) / 2);
        if (radius == 0) {
            cv::rectangle(canvas, rect, scalar, -1);
            return;
        }
        cv::rectangle(canvas,
            { rect.x + radius, rect.y, rect.width - radius * 2, rect.height }, scalar, -1);
        cv::rectangle(canvas,
            { rect.x, rect.y + radius, rect.width, rect.height - radius * 2 }, scalar, -1);
        cv::circle(canvas, { rect.x + radius, rect.y + radius }, radius, scalar, -1);
        cv::circle(canvas, { rect.x + rect.width - radius - 1, rect.y + radius }, radius, scalar, -1);
        cv::circle(canvas, { rect.x + radius, rect.y + rect.height - radius - 1 }, radius, scalar, -1);
        cv::circle(canvas,
            { rect.x + rect.width - radius - 1, rect.y + rect.height - radius - 1 }, radius, scalar, -1);
    }

    // 以下绘制函数接收的都是已经缩放好的画布坐标，内部的字面量偏移再各自缩放。
    void drawCard(cv::Mat& canvas, const cv::Rect& rect) {
        fillRoundedRect(canvas, rect, theme().BG, S(10));
        cv::rectangle(canvas, rect, jarkUtils::to_cv_scalar(theme().BG_TAG),
            std::max(1, S(1)));
    }

    void drawSectionTitle(cv::Mat& canvas, const cv::Rect& card, const char* title) {
        textDrawer.putAlignLeft(canvas,
            { card.x + S(18), card.y + S(10), S(180), S(28) }, title,
            theme().accentText);
        cv::line(canvas, { card.x + S(150), card.y + S(25) },
            { card.x + card.width - S(18), card.y + S(25) },
            jarkUtils::to_cv_scalar(theme().BG_TAG), std::max(1, S(1)));
    }

    void Init(int tabIdx = 0) {
        textDrawer.setSize(uiFontPixelSize());
        winCanvas = cv::Mat(winHeight, winWidth, CV_8UC4,
            jarkUtils::to_cv_scalar(theme().BG_DEEP));
        curTabIdx = std::clamp(tabIdx, 0, 3);

        if (generalTabCheckBoxList.empty()) {
            generalTabCheckBoxList = {
                { toCvRect(SettingLayout::GENERAL_CHECK_BOXES[0]), 12, &GlobalVar::settingParameter.isAllowRotateAnimation },
                { toCvRect(SettingLayout::GENERAL_CHECK_BOXES[1]), 13, &GlobalVar::settingParameter.isAllowZoomAnimation },
                { toCvRect(SettingLayout::GENERAL_CHECK_BOXES[2]), 14, &GlobalVar::settingParameter.isNoteBeforeDelete },
                { toCvRect(SettingLayout::GENERAL_CHECK_BOXES[3]), 15, &GlobalVar::settingParameter.enableColorManagement },
                { toCvRect(SettingLayout::GENERAL_CHECK_BOXES[4]), 54, &GlobalVar::settingParameter.isOneToOnePreferred },
                // 原来这里还有一个「Esc关闭图片」开关，已挪到快捷键页的「关闭图片」动作
                { toCvRect(SettingLayout::GENERAL_CHECK_BOXES[5]), 56, &GlobalVar::settingParameter.rememberLastMonitor },
            };
            generalTabRadioList = {
                { toCvRect(SettingLayout::GENERAL_RADIOS[0]), {20, 21, 22, 23}, &GlobalVar::settingParameter.switchImageAnimationMode },
                { toCvRect(SettingLayout::GENERAL_RADIOS[1]), {24, 25, 26, 27}, &GlobalVar::settingParameter.UI_Mode },
                { toCvRect(SettingLayout::GENERAL_RADIOS[2]), {28, 30, 31, 86}, &GlobalVar::settingParameter.UI_LANG },
                { toCvRect(SettingLayout::GENERAL_RADIOS[3]), {36, 37, 38}, &GlobalVar::settingParameter.rightClickAction },
                // 这四组存在 reserve 里（设置结构固定 4096 字节，加不了新成员），
                // 正好都是 uint32_t，可以直接交给单选组按值编辑。
                { toCvRect(SettingLayout::GENERAL_RADIOS[4]), {87, 60, 59},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::WINDOW] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[5]), {61, 62, 63, 64, 84},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::DOUBLE_CLICK_INDEX] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[6]), {65, 66, 67},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::EDGE_ARROWS_INDEX] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[7]), {68, 69, 70},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::DRAG_MOVES_WINDOW_INDEX] },
                // 借鉴 QuickView 的信息面板：直方图开关 + 背景透明度四档
                { toCvRect(SettingLayout::GENERAL_RADIOS[8]), {73, 66, 67},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::INFO_HISTOGRAM_INDEX] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[9]), {74, 75, 76, 77, 78},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::INFO_PANEL_OPACITY_INDEX] },
                // 实况照片打开时自动播放那一遍是否出声；悬停「实况」标记的主动播放总是出声
                { toCvRect(SettingLayout::GENERAL_RADIOS[10]), {79, 80, 81},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::LIVE_PHOTO_SOUND_INDEX] },
                // 全屏和沉浸预览没有标题栏，那一行信息改在画面左上角显示
                { toCvRect(SettingLayout::GENERAL_RADIOS[11]), {85, 66, 67},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::FULLSCREEN_INFO_INDEX] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[12]), {88, 89, 58, 119},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::SHAPE] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[13]), {90, 83, 91, 92},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::SCALE] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[14]), {93, 94, 95},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::LOCK] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[15]), {96, 94, 95},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::UPSCALE] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[16]), {97, 94, 95},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::LOOP] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[17]), {98, 99, 100, 101},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::QUALITY] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[18]), {102, 66, 103, 104},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::FRAMES] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[19]), {105, 94, 95},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::READING] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[20]), {106, 107, 108},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::AXIS] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[21]), {109, 110, 111},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::DOUBLE_PAGE] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[22]), {112, 113, 83},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::LONG_IMAGE] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[23]), {114, 94, 95},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::CENTER_LONG] },
                // 原来这里有「智能加速灵敏度」「拖拽惯性滑动」「惯性滑动灵敏度」三行。
                // v1.39.1 起拖动全自动（按图片超出窗口的倍数加速、甩一下才有惯性），不再需要配置。
                { toCvRect(SettingLayout::GENERAL_RADIOS[24]), {132,94,133,134},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::RIGHT_DRAG_INDEX] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[25]), {135},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::RIGHT_DRAG_SENSITIVITY],20 },
                { toCvRect(SettingLayout::GENERAL_RADIOS[26]), {136,94,95},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::TRANSFORM_SAVE_HINT] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[27]), {137,138,139},
                    &GlobalVar::settingParameter.reserve[ViewerOptions::INFO_TEXT_ONLY] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[28]), {140,141,83},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::FIT_ON_EXPAND] },
                { toCvRect(SettingLayout::GENERAL_RADIOS[29]), {142,143,144,145},
                    &GlobalVar::settingParameter.reserve[ViewingOptions::TRANSFORM_MEMORY] },
            };
        }

        if (allSupportExt.empty()) {
            std::set<wstring> allSupportExtW;
            allSupportExtW.insert(ImageDatabase::supportExt.begin(), ImageDatabase::supportExt.end());
            allSupportExtW.insert(ImageDatabase::supportRaw.begin(), ImageDatabase::supportRaw.end());
            for (const auto& ext : allSupportExtW)
                allSupportExt.emplace_back(jarkUtils::wstringToUtf8(ext));
        }

        const auto checkedExtVec = jarkUtils::splitString(
            GlobalVar::settingParameter.extCheckedListStr, ",");
        checkedExt.clear();
        for (const auto& ext : checkedExtVec) {
            if (!ext.empty())
                checkedExt.insert(ext);
        }
    }

    std::vector<std::string_view> filteredExtensions() const {
        std::vector<std::string_view> result;
        for (const auto& ext : allSupportExt) {
            if (associationFilter.empty() || ext.find(associationFilter) != string::npos)
                result.emplace_back(ext);
        }
        return result;
    }

    int associationGridRows() const {
        const int count = static_cast<int>(filteredExtensions().size());
        return std::max(1, (count + SettingLayout::ASSOCIATION_GRID_COLUMNS - 1) /
            SettingLayout::ASSOCIATION_GRID_COLUMNS);
    }

    int associationDescriptionY() const {
        return SettingLayout::ASSOCIATION_GRID_Y + associationGridRows() *
            (SettingLayout::ASSOCIATION_TAG_HEIGHT + SettingLayout::ASSOCIATION_TAG_GAP_Y) + 12;
    }

    int associationButtonsY() const {
        return associationDescriptionY() + 76;
    }

    int associationContentHeight() const {
        return associationButtonsY() + SettingLayout::ASSOCIATION_BUTTON_HEIGHT + 20;
    }

    int contentHeightForTab(int tab) const {
        switch (tab) {
        case 0: return SettingLayout::generalContentHeight(
            static_cast<int>(GlobalVar::externalEditors.size()));
        case 1: return associationContentHeight();
        case 2: return SettingLayout::SHORTCUT_CONTENT_HEIGHT;
        default: return SettingLayout::ABOUT_CONTENT_HEIGHT;
        }
    }

    std::array<cv::Rect, 4> associationButtonRects() const {
        std::array<cv::Rect, 4> result{};
        for (int i = 0; i < 4; ++i)
            result[i] = toCvRect(SettingLayout::associationButtonRect(i, associationButtonsY()));
        return result;
    }

    void drawToggle(cv::Mat& canvas, const generalTabCheckBox& toggle) {
        const cv::Rect box = scaleRect(toggle.rect);
        const cv::Rect track{ box.x, box.y + S(6), S(40), S(20) };
        fillRoundedRect(canvas, track,
            *toggle.valuePtr ? theme().CHECK : theme().BG_TAG,
            S(10));
        const int knobX = *toggle.valuePtr ? track.x + S(22) : track.x + S(2);
        cv::circle(canvas, { knobX + S(8), track.y + S(10) }, S(8),
            jarkUtils::to_cv_scalar(*toggle.valuePtr ? 0xFFFFFFFFu : theme().FG), -1);
        textDrawer.putAlignLeft(canvas,
            { box.x + S(52), box.y, box.width - S(52), box.height },
            getUIString(toggle.stringID),
            *toggle.valuePtr ? primaryText() : secondaryText());
    }

    void drawSegment(cv::Mat& canvas, const generalTabRadio& radio) {
        if (radio.sliderLevels) {
            const auto logicalRow = SettingLayout::Rect{radio.rect.x, radio.rect.y, radio.rect.width, radio.rect.height};
            const auto track = scaleRect(toCvRect(SensitivitySliderLayout::track(logicalRow)));
            const auto row = scaleRect(radio.rect);
            const int level = std::min<int>(*radio.valuePtr, radio.sliderLevels - 1);
            const int knobX = S(SensitivitySliderLayout::position(logicalRow, level));
            textDrawer.putAlignLeft(canvas, {row.x, row.y, S(128), row.height},
                getUIString(radio.stringIDs.front()), secondaryText());
            fillRoundedRect(canvas, track, theme().BG_TAG, S(2));
            fillRoundedRect(canvas, {track.x, track.y, std::max(1, knobX - track.x), track.height},
                theme().CHECK, S(2));
            cv::circle(canvas, {knobX, track.y + track.height / 2}, S(7),
                jarkUtils::to_cv_scalar(theme().CHECK), -1);
            textDrawer.putAlignCenter(canvas, {row.x + row.width - S(68), row.y, S(68), row.height},
                std::format("{} / {}", level + 1, radio.sliderLevels).c_str(), primaryText());
            return;
        }
        const int selected = std::min<int>(*radio.valuePtr,
            static_cast<int>(radio.stringIDs.size()) - 2);
        const cv::Rect row = scaleRect(radio.rect);
        const int labelWidth = S(138);
        const cv::Rect segments{ row.x + labelWidth, row.y + S(5),
            row.width - labelWidth, row.height - S(10) };
        textDrawer.putAlignLeft(canvas,
            { row.x, row.y, labelWidth - S(10), row.height },
            getUIString(radio.stringIDs.front()), secondaryText());
        fillRoundedRect(canvas, segments, theme().BG_DEEP, S(7));
        cv::rectangle(canvas, segments,
            jarkUtils::to_cv_scalar(theme().BG_TAG), std::max(1, S(1)));
        const int optionCount = static_cast<int>(radio.stringIDs.size()) - 1;
        const int itemWidth = segments.width / optionCount;
        const cv::Rect selectedRect{ segments.x + selected * itemWidth + S(2),
            segments.y + S(2), itemWidth - S(4), segments.height - S(4) };
        fillRoundedRect(canvas, selectedRect, theme().CHECK, S(5));
        for (int index = 0; index < optionCount; ++index) {
            textDrawer.putAlignCenter(canvas,
                { segments.x + index * itemWidth, segments.y, itemWidth, segments.height },
                getUIString(radio.stringIDs[index + 1]),
                index == selected ? 0xFFFFFFFFu : primaryText());
        }
    }

    void refreshGeneralTab(cv::Mat& page) {
        const bool chinese = isChineseUI();
        drawCard(page, toCanvasRect(SettingLayout::GENERAL_BEHAVIOR_CARD));
        drawSectionTitle(page, toCanvasRect(SettingLayout::GENERAL_BEHAVIOR_CARD),
            tr("行为", "BEHAVIOR", "行為"));
        for (const auto& item : generalTabCheckBoxList)
            drawToggle(page, item);

        drawCard(page, toCanvasRect(SettingLayout::GENERAL_DISPLAY_CARD));
        drawSectionTitle(page, toCanvasRect(SettingLayout::GENERAL_DISPLAY_CARD),
            tr("显示与交互", "DISPLAY & INPUT", "顯示與互動"));
        for (const auto& radio : generalTabRadioList)
            drawSegment(page, radio);
        textDrawer.putAlignLeft(page,
            scaleRect({36, SettingLayout::GENERAL_RADIOS.back().y + 38, 548, 18}),
            tr("智能灵敏度越高，快速拖动时移动越远；固定倍率不受影响", "Higher auto sensitivity: faster drag moves farther; fixed gain unchanged", "智慧靈敏度越高，快速拖曳時移動越遠；固定倍率不受影響"), secondaryText());
        textDrawer.putAlignLeft(page,
            scaleRect({36, SettingLayout::GENERAL_RADIOS.back().y + 56, 548, 18}),
            tr("Shift 精细拖动不触发惯性", "Shift precision drag does not coast", "Shift 精細拖曳不觸發慣性"), secondaryText());

        const int editorCount = static_cast<int>(GlobalVar::externalEditors.size());
        const auto editorCard = SettingLayout::generalEditorCard(editorCount);
        drawCard(page, toCanvasRect(editorCard));
        drawSectionTitle(page, toCanvasRect(editorCard),
            tr("外部图片编辑器", "EXTERNAL EDITOR", "外部圖片編輯器"));
        for (int index = 0; index < editorCount; ++index) {
            const auto& editor = GlobalVar::externalEditors[index];
            const cv::Rect nameRect = toCanvasRect(SettingLayout::generalEditorName(index));
            const cv::Rect pathRect = toCanvasRect(SettingLayout::generalEditorPath(index));
            const cv::Rect removeRect = toCanvasRect(SettingLayout::generalEditorRemove(index));
            fillRoundedRect(page, nameRect, theme().BG_DEEP, 7);
            fillRoundedRect(page, pathRect, theme().BG_DEEP, 7);
            fillRoundedRect(page, removeRect, theme().BG_TAG, 7);
            cv::rectangle(page, nameRect, jarkUtils::to_cv_scalar(
                editorNameCapture && *editorNameCapture == index ?
                    theme().CHECK : theme().BG_TAG),
                editorNameCapture && *editorNameCapture == index ? 2 : 1);
            cv::rectangle(page, pathRect,
                jarkUtils::to_cv_scalar(theme().BG_TAG), 1);
            const std::wstring visibleName =
                editorNameCapture && *editorNameCapture == index ?
                    editorNameBuffer + L"|" : editor.name;
            const std::string nameText = jarkUtils::wstringToUtf8(visibleName);
            const std::string pathText = jarkUtils::wstringToUtf8(editor.path);
            textDrawer.putAlignLeft(page,
                { nameRect.x + 10, nameRect.y, nameRect.width - 20, nameRect.height },
                nameText.c_str(), primaryText());
            textDrawer.putAlignLeft(page,
                { pathRect.x + 10, pathRect.y, pathRect.width - 20, pathRect.height },
                pathText.c_str(), secondaryText());
            textDrawer.putAlignCenter(page, removeRect,
                tr("删除", "Remove", "刪除"), primaryText());
        }

        const auto addRect = toCanvasRect(SettingLayout::generalEditorAdd(editorCount));
        fillRoundedRect(page, addRect, editorCount < ExternalEditorConfig::MAX_EDITORS ?
            theme().CHECK : theme().BG_TAG, 7);
        textDrawer.putAlignCenter(page, addRect,
            tr("添加应用...", "Add application...", "新增應用程式..."),
            editorCount < ExternalEditorConfig::MAX_EDITORS ? 0xFFFFFFFFu : secondaryText());
        textDrawer.putAlignLeft(page,
            toCanvasRect(SettingLayout::generalEditorHint(editorCount)),
            tr("点击名称可编辑；点击路径可更换程序（最多 10 个）", "Click a name to edit it or a path to replace it (up to 10)", "點名稱可編輯；點路徑可更換程式（最多 10 個）"),
            secondaryText());
    }

    void refreshAssociateTab(cv::Mat& page) {
        const cv::Rect search = toCanvasRect(SettingLayout::ASSOCIATION_SEARCH);
        drawCard(page, search);
        cv::circle(page, { search.x + S(20), search.y + search.height / 2 - S(2) }, S(6),
            jarkUtils::to_cv_scalar(secondaryText()), S(2));
        cv::line(page, { search.x + S(25), search.y + search.height / 2 + S(3) },
            { search.x + S(31), search.y + search.height / 2 + S(9) },
            jarkUtils::to_cv_scalar(secondaryText()), S(2));
        const std::string searchText = associationFilter.empty() ?
            (associationSearchActive ? "|" : (tr("搜索格式...", "Search formats...", "搜尋格式..."))) :
            associationFilter + (associationSearchActive ? "|" : "");
        textDrawer.putAlignLeft(page,
            { search.x + S(42), search.y, search.width - S(170), search.height },
            searchText.c_str(), associationFilter.empty() ?
            secondaryText() : primaryText());
        const std::string countText = std::format("{} / {}", checkedExt.size(), allSupportExt.size());
        textDrawer.putAlignCenter(page,
            { search.x + search.width - S(120), search.y, S(100), search.height },
            countText.c_str(), secondaryText());

        const auto visible = filteredExtensions();
        for (int index = 0; index < static_cast<int>(visible.size()); ++index) {
            const cv::Rect rect = toCanvasRect(SettingLayout::associationExtensionRect(index));
            const bool active = checkedExt.contains(std::string(visible[index]));
            fillRoundedRect(page, rect,
                active ? theme().BG_TAG : theme().BG, S(5));
            cv::rectangle(page, rect,
                jarkUtils::to_cv_scalar(active ? theme().CHECK : theme().BG_TAG), S(1));
            textDrawer.putAlignCenter(page, rect, visible[index].data(),
                active ? primaryText() : secondaryText());
        }

        textDrawer.putAlignLeft(page,
            scaleRect({ 24, associationDescriptionY(), winWidth - 48, 62 }), getUIString(11),
            secondaryText());
        const auto buttons = associationButtonRects();
        constexpr std::array<int, 4> textIDs{ 7, 8, 9, 10 };
        for (int index = 0; index < 4; ++index) {
            const auto button = scaleRect(buttons[index]);
            fillRoundedRect(page, button,
                index == 3 ? theme().CHECK : theme().BG_TAG, S(7));
            textDrawer.putAlignCenter(page, button, getUIString(textIDs[index]),
                index == 3 ? 0xFFFFFFFFu : primaryText());
        }
    }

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

    bool editingReaderWheel = false;
    const char* wheelActionName(ShortcutConfig::WheelAction action) const {
        switch (action) {
        case ShortcutConfig::WheelAction::Zoom: return tr("放大/缩小", "Zoom", "放大/縮小");
        case ShortcutConfig::WheelAction::PanVertical: return editingReaderWheel ?
            tr("沿阅读方向滚动", "Scroll reading axis", "沿閱讀方向捲動") : tr("上下拖动", "Pan vertically", "上下拖曳");
        case ShortcutConfig::WheelAction::PanHorizontal: return editingReaderWheel ?
            tr("沿另一方向拖动", "Pan across reading axis", "沿另一方向拖曳") : tr("左右拖动", "Pan horizontally", "左右拖曳");
        case ShortcutConfig::WheelAction::SwitchImage: return tr("上一张/下一张", "Previous/next image", "上一張/下一張");
        case ShortcutConfig::WheelAction::Count: break;
        }
        return "";
    }

    static FileTargetConfig::Operation targetOperation(int index) {
        return index == 1 ? FileTargetConfig::Operation::Move :
            FileTargetConfig::Operation::Copy;
    }

    std::wstring pickTargetFolder(int index) {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const bool shouldUninitialize = SUCCEEDED(initialized);
        IFileOpenDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&dialog))) || !dialog) {
            if (shouldUninitialize)
                CoUninitialize();
            return {};
        }

        std::wstring result;
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options)))
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(index == 1 ?
            trW(L"选择移动默认文件夹", L"Choose the default move folder", L"選擇移動預設資料夾") :
            trW(L"选择复制默认文件夹", L"Choose the default copy folder", L"選擇複製預設資料夾"));
        if (SUCCEEDED(dialog->Show(m_hwnd))) {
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
        if (shouldUninitialize)
            CoUninitialize();
        return result;
    }

    void saveFileTargets() {
        FileTargetConfig::save(GlobalVar::externalEditorsPath, GlobalVar::fileTargets);
    }

    void handleShortcutTarget(const SettingCommand::Command& command) {
        if (command.index < 0 || command.index >= 2)
            return;
        const auto operation = targetOperation(command.index);
        if (command.kind == SettingCommand::Kind::ShortcutTargetClear) {
            FileTargetConfig::clearActive(GlobalVar::fileTargets, operation);
        }
        else {
            std::wstring selected;
            if (command.kind == SettingCommand::Kind::ShortcutTargetEdit) {
                const auto entered = TextInputDialog::show(m_hwnd,
                    FileTargetConfig::activeTarget(GlobalVar::fileTargets, operation),
                    command.index == 1 ?
                        trW(L"移动默认文件夹", L"Default move folder", L"移動預設資料夾") :
                        trW(L"复制默认文件夹", L"Default copy folder", L"複製預設資料夾"),
                    trW(L"完整路径（不存在时自动创建文件夹）：",
                        L"Folder path (created automatically if missing):",
                        L"完整路徑（不存在時自動建立資料夾）："), 32767);
                if (!entered)
                    return;
                selected = RenamePolicy::trim(*entered);
                // 设置的是固定位置，不能把相对路径记成随运行目录变化的目标。
                if (selected.empty())
                    return;
                const std::filesystem::path path(selected);
                if (!path.is_absolute() || selected.find_first_of(L"\"<>|?*") != std::wstring::npos) {
                    MessageBoxW(m_hwnd,
                        trW(L"请输入有效的完整文件夹路径。", L"Enter a valid absolute folder path.",
                            L"請輸入有效的完整資料夾路徑。"),
                        getUIStringW(14), MB_OK | MB_ICONWARNING);
                    return;
                }
            }
            else {
                selected = pickTargetFolder(command.index);
            }
            if (selected.empty())
                return;
            FileTargetConfig::addTarget(GlobalVar::fileTargets, selected, operation);
        }
        saveFileTargets();
        shortcutCapture.reset();
        isNeedRefreshUI = true;
    }

    // 录制中的格子实时回显正按住的修饰键，三键、四键组合一眼看得出来是收得到的。
    std::string capturePrompt(bool chinese) const {
        std::string held;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) held += "Ctrl + ";
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) held += "Shift + ";
        if ((GetKeyState(VK_MENU) & 0x8000) != 0) held += "Alt + ";
        if (!held.empty())
            return held + (tr("？", "?", "？"));
        return tr("请按新组合…", "Press a combination...", "請按新組合…");
    }

    void refreshShortcutTab(cv::Mat& page) {
        const bool chinese = isChineseUI();
        drawCard(page, toCanvasRect(SettingLayout::SHORTCUT_CARD));
        textDrawer.putAlignLeft(page, toCanvasRect(SettingLayout::SHORTCUT_TARGET_HEADER),
            tr("复制 / 移动快捷键的默认文件夹（目录消失后会自动重建）",
                "DEFAULT COPY / MOVE FOLDERS (recreated if missing)",
                "複製 / 移動快速鍵的預設資料夾（目錄消失後會自動重建）"),
            theme().accentText);
        for (int index = 0; index < 2; ++index) {
            const cv::Rect row = toCanvasRect(SettingLayout::shortcutTargetRow(index));
            cv::line(page, { row.x, row.y }, { row.x + row.width, row.y },
                jarkUtils::to_cv_scalar(theme().BG_TAG), 1);
            textDrawer.putAlignLeft(page,
                { row.x + S(8), row.y, S(104), row.height },
                index == 0 ? tr("复制到", "Copy to", "複製到") :
                    tr("移动到", "Move to", "移動到"), primaryText());

            const cv::Rect pathRect = toCanvasRect(SettingLayout::shortcutTargetPath(index));
            fillRoundedRect(page, pathRect, theme().BG_DEEP, 5);
            const std::wstring target = FileTargetConfig::activeTarget(
                GlobalVar::fileTargets, targetOperation(index));
            const std::string pathText = target.empty() ?
                tr("点击输入路径", "Click to enter a path", "點擊輸入路徑") : jarkUtils::wstringToUtf8(target);
            textDrawer.putAlignLeft(page,
                { pathRect.x + S(10), pathRect.y, pathRect.width - S(20), pathRect.height },
                pathText.c_str(), target.empty() ? secondaryText() : primaryText());

            const cv::Rect chooseRect = toCanvasRect(SettingLayout::shortcutTargetChoose(index));
            fillRoundedRect(page, chooseRect, theme().BG_TAG, 5);
            textDrawer.putAlignCenter(page, chooseRect, "...", primaryText());
            const cv::Rect clearRect = toCanvasRect(SettingLayout::shortcutTargetClear(index));
            fillRoundedRect(page, clearRect, theme().BG_TAG, 5);
            textDrawer.putAlignCenter(page, clearRect, "x",
                target.empty() ? secondaryText() : primaryText());
        }

        textDrawer.putAlignLeft(page, toCanvasRect(SettingLayout::SHORTCUT_WHEEL_TITLE),
            tr("滚轮方案（点击选项切换）", "WHEEL (click to change)", "滾輪方案（點選項切換）"), theme().accentText);
        for (int index = 0; index < 2; ++index) {
            const auto rect = toCanvasRect(SettingLayout::shortcutWheelMode(index));
            const bool selected = editingReaderWheel == (index == 1);
            fillRoundedRect(page, rect, selected ? theme().CHECK : theme().BG_TAG, 5);
            textDrawer.putAlignCenter(page, rect, index == 0 ?
                tr("单图", "Single image", "單圖") : tr("连续阅读", "Continuous reading", "連續閱讀"),
                selected ? 0xFFFFFFFFu : primaryText());
        }
        static constexpr std::array<const char*, 4> wheelZH{ "滚轮", "Ctrl + 滚轮", "Shift + 滚轮", "Alt + 滚轮" };
        static constexpr std::array<const char*, 4> wheelEN{ "Wheel", "Ctrl + wheel", "Shift + wheel", "Alt + wheel" };
        static constexpr std::array<const char*, 4> wheelTW{ "滾輪", "Ctrl + 滾輪", "Shift + 滾輪", "Alt + 滾輪" };
        for (int index = 0; index < 4; ++index) {
            const cv::Rect row = toCanvasRect(SettingLayout::shortcutWheelRow(index));
            cv::line(page, { row.x, row.y }, { row.x + row.width, row.y },
                jarkUtils::to_cv_scalar(theme().BG_TAG), 1);
            textDrawer.putAlignLeft(page, { row.x + S(8), row.y, S(220), row.height },
                tr(wheelZH[index], wheelEN[index], wheelTW[index]), primaryText());
            const cv::Rect keyRect = toCanvasRect(SettingLayout::shortcutWheelCell(index));
            fillRoundedRect(page, keyRect, theme().BG_DEEP, 5);
            textDrawer.putAlignCenter(page, keyRect, wheelActionName(
                editingReaderWheel ? ShortcutConfig::getReaderWheelAction(GlobalVar::settingParameter.reserve, index) :
                    ShortcutConfig::getWheelAction(GlobalVar::settingParameter.reserve, index)),
                theme().accentText);
        }
        const cv::Rect reset = toCanvasRect(SettingLayout::SHORTCUT_RESET_BUTTON);
        fillRoundedRect(page, reset, theme().BG_TAG, 6);
        textDrawer.putAlignCenter(page, reset, tr("恢复默认", "Restore defaults", "恢復預設"), primaryText());
        textDrawer.putAlignLeft(page, toCanvasRect(SettingLayout::SHORTCUT_FIXED_MENU_HINT),
            tr("固定菜单：Ctrl + 右键 / Shift + F10",
                "Menu: Ctrl+right-click / Shift+F10",
                "固定選單：Ctrl + 右鍵 / Shift + F10"), secondaryText());

        textDrawer.putAlignLeft(page, toCanvasRect(SettingLayout::SHORTCUT_KEYBOARD_HEADER),
            tr("键盘快捷键（点按键后按新组合，可带 Ctrl / Shift / Alt；× 取消）", "KEYBOARD (click a key, press a new combination; x clears it)", "鍵盤快速鍵（點按鍵後按新組合，可帶 Ctrl / Shift / Alt；× 取消）"),
            theme().accentText);
        for (int index = 0; index < static_cast<int>(shortcutItems.size()); ++index) {
            const auto& item = shortcutItems[index];
            const cv::Rect row = toCanvasRect(SettingLayout::shortcutKeyboardRow(index));
            cv::line(page, { row.x, row.y }, { row.x + row.width, row.y },
                jarkUtils::to_cv_scalar(theme().BG_TAG), 1);
            textDrawer.putAlignLeft(page,
                { row.x + S(8), row.y, S(SettingLayout::SHORTCUT_NAME_WIDTH), row.height },
                tr(item.nameZH, item.nameEN, item.nameTW), primaryText());
            const cv::Rect keyRect = toCanvasRect(SettingLayout::shortcutKeyCell(index));
            const bool capturing = shortcutCapture && *shortcutCapture == item.action;
            fillRoundedRect(page, keyRect, capturing ?
                theme().CHECK : theme().BG_DEEP, 5);
            const std::string keyText = capturing ? capturePrompt(chinese) :
                ShortcutConfig::keyName(ShortcutConfig::getBinding(
                    GlobalVar::settingParameter.reserve, item.action),
                    GlobalVar::settingParameter.UI_LANG);
            textDrawer.putAlignCenter(page, keyRect, keyText.c_str(),
                capturing ? 0xFFFFFFFFu : secondaryText());

            // 取消快捷键要有个看得见的入口，只靠「录制时按退格」没人找得到
            const cv::Rect clearRect = toCanvasRect(SettingLayout::shortcutClearButton(index));
            const bool assigned = ShortcutConfig::getBinding(
                GlobalVar::settingParameter.reserve, item.action) != 0;
            fillRoundedRect(page, clearRect, theme().BG_TAG, 5);
            textDrawer.putAlignCenter(page, clearRect, "x",
                assigned ? primaryText() : secondaryText());
        }
    }

    bool donateExpanded = false;
    std::array<bool, 2> donateQrLoaded{ false, false };
    std::array<cv::Mat, 2> donateQrCache{};

    // 收款码按需解一次就留着：关于页会反复重绘，每次 imdecode 两张 480x480
    // 纯属浪费。解不出来（资源缺失）时留空，入口那行字也就不画了——宁可没有，
    // 不要画一个点下去什么都不出来的东西。
    const cv::Mat& donateQrMat(int index) {
        static const std::array<int, 2> ids{ IDB_PNG_DONATE_ALIPAY, IDB_PNG_DONATE_WECHAT };
        auto& cached = donateQrCache[index];
        if (!donateQrLoaded[index]) {
            donateQrLoaded[index] = true;
            const auto rc = jarkUtils::GetResource(ids[index], L"PNG");
            if (rc.ptr != nullptr && rc.size > 0) {
                cached = cv::imdecode(
                    cv::Mat(1, static_cast<int>(rc.size), CV_8UC1, (uint8_t*)rc.ptr),
                    cv::IMREAD_COLOR);
            }
        }
        return cached;
    }

    bool donateCodesAvailable() {
        return !donateQrMat(0).empty() && !donateQrMat(1).empty();
    }

    // 收款码那一面：标题、两张码、平台名、返回提示。整张卡片都是热区。
    void refreshDonateFace(cv::Mat& page, const cv::Rect& hero) {
        textDrawer.putAlignCenter(page, toCanvasRect(SettingLayout::ABOUT_DONATE_TITLE),
            tr("请作者喝杯咖啡", "Buy the author a coffee", "請作者喝杯咖啡"), primaryText());

        constexpr std::array<const char*, 2> zhNames{ "支付宝", "微信" };
        constexpr std::array<const char*, 2> enNames{ "Alipay", "WeChat Pay" };
        constexpr std::array<const char*, 2> twNames{ "支付寶", "微信" };
        for (int index = 0; index < 2; ++index) {
            const cv::Rect slot = toCanvasRect(SettingLayout::aboutDonateQr(index));
            const cv::Mat& code = donateQrMat(index);
            if (code.empty())
                continue;
            // 二维码底色必须是白的：深色主题下直接贴上去，四周的静区会糊进
            // 深色卡片里，扫码器找不到边界。所以先铺一块白底再贴。
            cv::rectangle(page, slot, cv::Scalar(255, 255, 255, 255), -1);
            cv::Mat resized;
            cv::resize(code, resized, { slot.width, slot.height }, 0, 0, cv::INTER_AREA);
            cv::Mat rgba;
            cv::cvtColor(resized, rgba, cv::COLOR_BGR2BGRA);
            rgba.copyTo(page(slot));
            textDrawer.putAlignCenter(page,
                toCanvasRect(SettingLayout::aboutDonateCaption(index)),
                tr(zhNames[index], enNames[index], twNames[index]), secondaryText());
        }

        textDrawer.putAlignCenter(page, toCanvasRect(SettingLayout::ABOUT_DONATE_BACK),
            tr("点一下返回", "Click anywhere to go back", "點一下返回"), secondaryText());
        (void)hero;
    }

    void refreshAboutTab(cv::Mat& page) {
        const bool chinese = isChineseUI();
        const cv::Rect hero = toCanvasRect(SettingLayout::ABOUT_HERO_CARD);
        drawCard(page, hero);
        if (donateExpanded && donateCodesAvailable()) {
            refreshDonateFace(page, hero);
            const auto projectButtonBack = toCanvasRect(SettingLayout::ABOUT_PROJECT_BUTTON);
            const auto upstreamButtonBack = toCanvasRect(SettingLayout::ABOUT_UPSTREAM_BUTTON);
            fillRoundedRect(page, projectButtonBack, theme().CHECK, 8);
            fillRoundedRect(page, upstreamButtonBack, theme().BG_TAG, 8);
            textDrawer.putAlignCenter(page, projectButtonBack,
                tr("访问本项目", "Open this project", "造訪本專案"), 0xFFFFFFFFu);
            textDrawer.putAlignCenter(page, upstreamButtonBack,
                tr("访问上游项目", "Open upstream", "造訪上游專案"), primaryText());
            return;
        }
        // 用真正的应用图标，和任务栏、快捷方式、文件关联看到的是同一个。
        // 以前这里画的是一个圆角方块加字母「Y」，和图标对不上。
        const int iconSize = S(64);
        const cv::Rect icon{ hero.x + hero.width / 2 - iconSize / 2, hero.y + S(34),
            iconSize, iconSize };
        const auto logo = jarkUtils::iconToMat(IDI_YEIMAGEVIEWER, iconSize);
        if (logo.empty()) {
            // 取不到图标就退回原来的画法，关于页不至于开天窗
            fillRoundedRect(page, icon, theme().CHECK, S(14));
            textDrawer.putAlignCenter(page, icon, "Y", 0xFFFFFFFFu);
        }
        else {
            jarkUtils::overlayImg(page, logo, icon.x, icon.y);
        }
        textDrawer.putAlignCenter(page, { hero.x + 40, hero.y + 112, hero.width - 80, 42 },
            "YeImageViewer", primaryText());
        // 版本号旁边就是提交号前 7 位和编译时间：反馈问题时一眼就能对上是哪一次构建。
        const auto versionText = std::format("{}  ·  {}  ·  {}",
            jarkUtils::wstringToUtf8(appVersion), BuildInfo::commitId(), BuildInfo::buildTime());
        const int versionWidth = std::min(hero.width - 40,
            std::max(144, textDrawer.measureWidth(versionText.c_str()) + 40));
        const cv::Rect versionRect{ hero.x + hero.width / 2 - versionWidth / 2, hero.y + 160, versionWidth, 34 };
        fillRoundedRect(page, versionRect, theme().BG_TAG, 17);
        textDrawer.putAlignCenter(page, versionRect, versionText.c_str(), theme().accentText);
        textDrawer.putAlignCenter(page, { hero.x + 30, hero.y + 208, hero.width - 60, 36 },
            tr("基于 JarkViewer 开发  ·  GNU GPL v3", "Based on JarkViewer  ·  GNU GPL v3", "基於 JarkViewer 開發  ·  GNU GPL v3"),
            secondaryText());
        textDrawer.putAlignCenter(page, { hero.x + 30, hero.y + 254, hero.width - 60, 34 },
            tr("作者  yakoye", "Author  yakoye", "作者  yakoye"), secondaryText());

        cv::line(page, { hero.x + 30, hero.y + 300 },
            { hero.x + hero.width - 30, hero.y + 300 },
            jarkUtils::to_cv_scalar(theme().BG_TAG), 1);
        const auto buildTimeText = std::format("{}: {}", getUIString(19), BuildInfo::buildTime());
        const auto commitText = std::format("Commit ID: {}", BuildInfo::commitId());
        textDrawer.putAlignCenter(page,
            { hero.x + 30, hero.y + 310, hero.width - 60, 36 },
            buildTimeText.c_str(), secondaryText());
        textDrawer.putAlignCenter(page,
            { hero.x + 30, hero.y + 350, hero.width - 60, 36 },
            commitText.c_str(), secondaryText());

        // 赞赏入口：红心一段、文字一段，分开画才能各上各的色。
        // 解不出收款码就不画——没有能点开的东西，就别留个钩子。
        if (donateCodesAvailable()) {
            const cv::Rect linkRect = toCanvasRect(SettingLayout::ABOUT_DONATE_LINK);
            // U+2665 不带变体选择符：加上 U+FE0F 是在要彩色 emoji，而这里是 GDI
            // 单色绘制，要不到就画成一个豆腐块。
            const char* const heart = "♥ ";
            const char* const words = tr("觉得不错？赞赏一下作者~",
                "Like it? Buy the author a coffee~",
                "覺得不錯？讚賞一下作者~");
            const int heartWidth = textDrawer.measureWidth(heart);
            const int wordsWidth = textDrawer.measureWidth(words);
            const int startX = linkRect.x +
                std::max(0, (linkRect.width - heartWidth - wordsWidth) / 2);
            const int rightEdge = linkRect.x + linkRect.width;
            // 两段的右边界都给到整行末尾：按量出来的宽度卡死的话，差一两个像素就会
            // 被 DT_END_ELLIPSIS 截成省略号。
            textDrawer.putAlignLeft(page,
                { startX, linkRect.y, rightEdge - startX, linkRect.height },
                heart, donateHeartColor());
            textDrawer.putAlignLeft(page,
                { startX + heartWidth, linkRect.y,
                  rightEdge - startX - heartWidth, linkRect.height },
                words, donateWordsColor());
        }

        const auto projectButton = toCanvasRect(SettingLayout::ABOUT_PROJECT_BUTTON);
        const auto upstreamButton = toCanvasRect(SettingLayout::ABOUT_UPSTREAM_BUTTON);
        fillRoundedRect(page, projectButton, theme().CHECK, 8);
        fillRoundedRect(page, upstreamButton, theme().BG_TAG, 8);
        textDrawer.putAlignCenter(page, projectButton,
            tr("访问本项目", "Open this project", "造訪本專案"), 0xFFFFFFFFu);
        textDrawer.putAlignCenter(page, upstreamButton,
            tr("访问上游项目", "Open upstream", "造訪上游專案"), primaryText());
    }

    void drawTabs() {
        cv::rectangle(winCanvas, { 0, 0, S(winWidth), S(tabHeight) },
            jarkUtils::to_cv_scalar(theme().BG), -1);
        cv::line(winCanvas, { 0, S(tabHeight) - 1 }, { S(winWidth), S(tabHeight) - 1 },
            jarkUtils::to_cv_scalar(theme().BG_TAG), std::max(1, S(1)));
        for (int index = 0; index < 4; ++index) {
            textDrawer.putAlignCenter(winCanvas,
                { S(index * tabWidth), 0, S(tabWidth), S(tabHeight) }, getUIString(2 + index),
                index == curTabIdx ? primaryText() : secondaryText());
        }
        cv::rectangle(winCanvas,
            { S(curTabIdx * tabWidth + 18), S(tabHeight - 3), S(tabWidth - 36), S(3) },
            jarkUtils::to_cv_scalar(theme().CHECK), -1);
    }

    void drawScrollbar(int contentHeight) {
        const int thumbHeight = SettingLayout::scrollbarThumbHeight(contentHeight);
        if (thumbHeight == 0)
            return;
        const int x = S(winWidth - SettingLayout::SCROLLBAR_RIGHT_MARGIN -
            SettingLayout::SCROLLBAR_WIDTH);
        const cv::Rect track{ x, S(tabHeight + 6), S(SettingLayout::SCROLLBAR_WIDTH),
            S(SettingLayout::CONTENT_VIEW_HEIGHT - 12) };
        fillRoundedRect(winCanvas, track, theme().scrollTrack, S(5));
        const cv::Rect thumb{ x, S(SettingLayout::scrollbarThumbY(
            contentHeight, scrollOffsets[curTabIdx])), S(SettingLayout::SCROLLBAR_WIDTH),
            S(thumbHeight) };
        fillRoundedRect(winCanvas, thumb, scrollGesture.dragging ? theme().scrollPressed :
            scrollHovered ? theme().scrollHover : theme().scrollThumb, S(5));
    }

    void drawingUI() override {
        // 文字直接以目标分辨率渲染，不再画小了再拉伸；字号对齐系统界面字体。
        textDrawer.setSize(uiFontPixelSize());
        const int tab = std::clamp(static_cast<int>(curTabIdx), 0, 3);
        const int contentHeight = contentHeightForTab(tab);
        scrollOffsets[tab] = SettingLayout::clampScrollOffset(contentHeight, scrollOffsets[tab]);
        cv::Mat page(S(contentHeight), S(winWidth), CV_8UC4,
            jarkUtils::to_cv_scalar(theme().BG_DEEP));
        switch (tab) {
        case 0: refreshGeneralTab(page); break;
        case 1: refreshAssociateTab(page); break;
        case 2: refreshShortcutTab(page); break;
        default: refreshAboutTab(page); break;
        }

        winCanvas.setTo(jarkUtils::to_cv_scalar(theme().BG_DEEP));
        drawTabs();
        const int visibleHeight = std::min(SettingLayout::CONTENT_VIEW_HEIGHT,
            contentHeight - scrollOffsets[tab]);
        // 裁剪与落位都在物理像素上进行，高度按缩放后的实际行数取小，避免舍入越界。
        const int visiblePixels = std::min({ S(visibleHeight),
            page.rows - S(scrollOffsets[tab]), winCanvas.rows - S(tabHeight) });
        if (visiblePixels > 0) {
            page(cv::Rect{ 0, S(scrollOffsets[tab]), page.cols, visiblePixels }).copyTo(
                winCanvas(cv::Rect{ 0, S(tabHeight), page.cols, visiblePixels }));
        }
        drawScrollbar(contentHeight);
    }

    bool isInside(int x, int y, const cv::Rect& rect) const {
        return rect.x <= x && x < rect.x + rect.width &&
            rect.y <= y && y < rect.y + rect.height;
    }

    void updateWindowAttribute() {
        if (!hwnd)
            return;
        BOOL themeMode = GlobalVar::isCurrentUIDarkMode;
        DwmSetWindowAttribute(hwnd, DWMWINDOWATTRIBUTE::DWMWA_USE_IMMERSIVE_DARK_MODE,
            &themeMode, sizeof(BOOL));
    }

    void handleGeneralTab(int x, int y) {
        for (auto& toggle : generalTabCheckBoxList) {
            if (!isInside(x, y, toggle.rect))
                continue;
            *toggle.valuePtr = !*toggle.valuePtr;
            if (toggle.valuePtr == &GlobalVar::settingParameter.enableColorManagement)
                GlobalVar::isNeedReloadImageCache = true;
            if (toggle.valuePtr == &GlobalVar::settingParameter.isOneToOnePreferred) {
                GlobalVar::settingParameter.reserve[ViewingOptions::SCALE] = *toggle.valuePtr ? 1u : 0u;
                ViewingOptions::changed |= 1 | 32;
            }
            isNeedRefreshUI = true;
            return;
        }

        constexpr int labelWidth = 138;
        for (auto& radio : generalTabRadioList) {
            if (radio.sliderLevels) continue;
            const cv::Rect segments{ radio.rect.x + labelWidth, radio.rect.y + 5,
                radio.rect.width - labelWidth, radio.rect.height - 10 };
            if (!isInside(x, y, segments))
                continue;
            const int optionCount = static_cast<int>(radio.stringIDs.size()) - 1;
            const int itemWidth = segments.width / optionCount;
            const int selected = std::clamp((x - segments.x) / itemWidth, 0, optionCount - 1);
            *radio.valuePtr = selected;
            if (radio.stringIDs.front() >= 87) {
                const auto id = radio.stringIDs.front();
                uint32_t changes = 4;
                if (id == 87 || id == 88 || id == 90 || id == 93 || id == 96 || id == 112) changes = 1;
                if (id == 105 || id == 106 || id == 109) changes = 2;
                if (id == 93) changes |= 8;
                if (id == 88) changes |= 16;
                if (id == 90) changes |= 32;
                if (id == 90) GlobalVar::settingParameter.isOneToOnePreferred = selected == 1;
                ViewingOptions::changed |= changes;
            }
            if (radio.stringIDs.front() == 24) {
                GlobalVar::isCurrentUIDarkMode = GlobalVar::settingParameter.UI_Mode == 0 ?
                    GlobalVar::isSystemDarkMode : GlobalVar::settingParameter.UI_Mode == 2;
                GlobalVar::currentTheme = GlobalVar::isCurrentUIDarkMode ? deepTheme : lightTheme;
                updateWindowAttribute();
                GlobalVar::isNeedUpdateTheme = true;
            }
            isNeedRefreshUI = true;
            return;
        }
    }

    void saveExternalEditors() {
        ExternalEditorConfig::save(GlobalVar::externalEditorsPath,
            GlobalVar::externalEditors);
    }

    void commitEditorName() {
        if (!editorNameCapture || *editorNameCapture >= GlobalVar::externalEditors.size()) {
            editorNameCapture.reset();
            editorNameBuffer.clear();
            return;
        }
        auto& editor = GlobalVar::externalEditors[*editorNameCapture];
        editor.name = ExternalEditorConfig::resolvedName(editorNameBuffer,
            editor.path);
        editorNameCapture.reset();
        editorNameBuffer.clear();
        saveExternalEditors();
        isNeedRefreshUI = true;
    }

    void handleExternalEditor(const SettingCommand::Command& command) {
        if (command.kind == SettingCommand::Kind::GeneralEditorAdd) {
            if (GlobalVar::externalEditors.size() >= ExternalEditorConfig::MAX_EDITORS)
                return;
            const std::wstring selected = jarkUtils::SelectExecutable(m_hwnd);
            if (selected.empty())
                return;
            ExternalEditorConfig::Entry entry{
                ExternalEditorConfig::defaultName(selected), selected };
            if (ExternalEditorConfig::add(GlobalVar::externalEditors, entry)) {
                const auto added = std::find_if(GlobalVar::externalEditors.begin(),
                    GlobalVar::externalEditors.end(), [&](const auto& editor) {
                        return _wcsicmp(editor.path.c_str(), selected.c_str()) == 0;
                    });
                editorNameCapture = static_cast<std::size_t>(
                    std::distance(GlobalVar::externalEditors.begin(), added));
                editorNameBuffer = added->name;
                saveExternalEditors();
            }
        }
        else if (command.index >= 0 &&
            command.index < static_cast<int>(GlobalVar::externalEditors.size())) {
            const std::size_t index = static_cast<std::size_t>(command.index);
            if (command.kind == SettingCommand::Kind::GeneralEditorRename) {
                editorNameCapture = index;
                editorNameBuffer = GlobalVar::externalEditors[index].name;
            }
            else if (command.kind == SettingCommand::Kind::GeneralEditorPath) {
                const std::wstring selected = jarkUtils::SelectExecutable(m_hwnd);
                if (!selected.empty()) {
                    GlobalVar::externalEditors[index].path = selected;
                    saveExternalEditors();
                }
            }
            else if (command.kind == SettingCommand::Kind::GeneralEditorRemove) {
                GlobalVar::externalEditors.erase(
                    GlobalVar::externalEditors.begin() + index);
                editorNameCapture.reset();
                editorNameBuffer.clear();
                saveExternalEditors();
                scrollOffsets[0] = SettingLayout::clampScrollOffset(
                    contentHeightForTab(0), scrollOffsets[0]);
            }
        }
        isNeedRefreshUI = true;
    }

    template<typename T>
    void toggle(std::set<T>& values, const T& value) {
        if (!values.insert(value).second)
            values.erase(value);
    }

    FileAssociationResult SetupFileAssociations(const std::vector<std::wstring>& extChecked,
        const std::vector<std::wstring>& extUnchecked) {
        FileAssociationManager manager;
        return manager.ManageFileAssociations(extChecked, extUnchecked);
    }

    void handleAssociateTab(int x, int y) {
        const cv::Rect search = toCvRect(SettingLayout::ASSOCIATION_SEARCH);
        if (isInside(x, y, search)) {
            associationSearchActive = true;
            isNeedRefreshUI = true;
            return;
        }
        associationSearchActive = false;

        const auto visible = filteredExtensions();
        for (int index = 0; index < static_cast<int>(visible.size()); ++index) {
            const cv::Rect rect = toCvRect(SettingLayout::associationExtensionRect(index));
            if (isInside(x, y, rect)) {
                toggle(checkedExt, std::string(visible[index]));
                isNeedRefreshUI = true;
                return;
            }
        }

        const auto buttons = associationButtonRects();
        if (isInside(x, y, buttons[0])) {
            const auto defaults = jarkUtils::splitString(SettingParameter::defaultExtList, ",");
            checkedExt.clear();
            for (const auto& ext : defaults) {
                if (!ext.empty())
                    checkedExt.insert(ext);
            }
            isNeedRefreshUI = true;
        }
        else if (isInside(x, y, buttons[1])) {
            checkedExt.insert(allSupportExt.begin(), allSupportExt.end());
            isNeedRefreshUI = true;
        }
        else if (isInside(x, y, buttons[2])) {
            checkedExt.clear();
            isNeedRefreshUI = true;
        }
        else if (isInside(x, y, buttons[3])) {
            std::vector<std::wstring> checkedExtW, uncheckedExtW;
            for (const auto& ext : allSupportExt) {
                (checkedExt.contains(ext) ? checkedExtW : uncheckedExtW).emplace_back(
                    jarkUtils::utf8ToWstring(ext));
            }
            const auto result = SetupFileAssociations(checkedExtW, uncheckedExtW);
            if (!result.associationSucceeded)
                MessageBoxW(m_hwnd, getUIStringW(3), getUIStringW(1), MB_OK | MB_ICONERROR);
            else if (result.defaultSelectionRequired) {
                std::wstring message = trW(
                    L"所选格式已登记到打开方式。\nWindows 10/11 需要您在系统设置中确认默认应用。\n\n现在打开默认应用设置吗？",
                    L"Selected formats are registered in Open with.\nWindows 10/11 requires you to confirm the default app in Settings.\n\nOpen Default apps now?",
                    L"所選格式已登記到開啟方式。\nWindows 10/11 需要您在系統設定中確認預設應用程式。\n\n現在開啟預設應用程式設定嗎？");
                if (result.thumbnailOperationFailed) message += L"\n\n" + std::wstring(getUIStringW(41));
                if (MessageBoxW(m_hwnd, message.c_str(), getUIStringW(1), MB_YESNO | MB_ICONINFORMATION) == IDYES) {
                    const auto opened = reinterpret_cast<INT_PTR>(ShellExecuteW(m_hwnd, L"open",
                        L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL));
                    if (opened <= 32) MessageBoxW(m_hwnd,
                        trW(L"无法打开系统设置，请手动进入 Windows 设置 → 应用 → 默认应用。",
                            L"Could not open Settings. Open Windows Settings > Apps > Default apps manually.",
                            L"無法開啟系統設定，請手動進入 Windows 設定 → 應用程式 → 預設應用程式。"),
                        getUIStringW(1), MB_OK | MB_ICONWARNING);
                }
            }
            else MessageBoxW(m_hwnd, result.thumbnailOperationFailed ? getUIStringW(41) :
                trW(L"已取消所选文件类型的登记。", L"Selected file types have been unregistered.", L"已取消所選檔案類型的登記。"),
                getUIStringW(1), MB_OK | (result.thumbnailOperationFailed ? MB_ICONWARNING : MB_ICONINFORMATION));
        }
    }

    void finishAssociateTab() {
        std::string checkedList;
        for (const auto& ext : checkedExt) {
            if (!checkedList.empty())
                checkedList += ',';
            checkedList += ext;
        }
        const std::size_t capacity = sizeof(GlobalVar::settingParameter.extCheckedListStr);
        memset(GlobalVar::settingParameter.extCheckedListStr, 0, capacity);
        if (!checkedList.empty()) {
            memcpy(GlobalVar::settingParameter.extCheckedListStr, checkedList.data(),
                std::min(checkedList.size(), capacity - 1));
        }
    }

    void handleAboutTab(int x, int y) {
        if (isInside(x, y, toCvRect(SettingLayout::ABOUT_PROJECT_BUTTON)))
            jarkUtils::openUrl(RepositoryLink.data());
        else if (isInside(x, y, toCvRect(SettingLayout::ABOUT_UPSTREAM_BUTTON)))
            jarkUtils::openUrl(upstreamRepository.data());
    }

    void toggleDonateFace() {
        if (!donateCodesAvailable())
            return;
        donateExpanded = !donateExpanded;
        isNeedRefreshUI = true;
    }

    void handleShortcutTab(int x, int y) {
        for (int index = 0; index < 2; ++index) {
            if (isInside(x, y, toCvRect(SettingLayout::shortcutWheelMode(index)))) {
                editingReaderWheel = index == 1;
                shortcutCapture.reset(); isNeedRefreshUI = true; return;
            }
        }
        for (int index = 0; index < 4; ++index) {
            const cv::Rect row = toCvRect(SettingLayout::shortcutWheelRow(index));
            if (!isInside(x, y, row))
                continue;
            const auto current = editingReaderWheel ? ShortcutConfig::getReaderWheelAction(
                GlobalVar::settingParameter.reserve, index) : ShortcutConfig::getWheelAction(
                    GlobalVar::settingParameter.reserve, index);
            const auto next = static_cast<ShortcutConfig::WheelAction>(
                (static_cast<uint32_t>(current) + 1) %
                static_cast<uint32_t>(ShortcutConfig::WheelAction::Count));
            if (editingReaderWheel) ShortcutConfig::setReaderWheelAction(GlobalVar::settingParameter.reserve, index, next);
            else ShortcutConfig::setWheelAction(GlobalVar::settingParameter.reserve, index, next);
            shortcutCapture.reset();
            isNeedRefreshUI = true;
            return;
        }
        if (isInside(x, y, toCvRect(SettingLayout::SHORTCUT_RESET_BUTTON))) {
            ShortcutConfig::reset(GlobalVar::settingParameter.reserve,
                std::size(GlobalVar::settingParameter.reserve));
            shortcutCapture.reset();
            isNeedRefreshUI = true;
            return;
        }
        for (int index = 0; index < static_cast<int>(shortcutItems.size()); ++index) {
            // 清空按钮在行内，先判它
            if (isInside(x, y, toCvRect(SettingLayout::shortcutClearButton(index)))) {
                ShortcutConfig::setBinding(GlobalVar::settingParameter.reserve,
                    shortcutItems[index].action, 0);
                shortcutCapture.reset();
                isNeedRefreshUI = true;
                return;
            }
            if (!isInside(x, y, toCvRect(SettingLayout::shortcutKeyboardRow(index))))
                continue;
            shortcutCapture = shortcutItems[index].action;
            isNeedRefreshUI = true;
            return;
        }
        shortcutCapture.reset();
        isNeedRefreshUI = true;
    }

    void cancelScroll() {
        scrollGesture.cancel();
        if (GetCapture() == m_hwnd) ReleaseCapture();
        isNeedRefreshUI = true;
    }

    void onPaint(HDC hdc) override {
        if (!winCanvas.empty())
            blitMat(hdc, winCanvas);
    }

    void cancelSlider() {
        activeSlider = -1;
        if (GetCapture() == m_hwnd) ReleaseCapture();
    }

    void updateSlider(int index) {
        auto& control = generalTabRadioList[index];
        *control.valuePtr = SensitivitySliderLayout::levelAt(SettingLayout::GENERAL_RADIOS[index], m_x);
        isNeedRefreshUI = true;
    }

    void onLButtonDown() override {
        scrollGesture.release();
        const int height = contentHeightForTab(curTabIdx);
        if (SettingCommand::contains(SettingLayout::SCROLLBAR_HIT, m_x, m_y) &&
            SettingLayout::maxScrollOffset(height) > 0) {
            cancelSlider(); focusedSlider = -1;
            scrollOffsets[curTabIdx] = scrollGesture.begin(curTabIdx, height,
                scrollOffsets[curTabIdx], m_y);
            if (scrollGesture.dragging) SetCapture(m_hwnd);
            isNeedRefreshUI = true;
            return;
        }
        const auto command = SettingCommand::resolve(curTabIdx, m_x, m_y, scrollOffsets[curTabIdx]);
        if (curTabIdx == 0 && command.kind == SettingCommand::Kind::GeneralSlider) {
            focusedSlider = command.index;
            SetCapture(m_hwnd);
            activeSlider = command.index;
            updateSlider(activeSlider);
        } else focusedSlider = -1;
    }

    void onMouseMove(WPARAM flags) override {
        const bool hover = SettingLayout::maxScrollOffset(contentHeightForTab(curTabIdx)) > 0 &&
            SettingCommand::contains(SettingLayout::SCROLLBAR_HIT, m_x, m_y);
        if (hover != scrollHovered) { scrollHovered = hover; isNeedRefreshUI = true; }
        if (scrollGesture.dragging) {
            if (!(flags & MK_LBUTTON) || scrollGesture.tab != curTabIdx) cancelScroll();
            else { scrollOffsets[curTabIdx] = scrollGesture.move(m_y); isNeedRefreshUI = true; }
            return;
        }
        if (activeSlider >= 0 && (flags & MK_LBUTTON)) updateSlider(activeSlider);
    }

    void onMouseLeave() override { scrollHovered = false; isNeedRefreshUI = true; }
    void onCaptureLost() override { activeSlider = -1; scrollGesture.cancel(); isNeedRefreshUI = true; }
    void onFocusLost() override { cancelScroll(); cancelSlider(); focusedSlider = -1; }

    void onLButtonUp() override {
        if (scrollGesture.held) {
            if (scrollGesture.dragging && scrollGesture.tab == curTabIdx)
                scrollOffsets[curTabIdx] = scrollGesture.move(m_y);
            scrollGesture.release();
            if (GetCapture() == m_hwnd) ReleaseCapture();
            isNeedRefreshUI = true;
            return;
        }
        if (activeSlider >= 0) { updateSlider(activeSlider); cancelSlider(); return; }
        const auto visibleExtensionCount = curTabIdx == 1 ?
            static_cast<int>(filteredExtensions().size()) : 0;
        const auto command = SettingCommand::resolve(curTabIdx, m_x, m_y,
            scrollOffsets[curTabIdx], visibleExtensionCount,
            curTabIdx == 1 ? associationButtonsY() : 0,
            static_cast<int>(GlobalVar::externalEditors.size()),
            donateExpanded);

        if (editorNameCapture &&
            !(command.kind == SettingCommand::Kind::GeneralEditorRename &&
                command.index == static_cast<int>(*editorNameCapture))) {
            commitEditorName();
        }

        if (command.kind == SettingCommand::Kind::Tab) {
            const int newTab = command.index;
            if (newTab != curTabIdx) {
                if (curTabIdx == 1)
                    finishAssociateTab();
                curTabIdx = newTab;
                associationSearchActive = false;
                shortcutCapture.reset();
                isNeedRefreshUI = true;
            }
            return;
        }

        if (command.kind == SettingCommand::Kind::Scrollbar) {
            return;
        }

        const int contentX = m_x;
        const int contentY = m_y - tabHeight + scrollOffsets[curTabIdx];
        switch (command.kind) {
        case SettingCommand::Kind::GeneralSlider:
            // 只接受从按下开始并持有捕获的滑杆手势；失焦／捕获丢失后的释放不能再改值。
            break;
        case SettingCommand::Kind::GeneralToggle:
        case SettingCommand::Kind::GeneralRadioOption:
            handleGeneralTab(contentX, contentY);
            break;
        case SettingCommand::Kind::GeneralEditorAdd:
        case SettingCommand::Kind::GeneralEditorRename:
        case SettingCommand::Kind::GeneralEditorPath:
        case SettingCommand::Kind::GeneralEditorRemove:
            handleExternalEditor(command);
            break;
        case SettingCommand::Kind::AssociationSearch:
        case SettingCommand::Kind::AssociationExtension:
        case SettingCommand::Kind::AssociationDefaults:
        case SettingCommand::Kind::AssociationAll:
        case SettingCommand::Kind::AssociationNone:
        case SettingCommand::Kind::AssociationApply:
            handleAssociateTab(contentX, contentY);
            break;
        case SettingCommand::Kind::ShortcutTargetEdit:
        case SettingCommand::Kind::ShortcutTargetChoose:
        case SettingCommand::Kind::ShortcutTargetClear:
            handleShortcutTarget(command);
            break;
        case SettingCommand::Kind::ShortcutWheel:
        case SettingCommand::Kind::ShortcutWheelMode:
        case SettingCommand::Kind::ShortcutReset:
        case SettingCommand::Kind::ShortcutBinding:
        case SettingCommand::Kind::ShortcutClear:
            handleShortcutTab(contentX, contentY);
            break;
        case SettingCommand::Kind::AboutProject:
        case SettingCommand::Kind::AboutUpstream:
            handleAboutTab(contentX, contentY);
            break;
        case SettingCommand::Kind::AboutDonateToggle:
            toggleDonateFace();
            break;
        default:
            break;
        }
    }

    void onMouseWheel(int delta) override {
        cancelScroll();
        cancelSlider(); focusedSlider = -1;
        const int contentHeight = contentHeightForTab(curTabIdx);
        if (SettingLayout::maxScrollOffset(contentHeight) == 0)
            return;
        scrollOffsets[curTabIdx] = SettingLayout::clampScrollOffset(contentHeight,
            scrollOffsets[curTabIdx] - (delta > 0 ? 72 : -72));
        isNeedRefreshUI = true;
    }

    void onKeyDown(WPARAM key) override {
        if (curTabIdx == 0 && focusedSlider >= 0) {
            auto& control = generalTabRadioList[focusedSlider];
            int level = static_cast<int>(*control.valuePtr);
            if (key == VK_LEFT || key == VK_DOWN) --level;
            else if (key == VK_RIGHT || key == VK_UP) ++level;
            else if (key == VK_HOME) level = 0;
            else if (key == VK_END) level = control.sliderLevels - 1;
            else { cancelSlider(); focusedSlider = -1; return; }
            *control.valuePtr = std::clamp(level, 0, control.sliderLevels - 1);
            isNeedRefreshUI = true;
            return;
        }
        if (curTabIdx == 0 && editorNameCapture) {
            if (key == VK_ESCAPE) {
                editorNameCapture.reset();
                editorNameBuffer.clear();
                isNeedRefreshUI = true;
                return;
            }
            if (key == VK_RETURN) {
                commitEditorName();
                return;
            }
        }
        if (curTabIdx == 2 && shortcutCapture) {
            // Esc 和退格也要能录进去：「关闭图片」的默认键就是 Esc。
            // 取消录制改为点别处，清空快捷键改为点行尾的 ×，都不再占用按键。
            if (ShortcutConfig::isModifierKey(static_cast<uint32_t>(key))) {
                isNeedRefreshUI = true;   // 把正按住的修饰键回显到格子里
                return;
            }
            uint32_t modifiers = 0;
            if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
                modifiers |= ShortcutConfig::MODIFIER_CONTROL;
            if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
                modifiers |= ShortcutConfig::MODIFIER_SHIFT;
            if ((GetKeyState(VK_MENU) & 0x8000) != 0)
                modifiers |= ShortcutConfig::MODIFIER_ALT;
            if (ContextMenuPolicy::isFixedMenuKey(static_cast<uint32_t>(key),
                (modifiers & ShortcutConfig::MODIFIER_CONTROL) != 0,
                (modifiers & ShortcutConfig::MODIFIER_SHIFT) != 0,
                (modifiers & ShortcutConfig::MODIFIER_ALT) != 0)) {
                MessageBoxW(m_hwnd,
                    trW(L"Shift + F10 是固定菜单快捷键，请选择其他组合。",
                        L"Shift + F10 opens the menu. Choose another shortcut.",
                        L"Shift + F10 是固定選單快速鍵，請選擇其他組合。"),
                    getUIStringW(39), MB_OK | MB_ICONINFORMATION);
                return;
            }
            ShortcutConfig::setBinding(GlobalVar::settingParameter.reserve,
                *shortcutCapture,
                ShortcutConfig::binding(static_cast<uint16_t>(key), modifiers));
            shortcutCapture.reset();
            isNeedRefreshUI = true;
            return;
        }
        if (key == VK_ESCAPE) {
            lastCloseReason = 1;
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        }
        else if (key == VK_TAB) {
            if (curTabIdx == 1)
                finishAssociateTab();
            curTabIdx = (curTabIdx + 1) % 4;
            associationSearchActive = false;
            shortcutCapture.reset();
            isNeedRefreshUI = true;
        }
    }

    bool onSysKeyDown(WPARAM key) override {
        // Alt 组合键走的是 WM_SYSKEYDOWN，不收下就永远录不到带 Alt 的快捷键。
        // 只在录制时收，且 Alt+F4 始终交还系统——录快捷键时也得能关掉窗口。
        if (curTabIdx != 2 || !shortcutCapture)
            return false;
        if (key == VK_F4 && (GetKeyState(VK_MENU) & 0x8000) != 0)
            return false;
        onKeyDown(key);
        return true;
    }

    void onChar(WPARAM character) override {
        if (curTabIdx == 0 && editorNameCapture) {
            if (character == 8) {
                if (!editorNameBuffer.empty())
                    editorNameBuffer.pop_back();
            }
            else if (character == 13 || character == 27) {
                return;
            }
            else if (character >= 32 && editorNameBuffer.size() < 80) {
                editorNameBuffer.push_back(static_cast<wchar_t>(character));
            }
            else {
                return;
            }
            isNeedRefreshUI = true;
            return;
        }
        if (curTabIdx != 1 || !associationSearchActive)
            return;
        if (character == 8) {
            if (!associationFilter.empty())
                associationFilter.pop_back();
        }
        else if (character < 128 && (std::isalnum(static_cast<unsigned char>(character)) ||
            character == '.')) {
            associationFilter.push_back(static_cast<char>(
                std::tolower(static_cast<unsigned char>(character))));
        }
        else {
            return;
        }
        scrollOffsets[1] = 0;
        isNeedRefreshUI = true;
    }

    void onRButtonUp() override {
        if (GlobalVar::settingParameter.rightClickAction == 1) {
            lastCloseReason = 2;
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        }
    }

    void rebuildCanvasForDpi() {
        winCanvas = cv::Mat(S(winHeight), S(winWidth), CV_8UC4,
            jarkUtils::to_cv_scalar(theme().BG_DEEP));
    }

    // 拖到另一块缩放不同的显示器时，窗口尺寸已按新 DPI 调整，画布也要跟着重建，
    // 否则内容只会占满旧尺寸那一块，右侧和下方露出空白。
    void onDpiChanged() override {
        cancelScroll(); cancelSlider();
        rebuildCanvasForDpi();
        textDrawer.setSize(uiFontPixelSize());
    }

    void windowsMainLoop(HWND placementWindow) {
        lastCloseReason = 0;
        if (!createWindow(winWidth, winHeight, windowsClassName, getUIStringW(39), placementWindow)) {
            ++createFailures;
            lastCreateError = GetLastError();
            return;
        }
        hwnd = m_hwnd;
        const auto shownAt = std::chrono::steady_clock::now();
        // 建好窗口才知道所在显示器的 DPI。画布按物理像素重建，MatWindow 贴图时源和
        // 目标尺寸一致就是 1:1 拷贝，不会再经过拉伸。
        rebuildCanvasForDpi();
        runMessageLoop();
        lastLifetimeMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - shownAt).count());
        if (editorNameCapture)
            commitEditorName();
        if (curTabIdx == 1)
            finishAssociateTab();
    }

    static void persistSettings() {
        if (GlobalVar::settingPath.empty())
            return;
        memcpy(GlobalVar::settingParameter.header, GlobalVar::settingHeader.data(),
            GlobalVar::settingHeader.length());
        // 只改前 4096 字节，不能用 wb 截断：复制/移动目标、外部编辑器和旋转记录
        // 都在同一文件的文本尾部。设置窗口里刚选完目标再关闭，尤其会立刻走到这里。
        FILE* file = _wfopen(GlobalVar::settingPath.c_str(), L"r+b");
        if (!file)
            file = _wfopen(GlobalVar::settingPath.c_str(), L"w+b");
        if (file) {
            fwrite(&GlobalVar::settingParameter, 1, sizeof(SettingParameter), file);
            fclose(file);
        }
        ExternalEditorConfig::save(GlobalVar::externalEditorsPath,
            GlobalVar::externalEditors);
    }

    struct Offscreen {};
    explicit Setting(Offscreen) { Init(0); }

public:
    // 同一绘制入口离屏验证，不建窗口、不加载或保存用户配置。
    static bool layoutSelfTest(const std::filesystem::path& output) {
        std::filesystem::create_directories(output);
        std::ofstream report(output / L"result.txt");
        int passed = 0, failed = 0;
        const auto saved = GlobalVar::settingParameter;
        const bool savedDark = GlobalVar::isCurrentUIDarkMode;
        const int savedTab = curTabIdx;
        auto check = [&](bool okay, const std::string& label) {
            (okay ? passed : failed)++;
            report << (okay ? "PASS " : "FAIL ") << label << '\n';
        };
        try {
            Setting panel{Offscreen{}};
            for (int dpi : {96, 144, 192, 288}) for (bool dark : {false, true})
                for (int language = 0; language < 3; ++language) {
                    GlobalVar::isCurrentUIDarkMode = dark;
                    GlobalVar::settingParameter.UI_LANG = language;
                    panel.m_dpi = dpi; panel.rebuildCanvasForDpi();
                    for (int tab = 0; tab < 4; ++tab) {
                        curTabIdx = tab;
                        const int height = panel.contentHeightForTab(tab);
                        const int maximum = SettingLayout::maxScrollOffset(height);
                        for (int position = 0; position < (maximum ? 3 : 1); ++position) {
                            panel.scrollOffsets[tab] = maximum * position / 2;
                            panel.scrollHovered = position == 1;
                            panel.scrollGesture.dragging = position == 2;
                            panel.drawingUI();
                            const auto colors = panel.theme();
                            auto pixel = [&](int x, int y) {
                                return panel.winCanvas.ptr<uint32_t>(panel.S(y))[panel.S(x)];
                            };
                            bool okay = panel.winCanvas.cols == panel.S(winWidth) &&
                                panel.winCanvas.rows == panel.S(winHeight) && pixel(10, 100) == colors.BG_DEEP;
                            if (maximum) {
                                const int y = SettingLayout::scrollbarThumbY(height, panel.scrollOffsets[tab]) +
                                    SettingLayout::scrollbarThumbHeight(height) / 2;
                                okay &= pixel(610, y) == (position == 2 ? colors.scrollPressed :
                                    position == 1 ? colors.scrollHover : colors.scrollThumb);
                            } else okay &= pixel(610, 100) == colors.BG_DEEP;
                            const auto label = std::format("dpi{}-dark{}-lang{}-tab{}-position{}", dpi, dark, language, tab, position);
                            check(okay, label);
                            if (dpi == 192 && language == 0 && position == 0)
                                check(cv::imwrite((output / (label + ".png")).string(), panel.winCanvas), "保存200%生产绘制 " + label);
                        }
                    }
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
        if (hwnd) {
            lastCloseReason = 3;
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
    }

    // 「设置窗口未打开」的诊断（窗口测试超时时读探针）：建窗口失败几次、最后的错误码、
    // 上一个设置窗口活了多久、是谁关的（0 其他/标题栏/外部 WM_CLOSE，1 Esc，2 右键，3 主程序退出）。
    // 2026-11-30 全量闸门里出过一次「请求和线程都到了、窗口却没有」，当时分不清是没建成还是建了又被关。
    static inline std::atomic<int> createFailures{0};
    static inline std::atomic<unsigned long> lastCreateError{0};
    static inline std::atomic<int> lastLifetimeMs{-1};
    static inline std::atomic<int> lastCloseReason{0};
};
