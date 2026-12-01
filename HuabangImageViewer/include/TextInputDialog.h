#pragma once

#include "jarkUtils.h"
#include "ControlFeedback.h"
#include "SettingsTheme.h"
#include "SoftShapes.h"
#include "UiFontPolicy.h"

#include <dwmapi.h>

#include <optional>

// 重命名、编辑器名称和默认目标路径共用的原生输入框。保留原有窗口类名，
// 让中文 IME、取消恢复焦点以及真实窗口回归继续走同一条路径。
//
// 外观跟设置窗口一套（docs/规范/统一界面设计.md 第二批）：页底色、14 号字、圆角 6 的输入框
// （聚焦时描边换强调色）、主按钮强调色底 / 次按钮控件底 + 描边，深色主题标题栏也跟着暗。
// 输入框本身还是原生 EDIT（IME、选择、撤销都不动），只是去掉边框、由父窗口在它外面画圆角框。
namespace TextInputDialog {

inline constexpr wchar_t RENAME_WINDOW_CLASS[] = L"HuabangImageViewerRenameWnd";
inline constexpr int RENAME_EDIT_ID = 1001;

struct RenameDialogState {
    std::wstring initialName;
    std::wstring title;
    std::wstring prompt;
    std::optional<std::wstring> result;
    HWND window = nullptr;
    HWND edit = nullptr;
    HFONT font = nullptr;
    bool finished = false;
    int maxLength = 255;
    bool dark = false;
    HBRUSH pageBrush = nullptr;
    HBRUSH fieldBrush = nullptr;
};

// 逻辑像素布局（客户区 420×140）
inline constexpr RECT PROMPT_BOX{ 20, 14, 400, 36 };
inline constexpr RECT FIELD_BOX{ 20, 42, 400, 74 };
inline constexpr RECT OK_BOX{ 214, 92, 304, 124 };
inline constexpr RECT CANCEL_BOX{ 310, 92, 400, 124 };
inline constexpr int CLIENT_WIDTH = 420, CLIENT_HEIGHT = 140;

inline int scaleForDpi(int value, UINT dpi) {
    return MulDiv(value, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI);
}

inline LRESULT CALLBACK RenameDialogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<RenameDialogState*>(
        GetWindowLongPtrW(window, GWLP_USERDATA));

    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        state = static_cast<RenameDialogState*>(create->lpCreateParams);
        state->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    if (!state)
        return DefWindowProcW(window, message, wParam, lParam);

