#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// 设置窗口的页面模型（docs/设置界面重构设计.md）：条目表 → 连续页面布局、Scroll Spy、滚动目标、
// 控件几何、搜索匹配。纯算术、不依赖 OpenCV / Win32，单元测试直接测；绘制和输入在 Setting.h。
// 所有坐标都是逻辑像素：x 是窗口坐标，y 是「页面坐标」（内容页顶端为 0，窗口 y = 页面 y − 滚动量）。
namespace SettingsPage {
    // ---- 窗口骨架 --------------------------------------------------------
    inline constexpr int WIDTH = 900, HEIGHT = 640;
    inline constexpr int SIDEBAR = 224;            // 左栏宽
    inline constexpr int FOOTER = 56;              // 底部操作栏高（只在右侧内容区下方）
    inline constexpr int VIEW_HEIGHT = HEIGHT - FOOTER;
    inline constexpr int PAD_X = 32, PAD_TOP = 28, PAD_BOTTOM = 40;
    inline constexpr int SECTION_GAP = 40, TITLE_H = 28, TITLE_GAP = 12, CARD_GAP = 12;
    inline constexpr int CARD_X = SIDEBAR + PAD_X;
    inline constexpr int CARD_W = WIDTH - SIDEBAR - PAD_X * 2;   // 612
    inline constexpr int ROW_PAD = 16;             // 卡片内左右边距
    inline constexpr int ROW_H = 56, STACK_H = 92, KEY_ROW_H = 44, HEADER_H = 56;
    inline constexpr int CONTROL_H = 32, SEG_INLINE_W = 360;
    inline constexpr int JUMP_TOP = 8;             // 点左栏分类后标题离视口顶边的距离（维护者 2026-12-01：标题要顶到最上面，不要先空一行）
    inline constexpr int SPY_OFFSET = PAD_TOP + 12; // 分类标题到了视口顶部这么近就算进入该分类（点左栏后标题停在 JUMP_TOP 处，必须算进入）
    inline constexpr int WHEEL_STEP = 72;          // 一格滚轮的滚动量
    inline constexpr int SCROLLBAR_W = 8, SCROLLBAR_MARGIN = 6;

    struct Rect {
        int x = 0, y = 0, width = 0, height = 0;
        constexpr bool contains(int px, int py) const {
            return px >= x && px < x + width && py >= y && py < y + height;
        }
        constexpr int bottom() const { return y + height; }
        constexpr int right() const { return x + width; }
        constexpr int centerX() const { return x + width / 2; }
        constexpr int centerY() const { return y + height / 2; }
    };

    // ---- 分类 ------------------------------------------------------------
    enum class Section : int { General, Viewing, Motion, Display, Reading, Files, Association, Shortcuts, About, Count };
    inline constexpr int SECTION_COUNT = static_cast<int>(Section::Count);

    // 设置窗口对外的「入口」：F1/菜单/工具栏打开常规，F3 快捷键，F4 关于；关联页保留编号 1。
    inline constexpr Section sectionForEntry(int entry) {
        switch (entry) {
        case 1: return Section::Association;
        case 2: return Section::Shortcuts;
        case 3: return Section::About;
        default: return Section::General;
        }
    }

    // ---- 选项行 ----------------------------------------------------------
    // legacy：旧设置页「显示与交互」的第几行（0～29），或 100 + 旧「行为」复选框序号（0～5）。
    // 存储和副作用按 legacy 编号查（Setting.h），所以重新排版不碰任何存储字段。
    // 旧复选框 4「优先 1:1 显示」与「默认缩放规则 › 实际大小」是同一件事（互相改写），只保留后者。
    enum class Kind : uint8_t { Toggle, Segmented, Slider };
    struct OptionRow { int legacy; Section section; Kind kind; int options; };

