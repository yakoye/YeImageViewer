#pragma once

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <opencv2/imgproc.hpp>

#include "ConfigFile.h"
#include "ImageHistogram.h"
#include "ImageInfoPresentation.h"
#include "SettingsTheme.h"
#include "SoftShapes.h"
#include "UiFontPolicy.h"
#include "UiLanguage.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "Dwmapi.lib")

// 图片信息面板：独立的浮动小窗口（维护者 2026-12-01，交互参考 QuickView）。
//
//   · 标题栏可拖动，可以拖到主窗口外面；位置记在配置文本区（infoPanel.pos=x,y），下次还在那儿。
//   · 每一行整行可点：悬停浅底 + 手形光标，点一下复制这一行的值，底部弹「已复制：…」1.6 秒后消失；
//     不加复制小图标。「文件名」那一行复制完整路径。
//   · 标题右边的复制图标复制全部信息（「标签: 值」逐行）。
//   · 不透明底（设置窗口那套令牌：浅色白卡片、深色 #2B2B2B），圆角 8，不再压在照片上半透明。
//   · 主窗口拥有它（owned popup）：跟着主窗口最小化、关闭；不抢键盘焦点（WS_EX_NOACTIVATE），
//     看图的快捷键照常好用。
//
// 布局、命中、复制文本、位置钳制和配置读写都是纯函数（InfoPanelLayout），单元测试直接调。
namespace InfoPanelLayout {

inline constexpr int WIDTH = 340;          // 逻辑像素
inline constexpr int HEADER = 44;
inline constexpr int PADDING = 16;
inline constexpr int LABEL = 76;           // 放得下四个汉字（14 号字 56）再留余量
inline constexpr int GAP = 12;             // 标签列和值列之间
inline constexpr int SECTION = 30;
inline constexpr int ROW_PAD = 7;
inline constexpr int ROW_INSET = 6;        // 悬停底比内容两边各宽出这么多
inline constexpr int BUTTON = 28;
inline constexpr int HISTOGRAM = 96;
inline constexpr int TOAST_HEIGHT = 30;
inline constexpr int RADIUS = SettingsTheme::RADIUS_CARD;
inline constexpr int FONT = SettingsTheme::FONT_BODY;
inline constexpr int FONT_SECTION = SettingsTheme::FONT_SMALL;
inline constexpr int MIN_VISIBLE = 48;     // 拖到屏幕边上时，至少留这么宽的标题栏在屏幕里
inline constexpr UINT TOAST_MS = 1600;

constexpr int scaled(int logical, int dpi) { return (logical * dpi + 48) / 96; }

struct Entry {
    std::wstring label;
    std::wstring value;
    std::wstring copy;      // 点这一行复制什么；空 = 复制 value
};
struct Section {
    std::wstring title;
    std::vector<Entry> entries;
    bool histogram = false; // 这一节画直方图，不列行
};
struct Content {
    std::wstring title;
    std::vector<Section> sections;
    ImageHistogram::Bins histogram;
};

inline std::wstring wide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(std::max(0, length)), L'\0');
    if (length > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(), length);
    return result;
}

inline const std::wstring& copyTextOf(const Entry& entry) { return entry.copy.empty() ? entry.value : entry.copy; }

// 由信息模型拼出面板内容。fullPath 是当前图片的完整路径：「文件名」那一行点一下复制它。
inline Content fromModel(const ImageInfoPresentation::Model& model, uint32_t language,
    std::wstring_view fullPath, const ImageHistogram::Bins* histogram) {
    Content content;
    content.title = wide(UiLanguage::pick(language, "图像信息", "Image information", "影像資訊"));
    Section basic{ wide(UiLanguage::pick(language, "基本信息", "Basic", "基本資訊")), {}, false };
    const std::string nameLabel = UiLanguage::pick(language, "文件名", "Name", "檔案名稱");
    for (const auto& row : model.basic) {
        Entry entry{ wide(row.label), wide(row.value), {} };
        if (row.label == nameLabel && !fullPath.empty()) entry.copy = std::wstring(fullPath);
        basic.entries.push_back(std::move(entry));
    }
    if (!model.fileDate.empty())
        basic.entries.push_back({ wide(UiLanguage::pick(language, "修改时间", "Modified", "修改時間")), wide(model.fileDate), {} });
    if (!basic.entries.empty()) content.sections.push_back(std::move(basic));
    if (histogram && !histogram->empty()) {
        content.sections.push_back({ wide(UiLanguage::pick(language, "直方图", "Histogram", "直方圖")), {}, true });
        content.histogram = *histogram;
    }
    if (!model.details.empty()) {
        Section details{ wide(UiLanguage::pick(language, "照片信息", "Photo metadata", "照片資訊")), {}, false };
        for (const auto& row : model.details) details.entries.push_back({ wide(row.label), wide(row.value), {} });
        content.sections.push_back(std::move(details));
    }
    return content;
}