    switch (message) {
    case WM_CREATE: {
        const UINT dpi = GetDpiForWindow(window);
        NONCLIENTMETRICSW metrics{ .cbSize = sizeof(NONCLIENTMETRICSW) };
        if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
            SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
        (void)metrics;
        state->font = CreateFontW(-MulDiv(SettingsTheme::FONT_BODY, static_cast<int>(dpi), 96), 0, 0, 0, UiFontPolicy::REGULAR,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, UiFontPolicy::LATIN_FACE);
        const auto& theme = SettingsTheme::get(state->dark);
        state->pageBrush = CreateSolidBrush(SoftShapes::colorref(theme.page));
        state->fieldBrush = CreateSolidBrush(SoftShapes::colorref(theme.control));
        const BOOL useDark = state->dark;
        DwmSetWindowAttribute(window, 20, &useDark, sizeof(useDark));

        const auto makeControl = [&](const wchar_t* className, const wchar_t* text,
            DWORD style, int x, int y, int width, int height, int id) {
                HWND control = CreateWindowExW(0, className, text,
                    WS_CHILD | WS_VISIBLE | style,
                    scaleForDpi(x, dpi), scaleForDpi(y, dpi),
                    scaleForDpi(width, dpi), scaleForDpi(height, dpi),
                    window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                    GetModuleHandleW(nullptr), nullptr);
                if (control && state->font)
                    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(state->font), TRUE);
                return control;
            };

        makeControl(L"STATIC", state->prompt.c_str(), SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX,
            PROMPT_BOX.left, PROMPT_BOX.top, PROMPT_BOX.right - PROMPT_BOX.left, PROMPT_BOX.bottom - PROMPT_BOX.top, -1);
        // 输入框没有边框，嵌在父窗口画的圆角框里（左右各留 10，上下居中）
        state->edit = makeControl(L"EDIT", state->initialName.c_str(),
            WS_TABSTOP | ES_AUTOHSCROLL,
            FIELD_BOX.left + 10, FIELD_BOX.top + 6, FIELD_BOX.right - FIELD_BOX.left - 20, FIELD_BOX.bottom - FIELD_BOX.top - 12, RENAME_EDIT_ID);
        for (const auto& [box, id, label] : { std::tuple{ OK_BOX, IDOK, L"确定" }, std::tuple{ CANCEL_BOX, IDCANCEL, L"取消" } }) {
            const HWND button = makeControl(L"BUTTON", label, WS_TABSTOP | BS_OWNERDRAW,
                box.left, box.top, box.right - box.left, box.bottom - box.top, id);
            ControlFeedback::attach(button);
        }
        if (!isChineseUI()) {
            SetDlgItemTextW(window, IDOK, L"OK");
            SetDlgItemTextW(window, IDCANCEL, L"Cancel");
        }
        else if (GlobalVar::settingParameter.UI_LANG == 2) {
            SetDlgItemTextW(window, IDOK, L"確定");
            SetDlgItemTextW(window, IDCANCEL, L"取消");
        }
        SendMessageW(state->edit, EM_SETLIMITTEXT, state->maxLength, 0);
        return 0;
    }

    case WM_COMMAND:
        if (LOWORD(wParam) == RENAME_EDIT_ID && (HIWORD(wParam) == EN_SETFOCUS || HIWORD(wParam) == EN_KILLFOCUS)) {
            InvalidateRect(window, nullptr, FALSE);   // 输入框聚焦 / 失焦：外框描边换色
            return 0;
        }
        if (LOWORD(wParam) == RENAME_EDIT_ID && HIWORD(wParam) == EN_CHANGE) {
            const HWND edit = reinterpret_cast<HWND>(lParam);
            const int length = GetWindowTextLengthW(edit);
            std::wstring value(static_cast<size_t>(length) + 1, L'\0');
            GetWindowTextW(edit, value.data(), length + 1);
            value.resize(static_cast<size_t>(length));
            state->initialName = std::move(value);
            return 0;
        }
        if (LOWORD(wParam) == IDOK) {
            const HWND edit = GetDlgItem(window, RENAME_EDIT_ID);
            const int length = GetWindowTextLengthW(edit);
            std::wstring value(static_cast<size_t>(length) + 1, L'\0');
            GetWindowTextW(edit, value.data(), length + 1);
            value.resize(static_cast<size_t>(length));
            state->result = std::move(value);
            state->finished = true;
            ShowWindow(window, SW_HIDE);
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            state->finished = true;
            ShowWindow(window, SW_HIDE);
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
            return 0;
        }
        break;

    case WM_CLOSE:
        state->finished = true;
        ShowWindow(window, SW_HIDE);
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
        return 0;

    case WM_DESTROY:
        state->window = nullptr;
        if (!state->finished) {
            state->finished = true;
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
        }
        return 0;