    inline constexpr int CHECKBOX = 100;
    inline constexpr int PICKER_OPEN_PANEL = 200;   // 取色后打开颜色面板（存在取色自己的 ini，不在 4096 字节设置里）
    inline constexpr std::array<OptionRow, 36> OPTION_ROWS{ {
        // 常规
        { 2, Section::General, Kind::Segmented, 3 },          // 语言
        { 1, Section::General, Kind::Segmented, 3 },          // 主题
        { 12, Section::General, Kind::Segmented, 3 },         // 启动窗口形态
        { 4, Section::General, Kind::Segmented, 2 },          // 普通窗口尺寸
        { CHECKBOX + 5, Section::General, Kind::Toggle, 2 },  // 记住最后使用的显示器
        { 3, Section::General, Kind::Segmented, 2 },          // 鼠标右键
        { CHECKBOX + 2, Section::General, Kind::Toggle, 2 },  // 删除前提示
        { PICKER_OPEN_PANEL, Section::General, Kind::Toggle, 2 }, // 取色后打开颜色面板
        // 看图
        { 13, Section::Viewing, Kind::Segmented, 3 },         // 默认缩放规则
        { 15, Section::Viewing, Kind::Toggle, 2 },            // 适应时放大小图
        { 28, Section::Viewing, Kind::Segmented, 2 },         // 进入大窗口时
        { 14, Section::Viewing, Kind::Toggle, 2 },            // 锁定看图方式
        { 16, Section::Viewing, Kind::Toggle, 2 },            // 循环浏览图片
        { 17, Section::Viewing, Kind::Segmented, 3 },         // 图片缩放质量
        { CHECKBOX + 3, Section::Viewing, Kind::Toggle, 2 },  // ICC 色彩管理
        { 22, Section::Viewing, Kind::Segmented, 2 },         // 长图显示
        { 23, Section::Viewing, Kind::Toggle, 2 },            // 长图水平居中
        { 29, Section::Viewing, Kind::Segmented, 3 },         // 浏览变换记忆
        { 26, Section::Viewing, Kind::Toggle, 2 },            // 变换后提示保存
        // 动画与操作
        { 0, Section::Motion, Kind::Segmented, 3 },           // 切图动画
        { CHECKBOX + 0, Section::Motion, Kind::Toggle, 2 },   // 旋转动画
        { CHECKBOX + 1, Section::Motion, Kind::Toggle, 2 },   // 缩放动画
        { 5, Section::Motion, Kind::Segmented, 4 },           // 双击图片
        { 7, Section::Motion, Kind::Segmented, 2 },           // 拖动图片
        { 6, Section::Motion, Kind::Toggle, 2 },              // 两侧翻页箭头
        { 24, Section::Motion, Kind::Segmented, 3 },          // 右键拖动缩放
        { 25, Section::Motion, Kind::Slider, 20 },            // 右拖缩放灵敏度
        // 界面与信息
        { 27, Section::Display, Kind::Segmented, 2 },         // 图片信息样式
        { 8, Section::Display, Kind::Toggle, 2 },             // 信息面板直方图
        { 9, Section::Display, Kind::Segmented, 4 },          // 信息面板透明度
        { 11, Section::Display, Kind::Toggle, 2 },            // 全屏信息条
        { 18, Section::Display, Kind::Segmented, 3 },         // 动图控制栏
        { 10, Section::Display, Kind::Segmented, 2 },         // 实况自动播放
        // 连续阅读
        { 19, Section::Reading, Kind::Toggle, 2 },            // 连续阅读
        { 20, Section::Reading, Kind::Segmented, 2 },         // 阅读方向
        { 21, Section::Reading, Kind::Segmented, 2 },         // 每组页数
    } };
    inline constexpr int OPTION_ROW_COUNT = static_cast<int>(OPTION_ROWS.size());

    inline constexpr int optionRowIndex(int legacy) {
        for (int i = 0; i < OPTION_ROW_COUNT; ++i)
            if (OPTION_ROWS[i].legacy == legacy) return i;
        return -1;
    }

    // ---- 自定义块 --------------------------------------------------------
    enum class Block : uint8_t { Option, Editors, Targets, Association, Wheel, Keyboard, About };

    inline constexpr int MAX_EDITORS = 10;
    inline constexpr int KEYBOARD_ROWS = 37;
    inline constexpr int ASSOC_COLUMNS = 8, ASSOC_TAG_H = 30, ASSOC_GAP = 6;
    inline constexpr int ASSOC_TAG_W = (CARD_W - ROW_PAD * 2 - ASSOC_GAP * (ASSOC_COLUMNS - 1)) / ASSOC_COLUMNS;
    inline constexpr int ABOUT_H = 452;