// 「复制全部」：标签: 值 逐行，各节之间空一行；直方图那一节没有文字，跳过。
inline std::wstring copyAllText(const Content& content) {
    std::wstring text;
    for (const auto& section : content.sections) {
        if (section.entries.empty()) continue;
        if (!text.empty()) text += L"\r\n";
        for (const auto& entry : section.entries) {
            text += entry.label; text += L": "; text += entry.value; text += L"\r\n";
        }
    }
    return text;
}

// 竖向堆叠：每一节 = 节标题 + 若干行（或一块直方图）。rowHeights 按 Content 里所有行的出现顺序给。
struct Item {
    enum class Kind { Section, Row, Histogram } kind = Kind::Row;
    int section = 0, entry = -1;
    int y = 0, height = 0;    // 内容坐标（不含标题栏、不减滚动）
};
inline std::vector<Item> stack(const Content& content, const std::vector<int>& rowHeights, int dpi) {
    std::vector<Item> items;
    int y = 0; std::size_t row = 0;
    for (int s = 0; s < static_cast<int>(content.sections.size()); ++s) {
        const auto& section = content.sections[s];
        items.push_back({ Item::Kind::Section, s, -1, y, scaled(SECTION, dpi) });
        y += scaled(SECTION, dpi);
        if (section.histogram) {
            items.push_back({ Item::Kind::Histogram, s, -1, y, scaled(HISTOGRAM, dpi) });
            y += scaled(HISTOGRAM, dpi) + scaled(8, dpi);
            continue;
        }
        for (int e = 0; e < static_cast<int>(section.entries.size()); ++e) {
            const int h = row < rowHeights.size() ? rowHeights[row] : scaled(FONT + ROW_PAD * 2 + 6, dpi);
            ++row;
            items.push_back({ Item::Kind::Row, s, e, y, h });
            y += h;
        }
        y += scaled(4, dpi);
    }
    return items;
}
inline int contentHeight(const std::vector<Item>& items, int dpi) {
    if (items.empty()) return 0;
    const auto& last = items.back();
    return last.y + last.height + scaled(PADDING / 2, dpi);
}

// 标题栏上的两个按钮（客户区坐标）：最右关闭，左边挨着复制全部
inline RECT closeButton(int width, int dpi) {
    const int b = scaled(BUTTON, dpi), top = (scaled(HEADER, dpi) - b) / 2, right = width - scaled(10, dpi);
    return { right - b, top, right, top + b };
}
inline RECT copyAllButton(int width, int dpi) {
    const RECT close = closeButton(width, dpi);
    const int b = close.right - close.left;
    return { close.left - scaled(4, dpi) - b, close.top, close.left - scaled(4, dpi), close.bottom };
}

struct Hit {
    enum class Kind { None, Caption, Close, CopyAll, Row } kind = Kind::None;
    int item = -1;   // Kind::Row 时是 items 的下标
};
inline bool inside(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
inline Hit hitTest(const std::vector<Item>& items, int width, int height, int dpi, int scroll, int x, int y) {
    if (x < 0 || y < 0 || x >= width || y >= height) return {};
    if (inside(closeButton(width, dpi), x, y)) return { Hit::Kind::Close };
    if (inside(copyAllButton(width, dpi), x, y)) return { Hit::Kind::CopyAll };
    const int header = scaled(HEADER, dpi);
    if (y < header) return { Hit::Kind::Caption };
    const int cy = y - header + scroll;
    const int inset = scaled(PADDING - ROW_INSET, dpi);
    if (x < inset || x >= width - inset) return {};
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const auto& item = items[i];
        if (item.kind == Item::Kind::Row && cy >= item.y && cy < item.y + item.height) return { Hit::Kind::Row, i };
    }
    return {};
}

inline int clampScroll(int scroll, int content, int viewport) { return std::clamp(scroll, 0, std::max(0, content - viewport)); }

// 窗口放在哪：不强求整个在屏幕里（用户可以故意把它挂在屏幕边上），只保证标题栏至少露出
// MIN_VISIBLE 宽、顶边不跑出工作区上沿、标题栏不沉到工作区下沿以下——总能抓住拖回来。
inline RECT clampToWorkArea(RECT window, const RECT& work, int dpi) {
    const int w = window.right - window.left, h = window.bottom - window.top;
    const int keep = std::min(w, scaled(MIN_VISIBLE, dpi));
    const int x = std::clamp<int>(window.left, work.left - (w - keep), std::max<int>(work.left - (w - keep), work.right - keep));
    const int y = std::clamp<int>(window.top, work.top, std::max<int>(work.top, work.bottom - scaled(HEADER, dpi)));
    return { x, y, x + w, y + h };
}

