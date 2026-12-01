#include "D3D11App.h"
#include "LegacyRegistration.h"
#include "StartupTrace.h"
#include "SlideshowPolicy.h"
#include "BackgroundPolicy.h"
#include "MonitorPlacement.h"
#include "FramePacingPolicy.h"
#include "SvgRenderer.h"
#include "../resource.h"
#include <map>
#include <wtsapi32.h>
#pragma comment(lib,"wtsapi32.lib")

namespace {

bool isRemoteGraphicsSession(){
    LPWSTR data=nullptr;DWORD bytes=0;BOOL remote=FALSE;
    const bool queried=WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE,WTS_CURRENT_SESSION,WTSIsRemoteSession,&data,&bytes)&&bytes>=sizeof(remote);
    if(queried)memcpy(&remote,data,sizeof(remote));if(data)WTSFreeMemory(data);
    return queried?remote!=FALSE:GetSystemMetrics(SM_REMOTESESSION)!=0;
}

// 菜单不拥有hbmpItem。按有界像素尺寸/主题缓存，直到进程退出统一释放。
HBITMAP colorMenuIcon(int resource,UINT dpi,bool dark){
    struct Cache {std::map<int,HBITMAP> values;~Cache(){for(const auto& [key,bitmap]:values)DeleteObject(bitmap);}};
    static Cache cache;const int side=std::clamp(MulDiv(16,dpi,96),12,64),key=(resource<<16)|(side<<1)|int(dark);
    if(const auto found=cache.values.find(key);found!=cache.values.end())return found->second;
    const auto bytes=jarkUtils::GetResource(resource,L"SVG");const auto svg=SvgRenderer::create({static_cast<const uint8_t*>(bytes.ptr),bytes.size});if(!svg)return nullptr;
    const auto image=svg->renderToBitmap(side,side);if(image.empty())return nullptr;
    BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),side,-side,1,32,BI_RGB};void* pixels=nullptr;
    const auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);if(!bitmap||!pixels){if(bitmap)DeleteObject(bitmap);return nullptr;}
    const uint8_t ink=dark?235:35;auto* output=static_cast<uint8_t*>(pixels);
    for(size_t p=0;p<size_t(side)*side;++p){const auto alpha=image.bgra[p*4+3];output[p*4]=output[p*4+1]=output[p*4+2]=uint8_t((int(ink)*alpha+127)/255);output[p*4+3]=alpha;}
    cache.values.emplace(key,bitmap);return bitmap;
}

// Win10 兼容路径：动态探测非文档化导出，失败时由调用方明确提示实色回退。
// 禁用时也走同一路径，防止换成透明后仍残留模糊。不静态链接这个兼容接口。
bool setLegacyBlur(HWND window, bool enabled) {
    struct AccentPolicy { int state; int flags; DWORD color; int animation; };
    struct CompositionData { int attribute; void* data; SIZE_T size; };
    using SetAttribute = BOOL(WINAPI*)(HWND, CompositionData*);
    static const auto setAttribute = reinterpret_cast<SetAttribute>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    if (!setAttribute) return false;
    AccentPolicy policy{ enabled ? 3 : 0, 0, 0, 0 }; // ACCENT_ENABLE_BLURBEHIND / DISABLED
    CompositionData data{ 19, &policy, sizeof(policy) }; // WCA_ACCENT_POLICY
    return setAttribute(window, &data) != FALSE;
}

enum class PreferredAppMode {
    Default = 0,
    AllowDark = 1,
    ForceDark = 2,
    ForceLight = 3,
    Max = 4
};

using SetPreferredAppModeFn = PreferredAppMode(WINAPI*)(PreferredAppMode appMode);
using FlushMenuThemesFn = void (WINAPI*)();

struct MenuThemeApi {
    SetPreferredAppModeFn setPreferredAppMode = nullptr;
    FlushMenuThemesFn flushMenuThemes = nullptr;
};

const MenuThemeApi& GetMenuThemeApi() {
    static const MenuThemeApi api = []() {
        MenuThemeApi result;
        HMODULE module = GetModuleHandleW(L"uxtheme.dll");
        if (!module) {
            module = LoadLibraryW(L"uxtheme.dll");
        }
        if (!module) {
            return result;
        }

        result.setPreferredAppMode = reinterpret_cast<SetPreferredAppModeFn>(GetProcAddress(module, MAKEINTRESOURCEA(135)));
        result.flushMenuThemes = reinterpret_cast<FlushMenuThemesFn>(GetProcAddress(module, MAKEINTRESOURCEA(136)));
        return result;
    }();
    return api;
}

class PopupMenuThemeScope {
public:
    explicit PopupMenuThemeScope(bool useDarkTheme) {
        const auto& api = GetMenuThemeApi();
        if (!api.setPreferredAppMode || !api.flushMenuThemes) {
            return;
        }

        setPreferredAppMode_ = api.setPreferredAppMode;
        flushMenuThemes_ = api.flushMenuThemes;
        previousMode_ = setPreferredAppMode_(useDarkTheme ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight);
        flushMenuThemes_();
        isActive_ = true;
    }

    ~PopupMenuThemeScope() {
        if (!isActive_) {
            return;
        }

        setPreferredAppMode_(previousMode_);
        flushMenuThemes_();
    }

private:
    bool isActive_ = false;
    PreferredAppMode previousMode_ = PreferredAppMode::Default;
    SetPreferredAppModeFn setPreferredAppMode_ = nullptr;
    FlushMenuThemesFn flushMenuThemes_ = nullptr;
};

struct EnumeratedMonitor {
    HMONITOR handle = nullptr;
    MONITORINFOEXW info{};

    EnumeratedMonitor() {
        info.cbSize = sizeof(MONITORINFOEXW);
    }
};

BOOL CALLBACK collectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    auto& monitors = *reinterpret_cast<std::vector<EnumeratedMonitor>*>(data);
    EnumeratedMonitor item;
    item.handle = monitor;
    if (GetMonitorInfoW(monitor, &item.info))
        monitors.emplace_back(std::move(item));
    return TRUE;
}

std::vector<EnumeratedMonitor> enumerateMonitors() {
    std::vector<EnumeratedMonitor> monitors;
    EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&monitors));
    return monitors;
}

bool forcePrimaryMonitorForRegression() {
    wchar_t value[2]{};
    return GetEnvironmentVariableW(
        L"HUABANG_IMAGEVIEWER_TEST_PRIMARY_MONITOR", value, ARRAYSIZE(value)) > 0 &&
        value[0] == L'1';
}