    inline constexpr int editorsHeight(int editors) { return HEADER_H + std::max(editors, 1) * ROW_H + 40; }
    inline constexpr int targetsHeight() { return HEADER_H + 2 * ROW_H; }
    inline constexpr int associationRows(int extensions) {
        return std::max(1, (extensions + ASSOC_COLUMNS - 1) / ASSOC_COLUMNS);
    }
    // 卡片底下原来有两行说明（44），83 个格式时整段 602 高、比视口（584）还高，点左栏「文件关联」后
    // 底部四个按钮正好落在视口外（维护者 2026-12-01）。说明改成标题行里的「i」悬停提示，卡片缩到能整屏放下。
    inline constexpr int associationHeight(int extensions) {
        return HEADER_H + associationRows(extensions) * (ASSOC_TAG_H + ASSOC_GAP) - ASSOC_GAP + 16 + ROW_H;
    }
    inline constexpr int wheelHeight() { return HEADER_H + 4 * STACK_H; }
    inline constexpr int keyboardHeight() { return HEADER_H + KEYBOARD_ROWS * KEY_ROW_H + 44; }

    // ---- 布局 ------------------------------------------------------------
    struct Input {
        int editorCount = 0;
        int extensionCount = 0;
        // 分段控件放不下行内（选项多或文字长）时换到标签下方占满一行；由绘制层按当前语言量字决定。
        std::array<bool, OPTION_ROWS.size()> stacked{};
    };

    struct Placed {
        Block block;
        int index;          // Option：OPTION_ROWS 序号；其他块为 0
        Section section;
        Rect rect;          // 页面坐标
        bool firstInCard;   // 卡片里的第一行（上方不画分隔线）
    };

    struct Card { Section section; Rect rect; };

    struct Layout {
        std::vector<Placed> items;
        std::vector<Card> cards;
        std::array<int, SECTION_COUNT> sectionTop{};   // 分类标题顶边（页面坐标）
        int contentHeight = 0;
    };

    inline Layout build(const Input& input) {
        Layout layout;
        int y = PAD_TOP;
        auto openCard = [&](Section section, int height) {
            layout.cards.push_back({ section, { CARD_X, y, CARD_W, height } });
        };
        for (int s = 0; s < SECTION_COUNT; ++s) {
            const auto section = static_cast<Section>(s);
            if (s > 0) y += SECTION_GAP;
            layout.sectionTop[s] = y;
            y += TITLE_H + TITLE_GAP;
            auto custom = [&](Block block, int height) {
                openCard(section, height);
                layout.items.push_back({ block, 0, section, { CARD_X, y, CARD_W, height }, true });
                y += height;
            };
            switch (section) {
            case Section::Files:
                custom(Block::Editors, editorsHeight(std::clamp(input.editorCount, 0, MAX_EDITORS)));
                y += CARD_GAP;
                custom(Block::Targets, targetsHeight());
                break;
            case Section::Association: custom(Block::Association, associationHeight(input.extensionCount)); break;
            case Section::Shortcuts:
                custom(Block::Wheel, wheelHeight());
                y += CARD_GAP;
                custom(Block::Keyboard, keyboardHeight());
                break;
            case Section::About: custom(Block::About, ABOUT_H); break;
            default: {
                const int cardTop = y;
                bool first = true;
                for (int i = 0; i < OPTION_ROW_COUNT; ++i) {
                    if (OPTION_ROWS[i].section != section) continue;
                    const bool stacked = OPTION_ROWS[i].kind == Kind::Segmented && input.stacked[i];
                    const int h = stacked ? STACK_H : ROW_H;
                    layout.items.push_back({ Block::Option, i, section, { CARD_X, y, CARD_W, h }, first });
                    first = false;
                    y += h;
                }
                layout.cards.push_back({ section, { CARD_X, cardTop, CARD_W, y - cardTop } });
                break;
            }
            }
        }
        layout.contentHeight = y + PAD_BOTTOM;
        return layout;
    }

    inline int maxScroll(const Layout& layout) { return std::max(0, layout.contentHeight - VIEW_HEIGHT); }
    inline int clampScroll(const Layout& layout, int scroll) { return std::clamp(scroll, 0, maxScroll(layout)); }