    case WM_CTLCOLORSTATIC: {
        const auto& theme = SettingsTheme::get(state->dark);
        SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
        SetTextColor(reinterpret_cast<HDC>(wParam), SoftShapes::colorref(theme.text));
        return reinterpret_cast<LRESULT>(state->pageBrush);
    }
    case WM_CTLCOLOREDIT: {
        const auto& theme = SettingsTheme::get(state->dark);
        SetTextColor(reinterpret_cast<HDC>(wParam), SoftShapes::colorref(theme.text));
        SetBkColor(reinterpret_cast<HDC>(wParam), SoftShapes::colorref(theme.control));
        return reinterpret_cast<LRESULT>(state->fieldBrush);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        RECT client{}; GetClientRect(window, &client);
        const UINT dpi = GetDpiForWindow(window);
        const auto& theme = SettingsTheme::get(state->dark);
        SoftShapes::Canvas canvas(client.right, client.bottom);
        if (canvas.valid()) {
            canvas.clear(theme.page);
            const bool focused = GetFocus() == state->edit;
            const cv::Rect field{ scaleForDpi(FIELD_BOX.left, dpi), scaleForDpi(FIELD_BOX.top, dpi),
                scaleForDpi(FIELD_BOX.right - FIELD_BOX.left, dpi), scaleForDpi(FIELD_BOX.bottom - FIELD_BOX.top, dpi) };
            SoftShapes::fillOutlined(canvas.mat, field, theme.control, focused ? theme.accent : theme.controlBorder,
                scaleForDpi(SettingsTheme::RADIUS_CONTROL, dpi), focused ? std::max(1, scaleForDpi(2, dpi)) : std::max(1, scaleForDpi(1, dpi)));
            canvas.blit(dc, 0, 0);
        }
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DRAWITEM: {
        // 确定 = 主按钮（强调色底），取消 = 次按钮（控件底 + 描边）；悬停 / 按下换底色，键盘聚焦加强调色描边
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        const auto& theme = SettingsTheme::get(state->dark);
        const UINT dpi = GetDpiForWindow(window);
        const int w = item.rcItem.right - item.rcItem.left, h = item.rcItem.bottom - item.rcItem.top;
        SoftShapes::Canvas canvas(w, h);
        if (!canvas.valid()) return TRUE;
        canvas.clear(theme.page);
        const bool primary = item.CtlID == IDOK, pressed = (item.itemState & ODS_SELECTED) != 0;
        const bool hovered = ControlFeedback::hot(item.hwndItem), focused = (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT);
        const int radius = scaleForDpi(SettingsTheme::RADIUS_CONTROL, dpi), line = std::max(1, scaleForDpi(1, dpi));
        uint32_t textColor = theme.text;
        if (primary) {
            // 强调色按钮的悬停 / 按下：往页底色方向混一点
            const auto mix = [](uint32_t a, uint32_t b, int percent) {
                const auto c = [&](int shift) { return ((((a >> shift) & 0xFF) * (100 - percent) + ((b >> shift) & 0xFF) * percent) / 100) << shift; };
                return 0xFF000000u | c(16) | c(8) | c(0); };
            const uint32_t fill = pressed ? mix(theme.accent, theme.page, 30) : hovered ? mix(theme.accent, theme.page, 15) : theme.accent;
            if (focused) SoftShapes::fillOutlined(canvas.mat, { 0, 0, w, h }, fill, theme.text, radius, line);
            else SoftShapes::fillRounded(canvas.mat, { 0, 0, w, h }, fill, radius);
            textColor = theme.onAccent;
        }
        else {
            const uint32_t fill = pressed ? theme.pressed : hovered ? theme.hover : theme.card;
            SoftShapes::fillOutlined(canvas.mat, { 0, 0, w, h }, fill, focused ? theme.accent : theme.controlBorder, radius, line);
        }
        canvas.flush();
        SetBkMode(canvas.dc(), TRANSPARENT);
        SelectObject(canvas.dc(), state->font);
        SetTextColor(canvas.dc(), SoftShapes::colorref(textColor));
        wchar_t label[64]{}; GetWindowTextW(item.hwndItem, label, 64);
        RECT r{ 0, 0, w, h };
        DrawTextW(canvas.dc(), label, -1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        canvas.blit(item.hDC, item.rcItem.left, item.rcItem.top);
        return TRUE;
    }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

inline std::optional<std::wstring> show(HWND owner, std::wstring initialName,
    std::wstring title, std::wstring prompt, int maxLength = 255) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{ .cbSize = sizeof(WNDCLASSEXW) };
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = RenameDialogProc;
    windowClass.hInstance = instance;
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_HUABANGIMAGEVIEWER));
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = nullptr;   // 自己画页底色（跟主题）
    windowClass.lpszClassName = RENAME_WINDOW_CLASS;
    windowClass.hIconSm = windowClass.hIcon;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return std::nullopt;