MonitorPlacement::Rect toPlacementRect(const RECT& rect) {
    return { rect.left, rect.top, rect.right, rect.bottom };
}

RECT toWin32Rect(const MonitorPlacement::Rect& rect) {
    return { rect.left, rect.top, rect.right, rect.bottom };
}

}

D3D11App::D3D11App(bool openImageOnCursorMonitor) {
    loadSettings(openImageOnCursorMonitor);

    GlobalVar::isSystemDarkMode = jarkUtils::getSystemDarkMode();
    GlobalVar::isCurrentUIDarkMode = GlobalVar::settingParameter.UI_Mode == 0 ? GlobalVar::isSystemDarkMode : (GlobalVar::settingParameter.UI_Mode == 2);
    GlobalVar::currentTheme = GlobalVar::isCurrentUIDarkMode ? deepTheme : lightTheme;
}

D3D11App::~D3D11App() {
    DestroyFrostLayer();
    this->DiscardDeviceResources();
}

template<class Interface>
void D3D11App::SafeRelease(Interface*& pInterfaceToRelease) {
    if (pInterfaceToRelease == nullptr)
        return;

    pInterfaceToRelease->Release();
    pInterfaceToRelease = nullptr;
}

void D3D11App::loadSettings(bool openImageOnCursorMonitor) {
    auto exePath = jarkUtils::getCurrentAppPath();
    size_t lastSlash = exePath.find_last_of(L'\\');
    if (lastSlash == std::wstring::npos) {
        GlobalVar::settingPath = L"huabang-imageviewer.db";
    }
    else {
        // 改名前的设置文件 YeImageViewer.db（及取色偏好）在新文件不存在时就地改名接过来
        LegacyRegistration::migrateSettingFiles(exePath.substr(0, lastSlash));
        GlobalVar::settingPath = exePath.substr(0, lastSlash) + L"\\huabang-imageviewer.db";
    }
    // 编辑器、复制/移动目标、旋转记录都写在设置文件的文本区里，不再各开一份文件。
    GlobalVar::externalEditorsPath =
        ExternalEditorConfig::configPath(GlobalVar::settingPath);

    // 旧版本留下的 YeImageViewer.editors.ini 搬进来再删掉。只搬一次：
    // 搬完删不掉（文件被占用之类）的话下次还会再搬一遍，内容一样，不会出错。
    const auto legacyEditorsPath =
        ExternalEditorConfig::legacyConfigPath(GlobalVar::settingPath);
    if (std::filesystem::exists(legacyEditorsPath)) {
        auto legacyEditors = ExternalEditorConfig::loadLegacy(legacyEditorsPath);
        auto legacyTargets = FileTargetConfig::loadLegacy(legacyEditorsPath);
        if (!legacyEditors.empty())
            ExternalEditorConfig::save(GlobalVar::externalEditorsPath, legacyEditors);
        if (!legacyTargets.targets.empty())
            FileTargetConfig::save(GlobalVar::externalEditorsPath, legacyTargets);
        DeleteFileW(legacyEditorsPath.c_str());
    }

    GlobalVar::externalEditors =
        ExternalEditorConfig::load(GlobalVar::externalEditorsPath);
    GlobalVar::fileTargets = FileTargetConfig::load(GlobalVar::externalEditorsPath);

    PWSTR appDataPath = nullptr;
    std::wstring oldSettingPath;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &appDataPath))) {
        oldSettingPath = std::wstring(appDataPath) + L"\\YeImageViewer.db"; // 更早的版本把设置放在 AppData，旧名字
        CoTaskMemFree(appDataPath);
        appDataPath = nullptr;
    }

    SettingParameter tmp;
    bool loaded = false;

    auto f = _wfopen(oldSettingPath.c_str(), L"rb");
    if (f) {
        auto readLen = fread(&tmp, 1, sizeof(SettingParameter), f);
        fclose(f);

        if (readLen == sizeof(SettingParameter) && !memcmp(GlobalVar::settingHeader.data(), tmp.header, GlobalVar::settingHeader.length())) {
            GlobalVar::settingParameter = tmp;
            loaded = true;
            DeleteFileW(oldSettingPath.c_str());
        }
    }

    if (!loaded) {
        f = _wfopen(GlobalVar::settingPath.c_str(), L"rb");
        if (f) {
            auto readLen = fread(&tmp, 1, sizeof(SettingParameter), f);
            fclose(f);

            if (readLen == sizeof(SettingParameter) && !memcmp(GlobalVar::settingHeader.data(), tmp.header, GlobalVar::settingHeader.length()))
                GlobalVar::settingParameter = tmp;
        }
    }

    const auto enumerated = enumerateMonitors();
    std::vector<MonitorPlacement::Monitor> monitors;
    monitors.reserve(enumerated.size());
    for (const auto& item : enumerated) {
        monitors.push_back({ item.info.szDevice, toPlacementRect(item.info.rcWork),
            (item.info.dwFlags & MONITORINFOF_PRIMARY) != 0 });
    }

    size_t cursorMonitorIndex = MonitorPlacement::NO_MONITOR;
    if (openImageOnCursorMonitor) {
        POINT cursor{};
        if (GetCursorPos(&cursor)) {
            const HMONITOR cursorMonitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONULL);
            for (size_t index = 0; index < enumerated.size(); ++index) {
                if (enumerated[index].handle == cursorMonitor) {
                    cursorMonitorIndex = index;
                    break;
                }
            }
        }
    }

    const auto selection = forcePrimaryMonitorForRegression() ?
        MonitorPlacement::select(monitors, false, {}) :
        MonitorPlacement::selectForImageOpen(monitors, cursorMonitorIndex,
            GlobalVar::settingParameter.rememberLastMonitor,
            GlobalVar::settingParameter.lastMonitorDevice);
    if (selection.index != MonitorPlacement::NO_MONITOR) {
        auto relativeRect = toPlacementRect(GlobalVar::settingParameter.monitorRelativeRect);
        if (!relativeRect.valid() && toPlacementRect(GlobalVar::settingParameter.rect).valid()) {
            relativeRect = MonitorPlacement::toRelative(
                toPlacementRect(GlobalVar::settingParameter.rect), monitors[selection.index].workArea);
        }
        GlobalVar::settingParameter.rect = toWin32Rect(
            MonitorPlacement::restore(relativeRect, monitors[selection.index].workArea));
    }
}