    // Scroll Spy：标题已滚过视口顶部 SPY_OFFSET 的最后一个分类；滚到底时是最后一个分类
    // （最后几个分类高度不够一屏，否则永远轮不到它们高亮）。
    inline Section activeSection(const Layout& layout, int scroll) {
        if (maxScroll(layout) > 0 && scroll >= maxScroll(layout))
            return static_cast<Section>(SECTION_COUNT - 1);
        int active = 0;
        for (int s = 0; s < SECTION_COUNT; ++s)
            if (layout.sectionTop[s] <= scroll + SPY_OFFSET) active = s;
        return static_cast<Section>(active);
    }

    // 点左栏分类：让标题顶到视口最上面（只留 JUMP_TOP）。原来停在 PAD_TOP（28）处，看着像标题上面空了一行。
    inline int scrollTargetFor(const Layout& layout, Section section) {
        return clampScroll(layout, layout.sectionTop[static_cast<int>(section)] - JUMP_TOP);
    }

    // 让页面上一块区域完整可见所需的滚动量（已可见则不动）。
    inline int scrollToReveal(const Layout& layout, int scroll, const Rect& pageRect) {
        const int margin = 16;
        if (pageRect.y - margin < scroll) return clampScroll(layout, pageRect.y - margin);
        if (pageRect.bottom() + margin > scroll + VIEW_HEIGHT)
            return clampScroll(layout, pageRect.bottom() + margin - VIEW_HEIGHT);
        return scroll;
    }

    // ---- 左栏与底栏 ------------------------------------------------------
    inline constexpr Rect SEARCH{ 16, 16, SIDEBAR - 32, 36 };
    inline constexpr int NAV_TOP = 68, NAV_H = 36, NAV_GAP = 2, RESULT_H = 44, MAX_RESULTS = 11;
    inline constexpr Rect navItem(int index) { return { 12, NAV_TOP + index * (NAV_H + NAV_GAP), SIDEBAR - 24, NAV_H }; }
    inline constexpr Rect resultItem(int index) { return { 12, NAV_TOP + index * (RESULT_H + NAV_GAP), SIDEBAR - 24, RESULT_H }; }
    inline constexpr Rect FOOTER_RECT{ SIDEBAR, VIEW_HEIGHT, WIDTH - SIDEBAR, FOOTER };
    inline constexpr Rect DONE_BUTTON{ WIDTH - PAD_X - 104, VIEW_HEIGHT + 12, 104, 32 };
    inline constexpr Rect CONTENT_VIEW{ SIDEBAR, 0, WIDTH - SIDEBAR, VIEW_HEIGHT };
    inline constexpr Rect SCROLLBAR_TRACK{ WIDTH - SCROLLBAR_MARGIN - SCROLLBAR_W, 8, SCROLLBAR_W, VIEW_HEIGHT - 16 };
    inline constexpr Rect SCROLLBAR_HIT{ WIDTH - 20, 0, 20, VIEW_HEIGHT };

    inline int thumbHeight(const Layout& layout) {
        if (maxScroll(layout) == 0) return 0;
        return std::max(32, SCROLLBAR_TRACK.height * VIEW_HEIGHT / layout.contentHeight);
    }
    inline int thumbY(const Layout& layout, int scroll) {
        const int range = SCROLLBAR_TRACK.height - thumbHeight(layout);
        const int maximum = maxScroll(layout);
        return SCROLLBAR_TRACK.y + (maximum ? range * clampScroll(layout, scroll) / maximum : 0);
    }
    inline int scrollForThumb(const Layout& layout, int thumbTop) {
        const int range = SCROLLBAR_TRACK.height - thumbHeight(layout);
        if (range <= 0) return 0;
        return clampScroll(layout, (thumbTop - SCROLLBAR_TRACK.y) * maxScroll(layout) / range);
    }