    RenameDialogState state{ .initialName = std::move(initialName),
        .title = std::move(title), .prompt = std::move(prompt), .maxLength = maxLength,
        .dark = GlobalVar::isCurrentUIDarkMode != 0 };
    const UINT dpi = owner ? GetDpiForWindow(owner) : USER_DEFAULT_SCREEN_DPI;
    RECT outer{ 0, 0, scaleForDpi(CLIENT_WIDTH, dpi), scaleForDpi(CLIENT_HEIGHT, dpi) };
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP;
    const DWORD extendedStyle = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    if (!AdjustWindowRectExForDpi(&outer, style, FALSE, extendedStyle, dpi))
        AdjustWindowRectEx(&outer, style, FALSE, extendedStyle);
    const int width = outer.right - outer.left;
    const int height = outer.bottom - outer.top;

    RECT ownerRect{};
    if (!owner || !GetWindowRect(owner, &ownerRect))
        ownerRect = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
    int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;
    MONITORINFO monitorInfo{ .cbSize = sizeof(MONITORINFO) };
    if (GetMonitorInfoW(MonitorFromRect(&ownerRect, MONITOR_DEFAULTTONEAREST), &monitorInfo)) {
        x = std::clamp(x, static_cast<int>(monitorInfo.rcWork.left),
            static_cast<int>(monitorInfo.rcWork.right) - width);
        y = std::clamp(y, static_cast<int>(monitorInfo.rcWork.top),
            static_cast<int>(monitorInfo.rcWork.bottom) - height);
    }

    HWND window = CreateWindowExW(extendedStyle, RENAME_WINDOW_CLASS, state.title.c_str(), style,
        x, y, width, height, owner, nullptr, instance, &state);
    const auto releaseGdi = [&state] {
        for (HGDIOBJ object : { static_cast<HGDIOBJ>(state.font), static_cast<HGDIOBJ>(state.pageBrush), static_cast<HGDIOBJ>(state.fieldBrush) })
            if (object) DeleteObject(object);
    };
    if (!window) {
        releaseGdi();
        return std::nullopt;
    }

    const bool restoreOwner = owner && IsWindowEnabled(owner);
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SendMessageW(state.edit, EM_SETSEL, 0, -1);
    SetFocus(state.edit);

    bool repostQuit = false;
    int quitCode = 0;
    MSG message{};
    while (!state.finished) {
        const BOOL status = GetMessageW(&message, nullptr, 0, 0);
        if (status <= 0) {
            repostQuit = status == 0;
            quitCode = static_cast<int>(message.wParam);
            break;
        }
        const bool outsideMouseDown =
            message.message == WM_LBUTTONDOWN || message.message == WM_RBUTTONDOWN ||
            message.message == WM_MBUTTONDOWN || message.message == WM_XBUTTONDOWN ||
            message.message == WM_NCLBUTTONDOWN || message.message == WM_NCRBUTTONDOWN ||
            message.message == WM_NCMBUTTONDOWN || message.message == WM_NCXBUTTONDOWN;
        if (outsideMouseDown && message.hwnd != window &&
            !IsChild(window, message.hwnd)) {
            state.finished = true;
            ShowWindow(window, SW_HIDE);
            continue;
        }
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    if (IsWindow(window))
        DestroyWindow(window);
    releaseGdi();
    if (restoreOwner && IsWindow(owner)) {
        SetForegroundWindow(owner);
        SetActiveWindow(owner);
        SetFocus(owner);
    }
    if (repostQuit)
        PostQuitMessage(quitCode);
    return state.result;
}

} // namespace TextInputDialog