void D3D11App::saveSettings() const {
    WINDOWPLACEMENT wp{ .length = sizeof(WINDOWPLACEMENT) };

    if (GetWindowPlacement(m_hWnd, &wp)) {
        WINDOWPLACEMENT framed{ .length = sizeof(WINDOWPLACEMENT) };
        if (framedPlacementForSave(framed)) {
            wp.showCmd = framed.showCmd;
            wp.rcNormalPosition = framed.rcNormalPosition;
        }
        GlobalVar::settingParameter.showCmd = wp.showCmd == SW_MAXIMIZE ? SW_MAXIMIZE : SW_NORMAL;
        GlobalVar::settingParameter.rect = wp.rcNormalPosition;

        // 记的是正在使用的显示器，而不是最大化/全屏前的还原位置所在屏。
        HMONITOR monitor = MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW monitorInfo{};
        monitorInfo.cbSize = sizeof(MONITORINFOEXW);
        if (GetMonitorInfoW(monitor, &monitorInfo)) {
            GlobalVar::settingParameter.monitorRelativeRect = toWin32Rect(
                MonitorPlacement::toRelative(toPlacementRect(wp.rcNormalPosition),
                    toPlacementRect(monitorInfo.rcWork)));
            if (GlobalVar::settingParameter.rememberLastMonitor) {
                wcsncpy_s(GlobalVar::settingParameter.lastMonitorDevice,
                    monitorInfo.szDevice, _TRUNCATE);
            }
            else {
                GlobalVar::settingParameter.lastMonitorDevice[0] = L'\0';
            }
        }
    }

    memcpy(GlobalVar::settingParameter.header, GlobalVar::settingHeader.data(), GlobalVar::settingHeader.length());

    // 用 r+b 就地改写前 4096 字节，不能用 wb：wb 会把文件截断，
    // 而 4096 字节之后是外部编辑器、复制/移动目标和旋转记录的文本区，
    // 一截断这三样就全没了。文件还不存在时才退回 wb 新建。
    auto f = _wfopen(GlobalVar::settingPath.c_str(), L"r+b");
    if (!f)
        f = _wfopen(GlobalVar::settingPath.c_str(), L"wb");
    if (f) {
        fwrite(&GlobalVar::settingParameter, 1, sizeof(SettingParameter), f);
        fclose(f);
    }
}

HRESULT D3D11App::Initialize(HINSTANCE hInstance) {
    HRESULT hr = E_FAIL;
    WNDCLASSEX wcex = { sizeof(WNDCLASSEX) };
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = D3D11App::WndProc;
    wcex.cbClsExtra = 0;
    wcex.cbWndExtra = sizeof(void*);
    wcex.hInstance = hInstance;
    wcex.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcex.hbrBackground = nullptr;
    wcex.lpszMenuName = nullptr;
    wcex.lpszClassName = L"D3D11WndClass";
    wcex.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCE(IDI_HUABANGIMAGEVIEWER));
    RegisterClassExW(&wcex);

    RECT window_rect = GlobalVar::settingParameter.rect;
    if (window_rect.right <= window_rect.left || window_rect.bottom <= window_rect.top)
        window_rect = { 0, 0, 800, 600 };
    DWORD window_style = WS_OVERLAPPEDWINDOW;
    m_hWnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, L"D3D11WndClass", m_wndCaption.c_str(), window_style,
        window_rect.left, window_rect.top, window_rect.right - window_rect.left, window_rect.bottom - window_rect.top,
        0, 0, hInstance, this);
    hr = m_hWnd ? S_OK : E_FAIL;

    if (SUCCEEDED(hr)) {
        // 主窗口只响应单键快捷键，不需要输入法：把它从这个窗口摘掉，按键原样送达。
        // 不能用 ImmDisableIME —— 那是线程级且不可撤销的开关，会让重命名框也
        // 打不出中文。按窗口摘除只影响这一个窗口。
        ::ImmAssociateContext(m_hWnd, nullptr);

        StartupTrace::mark("windowCreated");

        // 先把图片解码派出去，再建 D3D 设备。建设备是纯 CPU 等待（约 70 毫秒），
        // 解码在另一条线程上跑，两件事重叠起来，出图就能早这么多。
        onWindowCreated();
        StartupTrace::mark("decodeRequested");

        CreateDeviceResources();
        StartupTrace::mark("deviceCreated");
        ApplyWindowBackgroundMode();

        BOOL themeMode = GlobalVar::isCurrentUIDarkMode;
        DwmSetWindowAttribute(m_hWnd, 20, &themeMode, sizeof(BOOL));
        DragAcceptFiles(m_hWnd, TRUE);
        // 系统给新窗口的淡入会盖住沉浸显示开场动画的开头（实测约 150 毫秒），先关掉；
        // 业务层在第一帧决定不放开场动画、或开场动画放完时再还回去。
        SetWindowTransitionsDisabled(true);
    }
    return hr;
}

void D3D11App::ShowInitialWindow() {
    if (!m_hWnd)
        return;
    ShowWindow(m_hWnd, SW_NORMAL);
    UpdateWindow(m_hWnd);
}

void D3D11App::ApplyWindowBackgroundMode() {
    if (!m_hWnd) {
        m_isFrostedGlassActive = false;
        return;
    }

    // 主窗口自己永远不申请模糊：Windows 的背景材质只能整窗生效，会把图片外那圈透明灰背后也模糊掉，
    // 和选黑/白/棋盘格时不一样（维护者 2026-12-01 反馈）。模糊改由正下方的层窗口只铺在图片区域。
    setLegacyBlur(m_hWnd, false);
    {
        const BOOL noAlpha = FALSE;
        const DWM_SYSTEMBACKDROP_TYPE noBackdrop = DWMSBT_NONE;
        DwmSetWindowAttribute(m_hWnd, DWMWA_REDIRECTIONBITMAP_ALPHA, &noAlpha, sizeof(noAlpha));
        DwmSetWindowAttribute(m_hWnd, DWMWA_SYSTEMBACKDROP_TYPE, &noBackdrop, sizeof(noBackdrop));
    }
    const auto mode = BackgroundRenderer::normalizeMode(
        GlobalVar::settingParameter.backgroundMode);
    const bool requestFrostedGlass = BackgroundPolicy::requestsFrostedGlass(
        m_presentationBackdropRequested, mode);
    wchar_t forceLegacy[2]{};
    const bool legacyProbe = GetEnvironmentVariableW(L"HUABANG_IMAGEVIEWER_TEST_LEGACY_BLUR",
        forceLegacy, ARRAYSIZE(forceLegacy)) && forceLegacy[0] == L'1';
    m_backgroundRemoteSession=isRemoteGraphicsSession();m_compatibilityBlurActive=false;
    // 远程会话里系统材质可能成功返回却只是实色；优先使用可实时模糊底图的兼容路径。
    const bool compatibility=BackgroundPolicy::preferCompatibilityBlur(m_backgroundRemoteSession,legacyProbe);
    DestroyFrostLayer();
    m_isFrostedGlassActive = m_compositionAlphaActive && requestFrostedGlass && CreateFrostLayer(compatibility);
    DwmFlush();
}