    // ---- 控件几何（参数都是页面坐标里的行矩形）--------------------------------
    inline constexpr Rect toggleTrack(const Rect& row) {
        return { row.right() - ROW_PAD - 40, row.centerY() - 10, 40, 20 };
    }
    inline constexpr Rect segmentGroup(const Rect& row, bool stacked, int inlineWidth = SEG_INLINE_W) {
        return stacked ? Rect{ row.x + ROW_PAD, row.y + 46, row.width - ROW_PAD * 2, CONTROL_H } :
            Rect{ row.right() - ROW_PAD - inlineWidth, row.centerY() - CONTROL_H / 2, inlineWidth, CONTROL_H };
    }
    inline constexpr Rect segment(const Rect& group, int options, int index) {
        const int w = group.width / std::max(1, options);
        const int x = group.x + w * index;
        return { x, group.y, index == options - 1 ? group.right() - x : w, group.height };
    }
    inline constexpr int segmentAt(const Rect& group, int options, int px) {
        return std::clamp((px - group.x) * options / std::max(1, group.width), 0, options - 1);
    }
    inline constexpr Rect labelRect(const Rect& row, bool stacked) {
        return stacked ? Rect{ row.x + ROW_PAD, row.y + 12, row.width - ROW_PAD * 2, 24 } :
            Rect{ row.x + ROW_PAD, row.y, row.width - ROW_PAD * 2 - SEG_INLINE_W - 12, row.height };
    }
    inline constexpr Rect sliderTrack(const Rect& row) {
        return { row.right() - ROW_PAD - 64 - 280, row.centerY() - 2, 280, 4 };
    }
    inline constexpr Rect sliderValue(const Rect& row) { return { row.right() - ROW_PAD - 56, row.y, 56, row.height }; }
    inline constexpr int sliderKnobX(const Rect& track, int levels, int level) {
        return track.x + (levels > 1 ? track.width * std::clamp(level, 0, levels - 1) / (levels - 1) : 0);
    }
    inline constexpr int sliderLevelAt(const Rect& track, int levels, int px) {
        if (levels <= 1) return 0;
        const int t = std::clamp(px - track.x, 0, track.width);
        return std::clamp((t * (levels - 1) + track.width / 2) / track.width, 0, levels - 1);
    }

    // 卡片头：左侧标题，右侧可放一个控件
    inline constexpr Rect headerControl(const Rect& card, int width) {
        return { card.right() - ROW_PAD - width, card.y + (HEADER_H - CONTROL_H) / 2, width, CONTROL_H };
    }

    // 外部编辑器
    inline constexpr Rect editorRow(const Rect& card, int index) { return { card.x, card.y + HEADER_H + index * ROW_H, card.width, ROW_H }; }
    inline constexpr Rect editorName(const Rect& card, int index) {
        const Rect r = editorRow(card, index); return { r.x + ROW_PAD, r.y + 12, 168, CONTROL_H };
    }
    inline constexpr Rect editorPath(const Rect& card, int index) {
        const Rect r = editorRow(card, index); return { r.x + ROW_PAD + 176, r.y + 12, r.width - ROW_PAD * 2 - 176 - 40, CONTROL_H };
    }
    inline constexpr Rect editorRemove(const Rect& card, int index) {
        const Rect r = editorRow(card, index); return { r.right() - ROW_PAD - CONTROL_H, r.y + 12, CONTROL_H, CONTROL_H };
    }
    inline constexpr Rect editorAdd(const Rect& card) { return headerControl(card, 148); }

    // 复制 / 移动默认位置
    inline constexpr Rect targetRow(const Rect& card, int index) { return { card.x, card.y + HEADER_H + index * ROW_H, card.width, ROW_H }; }
    inline constexpr Rect targetPath(const Rect& card, int index) {
        const Rect r = targetRow(card, index); return { r.x + ROW_PAD + 88, r.y + 12, r.width - ROW_PAD * 2 - 88 - 80, CONTROL_H };
    }
    inline constexpr Rect targetChoose(const Rect& card, int index) {
        const Rect r = targetRow(card, index); return { r.right() - ROW_PAD - 72, r.y + 12, CONTROL_H, CONTROL_H };
    }
    inline constexpr Rect targetClear(const Rect& card, int index) {
        const Rect r = targetRow(card, index); return { r.right() - ROW_PAD - CONTROL_H, r.y + 12, CONTROL_H, CONTROL_H };
    }