// 配置：infoPanel.pos=x,y（屏幕坐标）
inline constexpr std::string_view POSITION_KEY = "infoPanel.pos";
inline bool isMine(std::string_view key) { return key.starts_with("infoPanel."); }
inline std::optional<POINT> parsePosition(std::string_view value) {
    const auto comma = value.find(',');
    if (comma == std::string_view::npos) return std::nullopt;
    int x = 0, y = 0;
    const auto a = value.substr(0, comma), b = value.substr(comma + 1);
    const auto rx = std::from_chars(a.data(), a.data() + a.size(), x);
    const auto ry = std::from_chars(b.data(), b.data() + b.size(), y);
    if (rx.ec != std::errc{} || rx.ptr != a.data() + a.size() || ry.ec != std::errc{} || ry.ptr != b.data() + b.size()) return std::nullopt;
    if (x < -100000 || x > 100000 || y < -100000 || y > 100000) return std::nullopt;
    return POINT{ x, y };
}
inline std::optional<POINT> loadPosition(const std::wstring& path) {
    if (path.empty()) return std::nullopt;
    for (const auto& line : ConfigFile::readLines(path))
        if (ConfigFile::keyOf(line) == POSITION_KEY) return parsePosition(ConfigFile::valueOf(line));
    return std::nullopt;
}
inline bool savePosition(const std::wstring& path, POINT position) {
    if (path.empty()) return false;
    auto lines = ConfigFile::foreignLines(ConfigFile::readLines(path), isMine);
    lines.push_back(std::string(POSITION_KEY) + "=" + std::to_string(position.x) + "," + std::to_string(position.y));
    return ConfigFile::writeLines(path, lines);
}

// 提示里值太长时只露前面一截
inline std::wstring toastText(std::wstring_view prefix, std::wstring_view value, std::size_t keep = 28) {
    std::wstring shown(value.substr(0, std::min(value.size(), keep)));
    for (auto& c : shown) if (c == L'\r' || c == L'\n') c = L' ';
    if (value.size() > keep) shown += L"…";
    return std::wstring(prefix) + shown;
}

}

class InfoPanelWindow {
public:
    using Content = InfoPanelLayout::Content;
    std::function<void()> onClosed;   // 用户点了关闭按钮

    InfoPanelWindow() = default;
    InfoPanelWindow(const InfoPanelWindow&) = delete;
    InfoPanelWindow& operator=(const InfoPanelWindow&) = delete;
    ~InfoPanelWindow() { destroy(); }

    void setConfigPath(std::wstring path) { configPath_ = std::move(path); }

    // 显示（第一次会建窗口）。content 为空表示内容没变，只确保可见。
    void show(HWND owner, uint32_t language, bool dark, const Content* content) {
        const bool languageChanged = language != language_;
        language_ = language;
        if (window_ && languageChanged) makeFonts();
        const bool themeChanged = dark != dark_;
        dark_ = dark;
        if (!window_ && !create(owner)) return;
        if (content) { content_ = *content; scroll_ = 0; hover_ = pressed_ = -1; }
        if (content || themeChanged || languageChanged || !IsWindowVisible(window_)) {
            applyTheme();
            relayout(!IsWindowVisible(window_));
        }
        if (!IsWindowVisible(window_)) ShowWindow(window_, SW_SHOWNOACTIVATE);
    }
    void hide() {
        if (window_ && IsWindowVisible(window_)) { endToast(); ShowWindow(window_, SW_HIDE); }
    }
    bool visible() const { return window_ && IsWindowVisible(window_); }
    HWND handle() const { return window_; }
    void destroy() { if (window_) { DestroyWindow(window_); window_ = nullptr; } releaseFonts(); }

    // 测试 / 探针用
    int dpi() const { return dpi_; }
    const std::vector<InfoPanelLayout::Item>& items() const { return items_; }
    const Content& content() const { return content_; }
    int copies() const { return copies_; }
    const std::wstring& lastCopied() const { return lastCopied_; }