namespace {
LRESULT CALLBACK frostLayerProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_NCHITTEST: return HTTRANSPARENT;          // 永远点不到它：鼠标归上面的主窗口
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    // 这层从不激活；Windows 11 的系统材质对「非激活」窗口会退成实色。始终按激活态回应，材质保持模糊。
    case WM_NCACTIVATE: return DefWindowProcW(hwnd, WM_NCACTIVATE, TRUE, lParam);
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {                                   // 黑色 = 透明，露出系统模糊
        PAINTSTRUCT ps{}; const HDC dc = BeginPaint(hwnd, &ps);
        FillRect(dc, &ps.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(hwnd, &ps); return 0;
    }
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}
}

bool D3D11App::CreateFrostLayer(bool compatibility) {
    static const bool registered = [] {
        WNDCLASSEXW cls{ sizeof(cls) };
        cls.lpfnWndProc = frostLayerProc; cls.hInstance = GetModuleHandleW(nullptr);
        cls.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        cls.lpszClassName = L"HuabangImageViewer.FrostLayer";
        return RegisterClassExW(&cls) != 0;
    }();
    if (!registered || !m_hWnd) return false;
    // 不设 owner：被拥有的窗口永远排在拥有者上面，而这层必须在主窗口正下方。
    // 工具窗口 + 不激活：不进任务栏和 Alt+Tab，也抢不走焦点。
    m_frostLayer = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"HuabangImageViewer.FrostLayer", L"",
        WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!m_frostLayer) return false;
    const BOOL noTransitions = TRUE;
    DwmSetWindowAttribute(m_frostLayer, DWMWA_TRANSITIONS_FORCEDISABLED, &noTransitions, sizeof(noTransitions));
    const BOOL dark = GlobalVar::isCurrentUIDarkMode ? TRUE : FALSE;
    DwmSetWindowAttribute(m_frostLayer, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    bool ok = false;
    if (!compatibility) {
        const MARGINS whole{ -1, -1, -1, -1 };
        DwmExtendFrameIntoClientArea(m_frostLayer, &whole);
        const DWM_SYSTEMBACKDROP_TYPE backdrop = DWMSBT_TRANSIENTWINDOW;
        ok = SUCCEEDED(DwmSetWindowAttribute(m_frostLayer, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop)));
        if (ok) SendMessageW(m_frostLayer, WM_NCACTIVATE, TRUE, 0);
    }
    if (!ok) {
        m_compatibilityBlurActive = setLegacyBlur(m_frostLayer, true);
        ok = m_compatibilityBlurActive;
    }
    if (!ok) DestroyFrostLayer();
    m_frostRect = {}; m_frostShown = false;
    return ok;
}

void D3D11App::DestroyFrostLayer() {
    if (m_frostLayer) DestroyWindow(m_frostLayer);
    m_frostLayer = nullptr; m_frostRect = {}; m_frostShown = false;
}

void D3D11App::SetFrostRegion(const RECT& clientRect) {
    if (!m_frostLayer) return;
    if (EqualRect(&clientRect, &m_frostRect) && m_frostShown == !IsRectEmpty(&clientRect)) return;
    m_frostRect = clientRect;
    PlaceFrostLayer();
}