    // 文件关联
    inline constexpr Rect associationFilter(const Rect& card) { return { card.x + ROW_PAD, card.y + 12, 260, CONTROL_H }; }
    inline constexpr Rect associationTag(const Rect& card, int index) {
        return { card.x + ROW_PAD + (index % ASSOC_COLUMNS) * (ASSOC_TAG_W + ASSOC_GAP),
                 card.y + HEADER_H + (index / ASSOC_COLUMNS) * (ASSOC_TAG_H + ASSOC_GAP), ASSOC_TAG_W, ASSOC_TAG_H };
    }
    // 筛选框右边的「i」：鼠标悬停显示关联说明（绿色单文件、移动后要重新关联、怎么移除关联）
    inline constexpr Rect associationInfo(const Rect& card) {
        const Rect f = associationFilter(card);
        return { f.right() + 10, f.y + (CONTROL_H - 20) / 2, 20, 20 };
    }
    // 悬停提示框：在「i」正下方、卡片内，盖在格式格子上面
    inline constexpr Rect associationTip(const Rect& card) {
        const Rect i = associationInfo(card);
        return { card.x + ROW_PAD, i.bottom() + 8, card.width - ROW_PAD * 2, 96 };
    }
    // 0 选择常用 / 1 全选 / 2 全不选（次按钮，左）；3 立即关联（主按钮，右）
    inline constexpr Rect associationButton(const Rect& card, int index) {
        const int y = card.bottom() - ROW_H + 12;
        if (index == 3) return { card.right() - ROW_PAD - 128, y, 128, CONTROL_H };
        return { card.x + ROW_PAD + index * 136, y, 128, CONTROL_H };   // 英文「Common formats」也放得下
    }

    // 滚轮方案
    inline constexpr Rect wheelMode(const Rect& card) { return headerControl(card, 240); }
    inline constexpr Rect wheelRow(const Rect& card, int index) { return { card.x, card.y + HEADER_H + index * STACK_H, card.width, STACK_H }; }

    // 键盘快捷键
    inline constexpr Rect keyboardReset(const Rect& card) { return headerControl(card, 112); }
    inline constexpr Rect keyboardRow(const Rect& card, int index) { return { card.x, card.y + HEADER_H + index * KEY_ROW_H, card.width, KEY_ROW_H }; }
    inline constexpr Rect keyCap(const Rect& card, int index) {
        const Rect r = keyboardRow(card, index); return { r.right() - ROW_PAD - 28 - 8 - 208, r.y + 8, 208, 28 };
    }
    inline constexpr Rect keyClear(const Rect& card, int index) {
        const Rect r = keyboardRow(card, index); return { r.right() - ROW_PAD - 28, r.y + 8, 28, 28 };
    }
    inline constexpr Rect keyboardFooter(const Rect& card) { return { card.x + ROW_PAD, card.bottom() - 44, card.width - ROW_PAD * 2, 44 }; }

    // 关于
    inline constexpr Rect aboutButton(const Rect& card, int index) {
        const int w = 168, gap = 12, total = w * 2 + gap;
        return { card.centerX() - total / 2 + index * (w + gap), card.bottom() - 24 - 36, w, 36 };
    }
    inline constexpr Rect aboutDonateLink(const Rect& card) { return { card.x + 40, card.y + 330, card.width - 80, 32 }; }
    inline constexpr int DONATE_QR = 220;
    inline constexpr Rect aboutQr(const Rect& card, int index) {
        const int gap = 40, total = DONATE_QR * 2 + gap;
        return { card.centerX() - total / 2 + index * (DONATE_QR + gap), card.y + 64, DONATE_QR, DONATE_QR };
    }

    // ---- 搜索 ------------------------------------------------------------
    // ASCII 不区分大小写；空格分开的每个词都要出现。中文直接按字节子串匹配（UTF-8 子串即字符子串）。
    inline std::string foldAscii(std::string_view text) {
        std::string out(text);
        for (auto& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return out;
    }
    inline bool matches(std::string_view haystack, std::string_view query) {
        const std::string h = foldAscii(haystack), q = foldAscii(query);
        bool any = false;
        std::size_t start = 0;
        while (start <= q.size()) {
            const std::size_t end = std::min(q.find(' ', start), q.size());
            if (end > start) {
                any = true;
                if (h.find(q.substr(start, end - start)) == std::string::npos) return false;
            }
            start = end + 1;
        }
        return any;
    }
}