    // 不建窗口，把面板画进一张 BGRA 图（单元测试 / 截图核对用）
    cv::Mat renderOffscreen(const Content& content, bool dark, int dpi, uint32_t language = 0, int height = 0) {
        content_ = content; dark_ = dark; dpi_ = dpi; scroll_ = 0; language_ = language;
        makeFonts();
        measure();
        width_ = InfoPanelLayout::scaled(InfoPanelLayout::WIDTH, dpi_);
        height_ = height > 0 ? height : InfoPanelLayout::scaled(InfoPanelLayout::HEADER, dpi_) + contentHeight_;
        SoftShapes::Canvas canvas(width_, height_);
        paintInto(canvas);
        // GDI 写字不管 alpha（文字像素的 alpha 会是 0），窗口里 BitBlt 不看 alpha 没影响；存图前补成不透明
        cv::Mat opaque;
        cv::cvtColor(canvas.mat, opaque, cv::COLOR_BGRA2BGR);
        cv::cvtColor(opaque, opaque, cv::COLOR_BGR2BGRA);
        return opaque;
    }

private:
    static constexpr const wchar_t* CLASS_NAME = L"HuabangImageInfoPanel";
    static constexpr UINT_PTR TOAST_TIMER = 1;

    HWND window_ = nullptr, owner_ = nullptr;
    std::wstring configPath_;
    Content content_;
    uint32_t language_ = 0;
    bool dark_ = false;
    int dpi_ = 96, width_ = 340, height_ = 200;
    int scroll_ = 0, contentHeight_ = 0;
    int hover_ = -1, pressed_ = -1;   // items_ 下标；-2 关闭，-3 复制全部
    bool tracking_ = false;
    std::vector<int> rowHeights_;
    std::vector<InfoPanelLayout::Item> items_;
    HFONT font_ = nullptr, bold_ = nullptr, section_ = nullptr;
    std::wstring toast_;
    int copies_ = 0;
    std::wstring lastCopied_;

    const SettingsTheme::Colors& theme() const { return SettingsTheme::get(dark_); }
    int s(int logical) const { return InfoPanelLayout::scaled(logical, dpi_); }
    const wchar_t* pick(const wchar_t* zh, const wchar_t* en, const wchar_t* tw) const { return UiLanguage::pick(language_, zh, en, tw); }