// 把层窗口放到主窗口正下方、盖住图片在屏幕上的位置；主窗口看不见（最小化/隐藏）或没有图片时收起。
void D3D11App::PlaceFrostLayer() {
    if (!m_frostLayer) return;
    RECT client{};
    const bool usable = m_hWnd && IsWindowVisible(m_hWnd) && !IsIconic(m_hWnd) && GetClientRect(m_hWnd, &client);
    RECT area{};
    if (!usable || !IntersectRect(&area, &m_frostRect, &client)) {
        if (m_frostShown) ShowWindow(m_frostLayer, SW_HIDE);
        m_frostShown = false;
        return;
    }
    POINT origin{ area.left, area.top };
    ClientToScreen(m_hWnd, &origin);
    // 主窗口置顶时这层也得置顶，否则插不到它正下方
    const bool topmost = (GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    const bool layerTopmost = (GetWindowLongPtrW(m_frostLayer, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    if (topmost != layerTopmost)
        SetWindowPos(m_frostLayer, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    SetWindowPos(m_frostLayer, m_hWnd, origin.x, origin.y, area.right - area.left, area.bottom - area.top,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    m_frostShown = true;
}

void D3D11App::SetPresentationBackdrop(bool enabled) {
    if (m_presentationBackdropRequested == enabled)
        return;
    m_presentationBackdropRequested = enabled;
    ApplyWindowBackgroundMode();
}

HRESULT D3D11App::CreateDeviceResources() {
    HRESULT hr = S_OK;

    // 创建 D3D11 设备
    UINT creationFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
    creationFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
        D3D_FEATURE_LEVEL_9_3,
        D3D_FEATURE_LEVEL_9_2,
        D3D_FEATURE_LEVEL_9_1
    };
    hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        creationFlags,
        featureLevels,
        ARRAYSIZE(featureLevels),
        D3D11_SDK_VERSION,
        &m_pD3DDevice,
        &m_featureLevel,
        &m_pD3DDeviceContext);

    // 获取 DXGI 工厂（通过设备链：Device → DXGIDevice → Adapter → Factory）
    IDXGIDevice* pDxgiDevice = nullptr;
    IDXGIAdapter* pDxgiAdapter = nullptr;
    IDXGIFactory* pDxgiFactory = nullptr;

    if (SUCCEEDED(hr))
        hr = m_pD3DDevice->QueryInterface(__uuidof(IDXGIDevice), (void**)&pDxgiDevice);
    if (SUCCEEDED(hr))
        hr = pDxgiDevice->GetAdapter(&pDxgiAdapter);
    if (SUCCEEDED(hr))
        hr = pDxgiAdapter->GetParent(__uuidof(IDXGIFactory), (void**)&pDxgiFactory);

    // 最多排 1 帧（默认 3 帧）。画布每帧都由 CPU 现画，排队不会更快，只会让屏幕落后输入：
    // 远程桌面这种 30Hz 合成下 3 帧就是 90 毫秒——关闭动画前 0.1 秒纹丝不动、拖动跟手慢半拍都是它。
    if (SUCCEEDED(hr)) {
        IDXGIDevice1* dxgiDevice1 = nullptr;
        if (SUCCEEDED(pDxgiDevice->QueryInterface(IID_PPV_ARGS(&dxgiDevice1)))) {
            dxgiDevice1->SetMaximumFrameLatency(1);
            dxgiDevice1->Release();
        }
    }

    // Windows 10/11: use a windowless flip-model swap chain so the alpha
    // channel of the CPU canvas is composed into the HWND client area. The
    // system non-client frame remains independent and fully interactive.
    if (SUCCEEDED(hr)) {
        RECT rect{};
        GetClientRect(m_hWnd, &rect);

        IDXGIFactory2* factory2 = nullptr;
        hr = pDxgiFactory->QueryInterface(IID_PPV_ARGS(&factory2));
        if (SUCCEEDED(hr)) {
            DXGI_SWAP_CHAIN_DESC1 swapChainDesc{};
            swapChainDesc.Width = rect.right - rect.left;
            swapChainDesc.Height = rect.bottom - rect.top;
            swapChainDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            swapChainDesc.SampleDesc.Count = 1;
            swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            swapChainDesc.BufferCount = 2;
            swapChainDesc.Scaling = DXGI_SCALING_STRETCH;
            swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

            IDXGISwapChain1* compositionSwapChain = nullptr;
            hr = factory2->CreateSwapChainForComposition(
                m_pD3DDevice, &swapChainDesc, nullptr, &compositionSwapChain);
            if (SUCCEEDED(hr)) {
                m_pSwapChain = compositionSwapChain;
                m_swapChainBufferCount = 2;
                hr = DCompositionCreateDevice(
                    pDxgiDevice, IID_PPV_ARGS(&m_pCompositionDevice));
            }
            if (SUCCEEDED(hr))
                hr = m_pCompositionDevice->CreateTargetForHwnd(
                    m_hWnd, TRUE, &m_pCompositionTarget);
            if (SUCCEEDED(hr))
                hr = m_pCompositionDevice->CreateVisual(&m_pCompositionVisual);
            if (SUCCEEDED(hr))
                hr = m_pCompositionVisual->SetContent(m_pSwapChain);
            if (SUCCEEDED(hr))
                hr = m_pCompositionTarget->SetRoot(m_pCompositionVisual);
            if (SUCCEEDED(hr))
                hr = m_pCompositionDevice->Commit();
            if (SUCCEEDED(hr))
                m_compositionAlphaActive = true;
        }
        SafeRelease(factory2);

        if (FAILED(hr)) {
            SafeRelease(m_pCompositionVisual);
            SafeRelease(m_pCompositionTarget);
            SafeRelease(m_pCompositionDevice);
            SafeRelease(m_pSwapChain);
            m_compositionAlphaActive = false;
            m_swapChainBufferCount = 1;
            SetWindowLongPtrW(m_hWnd, GWL_EXSTYLE,
                GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE) &
                ~static_cast<LONG_PTR>(WS_EX_NOREDIRECTIONBITMAP));

            DXGI_SWAP_CHAIN_DESC fallbackDesc{};
            fallbackDesc.BufferDesc.Width = rect.right - rect.left;
            fallbackDesc.BufferDesc.Height = rect.bottom - rect.top;
            fallbackDesc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            fallbackDesc.SampleDesc.Count = 1;
            fallbackDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            fallbackDesc.BufferCount = 1;
            fallbackDesc.OutputWindow = m_hWnd;
            fallbackDesc.Windowed = TRUE;
            fallbackDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            hr = pDxgiFactory->CreateSwapChain(
                m_pD3DDevice, &fallbackDesc, &m_pSwapChain);
        }
    }

    SafeRelease(pDxgiDevice);
    SafeRelease(pDxgiAdapter);
    SafeRelease(pDxgiFactory);

    if (SUCCEEDED(hr))
        CreateWindowSizeDependentResources();

    return hr;
}

void D3D11App::CreateWindowSizeDependentResources() {
    if (!m_pD3DDevice || !m_pSwapChain)
        return;

    // 释放旧暂存纹理
    for (auto& staging : m_pStagingTextures)
        SafeRelease(staging);
    m_stagingIndex = 0;
    m_pD3DDeviceContext->Flush();

    RECT rect = { 0 };
    GetClientRect(m_hWnd, &rect);
    UINT width = rect.right - rect.left;
    UINT height = rect.bottom - rect.top;
    if (width == 0 || height == 0)
        return;

    // 重设交换链缓冲区
    HRESULT hr = m_pSwapChain->ResizeBuffers(
        m_swapChainBufferCount,
        width,
        height,
        DXGI_FORMAT_B8G8R8A8_UNORM,
        0);
    assert(hr == S_OK);

    // 创建 CPU 可写暂存纹理
    D3D11_TEXTURE2D_DESC texDesc = {};
    texDesc.Width = width;
    texDesc.Height = height;
    texDesc.MipLevels = 1;
    texDesc.ArraySize = 1;
    texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.SampleDesc.Quality = 0;
    texDesc.Usage = D3D11_USAGE_STAGING;
    texDesc.BindFlags = 0;
    texDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    texDesc.MiscFlags = 0;

    for (auto& staging : m_pStagingTextures) {
        hr = m_pD3DDevice->CreateTexture2D(&texDesc, nullptr, &staging);
        assert(hr == S_OK);
        if (FAILED(hr)) {
            for (auto& created : m_pStagingTextures)
                SafeRelease(created);
            return;
        }
    }

    m_stagingWidth = width;
    m_stagingHeight = height;
}

void D3D11App::PresentCanvas(const uint8_t* data, int width, int height, int stride) {
    if (!m_pStagingTextures[0] || !m_pSwapChain || !m_pD3DDeviceContext)
        return;

    // 尺寸不匹配时重建
    if ((UINT)width != m_stagingWidth || (UINT)height != m_stagingHeight) {
        CreateWindowSizeDependentResources();
        if (!m_pStagingTextures[0])
            return;
    }

    // 轮换暂存纹理：本帧写入的这张，GPU 上一次读的是另一张，避免 Map 等待
    ID3D11Texture2D* staging = m_pStagingTextures[m_stagingIndex];
    m_stagingIndex = (m_stagingIndex + 1) % STAGING_TEXTURE_COUNT;

    // Map 暂存纹理，写入 CPU 画布数据
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    HRESULT hr = m_pD3DDeviceContext->Map(staging, 0, D3D11_MAP_WRITE, 0, &mapped);
    if (SUCCEEDED(hr)) {
        const int rowBytes = width * 4;
        if ((int)mapped.RowPitch == stride) {
            memcpy(mapped.pData, data, (size_t)rowBytes * height);
        } else {
            const uint8_t* src = data;
            uint8_t* dst = (uint8_t*)mapped.pData;
            for (int y = 0; y < height; y++) {
                memcpy(dst, src, rowBytes);
                src += stride;
                dst += mapped.RowPitch;
            }
        }
        m_pD3DDeviceContext->Unmap(staging, 0);

        // 将暂存纹理复制到交换链后缓冲
        ID3D11Texture2D* pBackBuffer = nullptr;
        hr = m_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&pBackBuffer);
        if (SUCCEEDED(hr)) {
            m_pD3DDeviceContext->CopyResource(pBackBuffer, staging);
            pBackBuffer->Release();
        }
    }

    m_pSwapChain->Present(FramePacingPolicy::PRESENT_SYNC_INTERVAL, 0);
}

void D3D11App::DiscardDeviceResources() {
    for (auto& staging : m_pStagingTextures)
        SafeRelease(staging);
    SafeRelease(m_pCompositionVisual);
    SafeRelease(m_pCompositionTarget);
    SafeRelease(m_pCompositionDevice);
    SafeRelease(m_pSwapChain);
    SafeRelease(m_pD3DDevice);
    SafeRelease(m_pD3DDeviceContext);
}

void D3D11App::Run() {
    while (m_fRunning) {
        MSG msg;
        if (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        else {
            DrawScene();
        }
    }
}

void D3D11App::OnDestroy() {
    saveSettings();
    m_fRunning = FALSE;
}


LRESULT D3D11App::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: {
        LPCREATESTRUCT pcs = (LPCREATESTRUCT)lParam;
        D3D11App* pApp = (D3D11App*)pcs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)pApp);
        WTSRegisterSessionNotification(hwnd,NOTIFY_FOR_THIS_SESSION);
        return TRUE;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 400;
        mmi->ptMinTrackSize.y = 300;
        return S_OK;
    }
    case WM_CONTEXTMENU: {
        if (auto* closing = reinterpret_cast<D3D11App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            closing && closing->m_inputSuspended)
            return S_OK;
        if (lParam == -1) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            int x = (rc.right - rc.left) / 2;
            int y = (rc.bottom - rc.top) / 2;
            POINT point{ x, y };
            ClientToScreen(hwnd, &point);
            ShowContextMenu(hwnd, point.x, point.y);
        }
        else {
            ShowContextMenu(hwnd, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        }
        if (auto* app = reinterpret_cast<D3D11App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA)))
            app->OnContextMenuClosed();
        return S_OK;
    }
    }

    static TRACKMOUSEEVENT tme = {
        .cbSize = sizeof(TRACKMOUSEEVENT),
        .dwFlags = TME_LEAVE,
    };

    D3D11App* pApp = reinterpret_cast<D3D11App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!pApp)
        return DefWindowProcW(hwnd, message, wParam, lParam);

    if (pApp->m_inputSuspended) {
        switch (message) {
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
        case WM_MOUSEMOVE: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: case WM_CHAR:
            return 0;
        default: break;
        }
    }

    switch (message)
    {
    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_MAXIMIZE) {
            pApp->OnMaximizeRequested();
            return S_OK;
        }
        break;

    case WM_LBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_XBUTTONDOWN:
        pApp->OnMouseDown(message, static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)), wParam);
        return S_OK;

    case WM_LBUTTONUP:
    case WM_MBUTTONUP:
    case WM_RBUTTONUP:
    case WM_XBUTTONUP:
        pApp->OnMouseUp(message, static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)), wParam);
        return S_OK;

    case WM_MOUSEMOVE:
        if (!tme.hwndTrack) {
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
        }
        // 修饰键状态在 wParam；捕获后坐标可以为负，不能按无符号 WORD 解释。
        pApp->OnMouseMove(wParam, static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
        return S_OK;

    case WM_MOUSELEAVE:
        tme.hwndTrack = NULL;
        pApp->OnMouseLeave();
        break;

    case WM_MOUSEWHEEL:
        pApp->OnMouseWheel(LOWORD(wParam), HIWORD(wParam), LOWORD(lParam), HIWORD(lParam));
        return S_OK;

    case WM_KILLFOCUS:
        pApp->OnFocusLost();
        break;

    case WM_CAPTURECHANGED:
        if (reinterpret_cast<HWND>(lParam) != hwnd) pApp->OnCaptureLost();
        break;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        pApp->OnKeyDown(wParam);
        return S_OK;

    case WM_KEYUP:
    case WM_SYSKEYUP:
        pApp->OnKeyUp(wParam);
        return S_OK;

    case WM_DROPFILES:
        pApp->OnDropFiles(wParam);
        break;

    case WM_COMMAND:
        pApp->OnContextMenuCommand(wParam);
        break;
    case WM_APP + 67:
        // 快取会话的完成消息仅传值，不传跨线程裸指针。
        pApp->OnScreenPickerResult(wParam, lParam);
        return S_OK;

    case WM_SIZE:
        pApp->OnResize(LOWORD(lParam), HIWORD(lParam));
        pApp->PlaceFrostLayer();
        break;

    // 主窗口挪动、被激活抬到最上、显示隐藏时，毛玻璃层跟着回到它正下方
    case WM_WINDOWPOSCHANGED:
        if (pApp->m_frostLayer) pApp->PlaceFrostLayer();
        break;

    case WM_WTSSESSION_CHANGE:
        pApp->ApplyWindowBackgroundMode();GlobalVar::isNeedUpdateTheme=true;break;
    case WM_SETTINGCHANGE:
        GlobalVar::isSystemDarkMode = jarkUtils::getSystemDarkMode();
        GlobalVar::isCurrentUIDarkMode = GlobalVar::settingParameter.UI_Mode == 0 ? GlobalVar::isSystemDarkMode : (GlobalVar::settingParameter.UI_Mode == 2);
        GlobalVar::currentTheme = GlobalVar::isCurrentUIDarkMode ? deepTheme : lightTheme;
        GlobalVar::isNeedUpdateTheme = true;
        break;

    case WM_DESTROY:
    {
        WTSUnRegisterSessionNotification(hwnd);
        pApp->OnRequestExitOtherWindows();
        pApp->OnDestroy();
        PostQuitMessage(0);
        return S_OK;
    }
    break;
    }

    return DefWindowProcW(hwnd, message, wParam, lParam);
}


HMENU D3D11App::CreateContextMenu(HWND hwnd) {
    HMENU hMenu = CreatePopupMenu();
    MENUINFO mi = { sizeof(MENUINFO) };
    mi.fMask = MIM_STYLE;
    mi.dwStyle = MNS_NOCHECK;
    SetMenuInfo(hMenu, &mi);

    // 菜单分组（维护者 2026-11-30 重新规划，docs/规范/界面规范.md「右键菜单」一节）：
    //   打开 → 观看 → 颜色工具 → 文件（复制 / 文件管理 / 移至回收站）→ 加工与输出 → 程序 → 退出。
    // 看图时最常用的观看类放在最前；不常用的文件操作收进「文件管理」。
    // 只对特定图片有意义的项要么不出现（图层），要么置灰（保存到原图、反色在连续阅读中）。
    const auto* app=reinterpret_cast<D3D11App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));

    // ---- 打开 ----
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::openNewImage, getUIStringW(35));
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::openContainerFloder, getUIStringW(29));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    // ---- 观看 ----
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::toggleFullScreen, getUIStringW(38));
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::toggleExifDisplay, getUIStringW(28));
    AppendMenuW(hMenu, MF_STRING | (app && app->CanInvertDisplay() ? MF_ENABLED : MF_GRAYED),
        (UINT_PTR)ContextMenu::invertDisplay,
        app && app->IsDisplayInverted() ? trW(L"取消反色", L"Undo invert colors", L"取消反色") :
            trW(L"反色显示", L"Invert colors", L"反色顯示"));
    HMENU backgroundMenu = CreatePopupMenu();
    AppendMenuW(backgroundMenu, MF_STRING, (UINT_PTR)ContextMenu::backgroundTransparent, getUIStringW(43));
    AppendMenuW(backgroundMenu, MF_STRING, (UINT_PTR)ContextMenu::backgroundWhite, getUIStringW(44));
    AppendMenuW(backgroundMenu, MF_STRING, (UINT_PTR)ContextMenu::backgroundBlack, getUIStringW(45));
    AppendMenuW(backgroundMenu, MF_STRING, (UINT_PTR)ContextMenu::backgroundFrostedGlass, getUIStringW(46));
    const auto mode = BackgroundRenderer::normalizeMode(GlobalVar::settingParameter.backgroundMode);
    HMENU checkerMenu = CreatePopupMenu();
    const wchar_t* toneNames[] = {
        trW(L"跟随配色方案", L"Follow color scheme", L"跟隨配色方案"),
        trW(L"浅色", L"Light", L"淺色"), trW(L"深色", L"Dark", L"深色") };
    for (UINT i = 0; i < 3; ++i)
        AppendMenuW(checkerMenu, MF_STRING, (UINT)ContextMenu::backgroundCheckerAutomatic + i, toneNames[i]);
    if (mode == BackgroundMode::Checkerboard)
        CheckMenuRadioItem(checkerMenu, (UINT)ContextMenu::backgroundCheckerAutomatic,
            (UINT)ContextMenu::backgroundCheckerDark, (UINT)ContextMenu::backgroundCheckerAutomatic +
            (UINT)BackgroundOptions::tone(GlobalVar::settingParameter.reserve), MF_BYCOMMAND);
    AppendMenuW(backgroundMenu, MF_POPUP | (mode == BackgroundMode::Checkerboard ? MF_CHECKED : 0),
        (UINT_PTR)checkerMenu, trW(L"棋盘格", L"Checkerboard", L"棋盤格"));
    if (mode != BackgroundMode::Checkerboard)
        CheckMenuRadioItem(backgroundMenu, (UINT)ContextMenu::backgroundTransparent,
            (UINT)ContextMenu::backgroundFrostedGlass,
            (UINT)ContextMenu::backgroundTransparent + (UINT)mode, MF_BYCOMMAND);
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)backgroundMenu, getUIStringW(42));
    HMENU readerMenu = CreatePopupMenu();
    const auto* readingOptions = GlobalVar::settingParameter.reserve;
    const bool readingOn = readingOptions[ViewingOptions::READING] != 0;
    AppendMenuW(readerMenu, MF_STRING, (UINT_PTR)ContextMenu::readerToggle,
        readingOn ? trW(L"退出连续阅读", L"Exit continuous reading", L"退出連續閱讀") :
            trW(L"进入连续阅读", L"Enter continuous reading", L"進入連續閱讀"));
    AppendMenuW(readerMenu, MF_STRING, (UINT_PTR)ContextMenu::readerVertical, trW(L"纵向连续", L"Vertical", L"縱向連續"));
    AppendMenuW(readerMenu, MF_STRING, (UINT_PTR)ContextMenu::readerHorizontal, trW(L"横向连续", L"Horizontal", L"橫向連續"));
    AppendMenuW(readerMenu, MF_STRING, (UINT_PTR)ContextMenu::readerSingle, trW(L"单页", L"Single page", L"單頁"));
    AppendMenuW(readerMenu, MF_STRING, (UINT_PTR)ContextMenu::readerDouble, trW(L"双页", L"Double page", L"雙頁"));
    const UINT pairFlags = MF_STRING | (readingOn && readingOptions[ViewingOptions::DOUBLE_PAGE] ? MF_ENABLED : MF_GRAYED);
    AppendMenuW(readerMenu, pairFlags, (UINT_PTR)ContextMenu::readerPlaceLeft, trW(L"当前页放左边", L"Place current page left", L"目前頁放左邊"));
    AppendMenuW(readerMenu, pairFlags, (UINT_PTR)ContextMenu::readerPlaceRight, trW(L"当前页放右边", L"Place current page right", L"目前頁放右邊"));
    AppendMenuW(readerMenu, MF_STRING, (UINT_PTR)ContextMenu::readerPrevious, trW(L"上一组", L"Previous group", L"上一組"));
    AppendMenuW(readerMenu, MF_STRING, (UINT_PTR)ContextMenu::readerNext, trW(L"下一组", L"Next group", L"下一組"));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)readerMenu, trW(L"连续阅读", L"Continuous reading", L"連續閱讀"));
    const auto slideshowMenu=CreatePopupMenu();
    for(size_t i=0;i<SlideshowPolicy::INTERVAL_SECONDS.size();++i){
        const int seconds=SlideshowPolicy::INTERVAL_SECONDS[i];
        const auto caption=std::to_wstring(seconds)+trW(L" 秒",L" seconds",L" 秒");
        AppendMenuW(slideshowMenu,MF_STRING|(GlobalVar::settingParameter.pptTimeout==seconds?MF_CHECKED:0),UINT(ContextMenu::slideshowIntervalFirst)+i,caption.c_str());
    }
    AppendMenuW(hMenu,MF_POPUP,reinterpret_cast<UINT_PTR>(slideshowMenu),trW(L"幻灯片播放间隔",L"Slideshow interval",L"投影片播放間隔"));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    // ---- 颜色工具 ----
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::screenColorPicker,
        trW(L"取色…", L"Pick color…", L"取色…"));
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::colorEditor,
        trW(L"颜色面板…", L"Color panel…", L"色彩面板…"));
    for(const auto& [command,resource]:std::array<std::pair<ContextMenu,int>,2>{{{ContextMenu::screenColorPicker,IDR_SVG_PICKER_ICON},{ContextMenu::colorEditor,IDR_SVG_PALETTE_ICON}}}){
        MENUITEMINFOW item{sizeof(item)};item.fMask=MIIM_BITMAP;item.hbmpItem=colorMenuIcon(resource,GetDpiForWindow(hwnd),GlobalVar::isCurrentUIDarkMode);SetMenuItemInfoW(hMenu,UINT(command),FALSE,&item);
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    // ---- 文件 ----
    HMENU copyMenu = CreatePopupMenu();
    AppendMenuW(copyMenu, MF_STRING, (UINT_PTR)ContextMenu::copyImageData, getUIStringW(27));
    AppendMenuW(copyMenu, MF_STRING, (UINT_PTR)ContextMenu::copyImageFile,
        trW(L"复制文件（粘贴为原图文件）(&F)", L"Copy &file (paste the original file)", L"複製檔案（貼上為原圖檔案）(&F)"));
    AppendMenuW(copyMenu, MF_STRING, (UINT_PTR)ContextMenu::copyImagePath, getUIStringW(26));
    AppendMenuW(copyMenu, MF_STRING, (UINT_PTR)ContextMenu::copyImageInfo, getUIStringW(25));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)copyMenu, trW(L"复制", L"Copy", L"複製"));
    // 复制到 / 移动到指定位置。菜单整体是 MNS_NOCHECK，勾不了，当前目标就在文字前面加个圆点标出来。
    const auto buildTargetMenu = [&](bool move) {
        HMENU targetMenu = CreatePopupMenu();
        const auto& targets = GlobalVar::fileTargets.targets;
        const auto operation = move ? FileTargetConfig::Operation::Move : FileTargetConfig::Operation::Copy;
        const std::size_t active = FileTargetConfig::activeIndex(GlobalVar::fileTargets, operation);
        for (std::size_t index = 0; index < targets.size(); ++index) {
            std::wstring label = (index == active ? L"● " : L"    ") + FileTargetConfig::displayName(targets[index]);
            AppendMenuW(targetMenu, MF_STRING,
                static_cast<UINT_PTR>(move ? ContextMenu::moveToTargetFirst : ContextMenu::copyToTargetFirst) + index,
                label.c_str());
        }
        if (!targets.empty())
            AppendMenuW(targetMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(targetMenu, MF_STRING,
            static_cast<UINT_PTR>(move ? ContextMenu::moveToTargetChoose : ContextMenu::copyToTargetChoose),
            trW(L"选择位置…", L"Choose folder...", L"選擇位置…"));
        return targetMenu;
    };
    HMENU fileMenu = CreatePopupMenu();
    AppendMenuW(fileMenu, MF_POPUP, (UINT_PTR)buildTargetMenu(false), trW(L"复制到", L"Copy to", L"複製到"));
    AppendMenuW(fileMenu, MF_POPUP, (UINT_PTR)buildTargetMenu(true), trW(L"移动到", L"Move to", L"移動到"));
    AppendMenuW(fileMenu, MF_STRING, (UINT_PTR)ContextMenu::renameImage, getUIStringW(47));
    AppendMenuW(fileMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(fileMenu, MF_STRING, (UINT_PTR)ContextMenu::openFileProperties, getUIStringW(36));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)fileMenu, trW(L"文件管理", L"File", L"檔案管理"));
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::deleteImage, getUIStringW(30));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    // ---- 加工与输出 ----
    HMENU editMenu = CreatePopupMenu();
    for (std::size_t index = 0; index < GlobalVar::externalEditors.size(); ++index) {
        const auto& editor = GlobalVar::externalEditors[index];
        std::error_code editorError;
        const bool editorAvailable = std::filesystem::is_regular_file(editor.path, editorError);
        const std::wstring editorText = ExternalEditorConfig::menuLabel(editor, GlobalVar::settingParameter.UI_LANG);
        AppendMenuW(editMenu, MF_STRING | (editorAvailable ? MF_ENABLED : MF_GRAYED),
            static_cast<UINT_PTR>(ContextMenu::editImageFirst) + index, editorText.c_str());
    }
    if (!GlobalVar::externalEditors.empty())
        AppendMenuW(editMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(editMenu, MF_STRING, (UINT_PTR)ContextMenu::editImageChoose, getUIStringW(59));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)editMenu, getUIStringW(57));
    if(app && app->CanBrowseLayers()) AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::psdLayers,
        trW(L"图层与通道", L"Layers and channels", L"圖層與通道"));
    HMENU saveMenu = CreatePopupMenu();
    AppendMenuW(saveMenu, MF_STRING, (UINT_PTR)ContextMenu::saveImageCopy,
        trW(L"另存为副本…", L"Save as copy…", L"另存為副本…"));
    AppendMenuW(saveMenu, MF_STRING | (app && app->HasViewTransform() ? MF_ENABLED : MF_GRAYED),
        (UINT_PTR)ContextMenu::saveImageOriginal,
        trW(L"旋转/镜像保存到原图", L"Save rotation/mirror to original", L"旋轉/鏡像儲存至原圖"));
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)saveMenu, trW(L"保存", L"Save", L"儲存"));
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::printImage, getUIStringW(31));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    // ---- 程序 ----
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::openSetting, getUIStringW(32));
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::openHelp, getUIStringW(37));
    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::aboutSoftware, getUIStringW(33));
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    AppendMenuW(hMenu, MF_STRING, (UINT_PTR)ContextMenu::exitSoftware, getUIStringW(34));

    return hMenu;
}

void D3D11App::ShowContextMenu(HWND hwnd, int x, int y) {
    HMENU hMenu = CreateContextMenu(hwnd);
    POINT pt = { x, y };

    PopupMenuThemeScope popupMenuThemeScope(GlobalVar::isCurrentUIDarkMode);
    UINT flags = TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY;
    DWORD cmd = TrackPopupMenuEx(hMenu, flags, pt.x, pt.y, hwnd, NULL);

    if (cmd)
        PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);

    DestroyMenu(hMenu);
}