    bool create(HWND owner) {
        owner_ = owner;
        WNDCLASSEXW wc{ sizeof(wc) };
        if (!GetClassInfoExW(GetModuleHandleW(nullptr), CLASS_NAME, &wc)) {
            wc = { sizeof(wc) };
            wc.style = CS_DROPSHADOW;
            wc.lpfnWndProc = &InfoPanelWindow::proc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = CLASS_NAME;
            RegisterClassExW(&wc);
        }
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, CLASS_NAME, L"Image information · Huabang",
            WS_POPUP | WS_CLIPCHILDREN, 0, 0, 10, 10, owner, nullptr, GetModuleHandleW(nullptr), this);
        if (!window_) return false;
        dpi_ = static_cast<int>(GetDpiForWindow(owner ? owner : window_));
        const DWORD round = 2;   // DWMWCP_ROUND：Windows 11 上由系统画圆角 + 阴影
        roundedBySystem_ = SUCCEEDED(DwmSetWindowAttribute(window_, 33, &round, sizeof(round)));
        makeFonts();
        return true;
    }
    bool roundedBySystem_ = false;

    void applyTheme() {
        if (!window_) return;
        const BOOL useDark = dark_;
        DwmSetWindowAttribute(window_, 20, &useDark, sizeof(useDark));
        const COLORREF border = SoftShapes::colorref(theme().cardBorder);
        DwmSetWindowAttribute(window_, 34, &border, sizeof(border));   // DWMWA_BORDER_COLOR
        SetWindowTextW(window_, pick(L"图像信息 · Huabang", L"Image information · Huabang", L"影像資訊 · Huabang"));
    }

    void releaseFonts() {
        for (HFONT* f : { &font_, &bold_, &section_ }) if (*f) { DeleteObject(*f); *f = nullptr; }
    }
    void makeFonts() {
        releaseFonts();
        const bool chinese = language_ != 1;
        const auto make = [this](int size, int weight, const wchar_t* face) {
            return CreateFontW(-s(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
        };
        font_ = make(InfoPanelLayout::FONT, UiFontPolicy::REGULAR, UiFontPolicy::LATIN_FACE);
        const auto boldChoice = UiFontPolicy::chooseForLanguage(chinese, 600);
        bold_ = make(InfoPanelLayout::FONT, boldChoice.weight, boldChoice.face);
        section_ = make(InfoPanelLayout::FONT_SECTION, boldChoice.weight, boldChoice.face);
    }

    int valueLeft() const { return s(InfoPanelLayout::PADDING + InfoPanelLayout::LABEL + InfoPanelLayout::GAP); }
    int valueWidth() const { return std::max(s(40), width_ - valueLeft() - s(InfoPanelLayout::PADDING)); }

    // 按实际字体量每一行要几行高（长路径、实例 ID 会折行）
    void measure() {
        width_ = s(InfoPanelLayout::WIDTH);
        rowHeights_.clear();
        HDC dc = CreateCompatibleDC(nullptr);
        HGDIOBJ old = SelectObject(dc, font_);
        TEXTMETRICW metric{}; GetTextMetricsW(dc, &metric);
        const int line = metric.tmHeight;
        for (const auto& section : content_.sections) {
            for (const auto& entry : section.entries) {
                RECT r{ 0, 0, valueWidth(), 0 };
                DrawTextW(dc, entry.value.c_str(), static_cast<int>(entry.value.size()), &r,
                    DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
                RECT l{ 0, 0, s(InfoPanelLayout::LABEL), 0 };
                DrawTextW(dc, entry.label.c_str(), static_cast<int>(entry.label.size()), &l,
                    DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
                const int textHeight = std::max({ line, static_cast<int>(r.bottom - r.top), static_cast<int>(l.bottom - l.top) });
                rowHeights_.push_back(textHeight + s(InfoPanelLayout::ROW_PAD) * 2);
            }
        }
        SelectObject(dc, old); DeleteDC(dc);
        items_ = InfoPanelLayout::stack(content_, rowHeights_, dpi_);
        contentHeight_ = InfoPanelLayout::contentHeight(items_, dpi_);
    }

    RECT workAreaFor(const RECT& r) const {
        MONITORINFO info{ sizeof(info) };
        GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &info);
        return info.rcWork;
    }

    // 定尺寸和位置。firstShow：还没显示过 → 用记住的位置，没有就放到主窗口右上角
    void relayout(bool firstShow) {
        measure();
        RECT current{}; GetWindowRect(window_, &current);
        POINT origin{ current.left, current.top };
        if (firstShow && !placedOnce_) {
            placedOnce_ = true;
            if (const auto saved = InfoPanelLayout::loadPosition(configPath_)) origin = *saved;
            else {
                RECT client{}; GetClientRect(owner_, &client);
                POINT topRight{ client.right, client.top }; ClientToScreen(owner_, &topRight);
                origin = { topRight.x - width_ - s(16), topRight.y + s(56) };
            }
        }
        RECT probe{ origin.x, origin.y, origin.x + width_, origin.y + s(100) };
        const RECT work = workAreaFor(probe);
        const int maxHeight = std::max(s(160), static_cast<int>((work.bottom - work.top) * 85 / 100));
        height_ = std::min(maxHeight, s(InfoPanelLayout::HEADER) + contentHeight_);
        const RECT placed = InfoPanelLayout::clampToWorkArea({ origin.x, origin.y, origin.x + width_, origin.y + height_ }, work, dpi_);
        scroll_ = InfoPanelLayout::clampScroll(scroll_, contentHeight_, viewport());
        SetWindowPos(window_, nullptr, placed.left, placed.top, width_, height_, SWP_NOZORDER | SWP_NOACTIVATE);
        if (!roundedBySystem_) {   // Windows 10：自己裁圆角
            HRGN region = CreateRoundRectRgn(0, 0, width_ + 1, height_ + 1, s(InfoPanelLayout::RADIUS) * 2, s(InfoPanelLayout::RADIUS) * 2);
            SetWindowRgn(window_, region, TRUE);
        }
        InvalidateRect(window_, nullptr, FALSE);
    }
    bool placedOnce_ = false;

    int viewport() const { return std::max(0, height_ - s(InfoPanelLayout::HEADER)); }

    void copyText(const std::wstring& text, const std::wstring& toast) {
        bool ok = false;
        for (int attempt = 0; attempt < 5 && !ok; ++attempt) {
            if (OpenClipboard(window_)) {
                const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
                if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
                    if (void* p = GlobalLock(memory)) {
                        memcpy(p, text.c_str(), bytes); GlobalUnlock(memory);
                        ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
                    }
                    if (!ok) GlobalFree(memory);
                }
                CloseClipboard();
            }
            if (!ok) Sleep(15);
        }
        if (ok) { ++copies_; lastCopied_ = text; }
        toast_ = ok ? toast : std::wstring(pick(L"复制失败：剪贴板被占用", L"Copy failed: clipboard busy", L"複製失敗：剪貼簿被占用"));
        SetTimer(window_, TOAST_TIMER, InfoPanelLayout::TOAST_MS, nullptr);
        InvalidateRect(window_, nullptr, FALSE);
    }
    void endToast() { if (window_) KillTimer(window_, TOAST_TIMER); toast_.clear(); }

    void activate(const InfoPanelLayout::Hit& hit) {
        using K = InfoPanelLayout::Hit::Kind;
        if (hit.kind == K::Close) {
            hide();
            if (onClosed) onClosed();
        } else if (hit.kind == K::CopyAll) {
            copyText(InfoPanelLayout::copyAllText(content_), pick(L"已复制全部信息", L"Copied all information", L"已複製全部資訊"));
        } else if (hit.kind == K::Row) {
            const auto& item = items_[hit.item];
            const auto& entry = content_.sections[item.section].entries[item.entry];
            const auto& text = InfoPanelLayout::copyTextOf(entry);
            copyText(text, InfoPanelLayout::toastText(pick(L"已复制：", L"Copied: ", L"已複製："), text));
        }
    }
    static int hoverKey(const InfoPanelLayout::Hit& hit) {
        using K = InfoPanelLayout::Hit::Kind;
        return hit.kind == K::Row ? hit.item : hit.kind == K::Close ? -2 : hit.kind == K::CopyAll ? -3 : -1;
    }
    InfoPanelLayout::Hit hitAt(int x, int y) const {
        return InfoPanelLayout::hitTest(items_, width_, height_, dpi_, scroll_, x, y);
    }

    // ---------- 绘制 ----------
    void text(HDC dc, HFONT font, const std::wstring& value, RECT r, uint32_t color, UINT flags) const {
        SelectObject(dc, font);
        SetTextColor(dc, SoftShapes::colorref(color));
        DrawTextW(dc, value.c_str(), static_cast<int>(value.size()), &r, flags | DT_NOPREFIX);
    }
    static void line(cv::Mat& m, int x0, int y0, int x1, int y1, uint32_t color, int thickness) {
        cv::line(m, { x0, y0 }, { x1, y1 }, SoftShapes::scalar(color), thickness, cv::LINE_AA);
    }

    void drawCopyIcon(cv::Mat& m, const RECT& r, uint32_t color) const {
        const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, k = s(5), t = std::max(1, s(1));
        // 两张叠着的纸：后面一张只露出左上两条边
        cv::rectangle(m, cv::Rect(cx - k + s(2), cy - k + s(2), k * 2 - s(1), k * 2 - s(1)), SoftShapes::scalar(color), t, cv::LINE_AA);
        line(m, cx - k - s(1), cy + k - s(2), cx - k - s(1), cy - k - s(1), color, t);
        line(m, cx - k - s(1), cy - k - s(1), cx + k - s(2), cy - k - s(1), color, t);
    }
    void drawCloseIcon(cv::Mat& m, const RECT& r, uint32_t color) const {
        const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, k = s(5), t = std::max(1, s(1));
        line(m, cx - k, cy - k, cx + k, cy + k, color, t);
        line(m, cx + k, cy - k, cx - k, cy + k, color, t);
    }

    void drawHistogram(cv::Mat& m, const cv::Rect& area) const {
        const cv::Rect clipped = area & cv::Rect(0, 0, m.cols, m.rows);
        if (clipped.width <= 8 || clipped.height <= 8 || content_.histogram.empty()) return;
        const auto& t = theme();
        SoftShapes::fillRounded(m, area, t.control, s(SettingsTheme::RADIUS_CONTROL));
        const int inset = s(4);
        const cv::Rect plot{ area.x + inset, area.y + inset, area.width - inset * 2, area.height - inset * 2 };
        struct Curve { const std::array<uint32_t, ImageHistogram::HISTOGRAM_BINS>* bins; uint32_t color; };
        const Curve curves[]{ { &content_.histogram.luma, dark_ ? 0x66D0D0D0u : 0x55303030u },
            { &content_.histogram.blue, 0x995A8CFFu }, { &content_.histogram.green, 0x995ACD5Au }, { &content_.histogram.red, 0x99FF5A5Au } };
        for (const auto& curve : curves) {
            const auto heights = ImageHistogram::normalize(*curve.bins, plot.height);
            const auto columns = ImageHistogram::resampleToWidth(heights, plot.width);
            const auto color = SoftShapes::scalar(curve.color | 0xFF000000u);
            const double cover = (curve.color >> 24) / 255.0;
            for (int x = 0; x < plot.width; ++x) {
                const int bar = std::clamp(columns[x], 0, plot.height);
                for (int y = plot.height - bar; y < plot.height; ++y) {
                    const int px = plot.x + x, py = plot.y + y;
                    if (px >= 0 && py >= 0 && px < m.cols && py < m.rows) SoftShapes::blend(m, px, py, color, cover);
                }
            }
        }
    }

    void paintInto(SoftShapes::Canvas& canvas) {
        const auto& t = theme();
        cv::Mat& m = canvas.mat;
        HDC dc = canvas.dc();
        const int header = s(InfoPanelLayout::HEADER), pad = s(InfoPanelLayout::PADDING);
        canvas.clear(t.card);
        if (!roundedBySystem_ || !window_)   // 自己裁圆角时补一圈描边（Windows 11 上描边由 DWM 画）
            SoftShapes::fillOutlined(m, { 0, 0, width_, height_ }, t.card, t.cardBorder, s(InfoPanelLayout::RADIUS), std::max(1, s(1)));

        // 内容区：行底（悬停 / 按下）、分隔线、直方图
        const int inset = s(InfoPanelLayout::PADDING - InfoPanelLayout::ROW_INSET);
        for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
            const auto& item = items_[i];
            const int top = header + item.y - scroll_;
            if (top + item.height <= header || top >= height_) continue;
            if (item.kind == InfoPanelLayout::Item::Kind::Row && (i == hover_ || i == pressed_)) {
                SoftShapes::fillRounded(m, { inset, top + s(1), width_ - inset * 2, item.height - s(2) },
                    i == pressed_ ? t.pressed : t.hover, s(SettingsTheme::RADIUS_CONTROL));
            } else if (item.kind == InfoPanelLayout::Item::Kind::Histogram) {
                drawHistogram(m, { pad, top, width_ - pad * 2, item.height });
            }
            if (item.kind == InfoPanelLayout::Item::Kind::Row) {
                const bool lastInSection = item.entry + 1 == static_cast<int>(content_.sections[item.section].entries.size());
                if (!lastInSection && i != hover_ && i + 1 != hover_ && i != pressed_ && i + 1 != pressed_) {
                    const int y = top + item.height - 1;
                    if (y >= header && y < height_) cv::line(m, { pad, y }, { width_ - pad, y }, SoftShapes::scalar(t.divider), 1);
                }
            }
        }
        // 滚动条
        const int view = height_ - header;
        if (contentHeight_ > view && view > 0) {
            const int thumb = std::max(s(28), view * view / contentHeight_);
            const int y = header + (view - thumb) * scroll_ / std::max(1, contentHeight_ - view);
            SoftShapes::fillRounded(m, { width_ - s(7), y + s(2), s(3), thumb - s(4) }, t.scrollThumb, s(2));
        }
        // 标题栏：按钮悬停底 + 图标 + 分隔线
        const RECT close = InfoPanelLayout::closeButton(width_, dpi_), copy = InfoPanelLayout::copyAllButton(width_, dpi_);
        for (const auto& [r, key] : { std::pair{ close, -2 }, std::pair{ copy, -3 } }) {
            if (hover_ == key || pressed_ == key)
                SoftShapes::fillRounded(m, { r.left, r.top, r.right - r.left, r.bottom - r.top },
                    pressed_ == key ? t.pressed : t.hover, s(SettingsTheme::RADIUS_CONTROL));
        }
        drawCopyIcon(m, copy, hover_ == -3 ? t.accent : t.textMuted);
        drawCloseIcon(m, close, hover_ == -2 ? t.danger : t.textMuted);
        cv::line(m, { 0, header - 1 }, { width_, header - 1 }, SoftShapes::scalar(t.divider), 1);

        // 文字（GDI，ClearType）
        canvas.flush();
        SetBkMode(dc, TRANSPARENT);
        IntersectClipRect(dc, 0, header, width_, height_);
        for (const auto& item : items_) {
            const int top = header + item.y - scroll_;
            if (top + item.height <= header || top >= height_) continue;
            const auto& section = content_.sections[item.section];
            if (item.kind == InfoPanelLayout::Item::Kind::Section) {
                text(dc, section_, section.title, { pad, top, width_ - pad, top + item.height }, t.accent, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
            } else if (item.kind == InfoPanelLayout::Item::Kind::Row) {
                const auto& entry = section.entries[item.entry];
                const int rowPad = s(InfoPanelLayout::ROW_PAD);
                text(dc, font_, entry.label, { pad, top + rowPad, pad + s(InfoPanelLayout::LABEL), top + item.height }, t.textMuted, DT_WORDBREAK | DT_EDITCONTROL | DT_LEFT);
                text(dc, font_, entry.value, { valueLeft(), top + rowPad, valueLeft() + valueWidth(), top + item.height }, t.text, DT_WORDBREAK | DT_EDITCONTROL | DT_LEFT);
            }
        }
        SelectClipRgn(dc, nullptr);
        text(dc, bold_, content_.title, { pad, 0, copy.left - s(8), header }, t.text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

        // 复制反馈：底部居中一枚药丸，强调色底
        if (!toast_.empty()) {
            GdiFlush();
            SelectObject(dc, font_);
            SIZE size{}; GetTextExtentPoint32W(dc, toast_.c_str(), static_cast<int>(toast_.size()), &size);
            const int w = std::min(width_ - s(24), static_cast<int>(size.cx) + s(28)), h = s(InfoPanelLayout::TOAST_HEIGHT);
            const cv::Rect pill{ (width_ - w) / 2, height_ - h - s(12), w, h };
            SoftShapes::fillRounded(m, pill, t.accent, h / 2);
            GdiFlush();
            text(dc, font_, toast_, { pill.x + s(12), pill.y, pill.x + pill.width - s(12), pill.y + pill.height }, t.onAccent,
                DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
        }
        canvas.flush();
    }

    void paint() {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window_, &ps);
        RECT client{}; GetClientRect(window_, &client);
        width_ = client.right; height_ = client.bottom;
        SoftShapes::Canvas canvas(width_, height_);
        if (canvas.valid()) { paintInto(canvas); canvas.blit(dc, 0, 0); }
        EndPaint(window_, &ps);
    }

    void setHover(int key) {
        if (key == hover_) return;
        hover_ = key;
        InvalidateRect(window_, nullptr, FALSE);
    }

    LRESULT handle(UINT message, WPARAM w, LPARAM l) {
        switch (message) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paint(); return 0;
        case WM_NCHITTEST: {
            POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ScreenToClient(window_, &p);
            return hitAt(p.x, p.y).kind == InfoPanelLayout::Hit::Kind::Caption ? HTCAPTION : HTCLIENT;
        }
        case WM_NCLBUTTONDBLCLK: if (w == HTCAPTION) return 0; break;   // 双击标题栏不最大化
        case WM_NCRBUTTONUP: if (w == HTCAPTION) return 0; break;       // 不弹系统菜单
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                POINT p{}; GetCursorPos(&p); ScreenToClient(window_, &p);
                const auto kind = hitAt(p.x, p.y).kind;
                SetCursor(LoadCursorW(nullptr, kind == InfoPanelLayout::Hit::Kind::None || kind == InfoPanelLayout::Hit::Kind::Caption ? IDC_ARROW : IDC_HAND));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!tracking_) { TRACKMOUSEEVENT track{ sizeof(track), TME_LEAVE, window_, 0 }; tracking_ = TrackMouseEvent(&track) != FALSE; }
            setHover(hoverKey(hitAt(GET_X_LPARAM(l), GET_Y_LPARAM(l))));
            return 0;
        }
        case WM_MOUSELEAVE: tracking_ = false; pressed_ = -1; setHover(-1); return 0;
        case WM_NCMOUSEMOVE: setHover(-1); break;
        case WM_LBUTTONDOWN:
            pressed_ = hoverKey(hitAt(GET_X_LPARAM(l), GET_Y_LPARAM(l)));
            if (pressed_ != -1) SetCapture(window_);
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: {
            const int was = pressed_;
            pressed_ = -1;
            if (GetCapture() == window_) ReleaseCapture();
            const auto hit = hitAt(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            InvalidateRect(window_, nullptr, FALSE);
            if (was != -1 && hoverKey(hit) == was) activate(hit);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const int step = s(54) * GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA;
            const int next = InfoPanelLayout::clampScroll(scroll_ - step, contentHeight_, viewport());
            if (next != scroll_) {
                scroll_ = next;
                POINT p{ GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ScreenToClient(window_, &p);
                hover_ = hoverKey(hitAt(p.x, p.y));
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_TIMER:
            if (w == TOAST_TIMER) { endToast(); InvalidateRect(window_, nullptr, FALSE); return 0; }
            break;
        case WM_EXITSIZEMOVE: {
            RECT r{}; GetWindowRect(window_, &r);
            InfoPanelLayout::savePosition(configPath_, { r.left, r.top });
            return 0;
        }
        case WM_DPICHANGED: {
            dpi_ = HIWORD(w);
            makeFonts();
            const RECT* suggested = reinterpret_cast<const RECT*>(l);
            SetWindowPos(window_, nullptr, suggested->left, suggested->top, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE);
            relayout(false);
            return 0;
        }
        case WM_NCDESTROY:
            SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
            window_ = nullptr;
            break;
        }
        return DefWindowProcW(window_, message, w, l);
    }

    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
        if (message == WM_NCCREATE) {
            auto* self = static_cast<InfoPanelWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            self->window_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<InfoPanelWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return self ? self->handle(message, w, l) : DefWindowProcW(hwnd, message, w, l);
    }
};
