#pragma once

#include "jarkUtils.h"


class D3D11App {
public:
    explicit D3D11App(bool openImageOnCursorMonitor = false);
    virtual ~D3D11App();

    virtual HRESULT Initialize(HINSTANCE hInstance);
    void ShowInitialWindow();
    virtual void DrawScene() = 0;

    void Run();
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
    static HMENU CreateContextMenu(HWND hwnd);
    static void ShowContextMenu(HWND hwnd, int x, int y);

    virtual void OnMouseDown(WPARAM btnState, int x, int y, WPARAM wParam) = 0;
    virtual void OnMouseUp(WPARAM btnState, int x, int y, WPARAM wParam) = 0;
    virtual void OnMouseMove(WPARAM btnState, int x, int y) = 0;
    virtual void OnMouseLeave() = 0;
    virtual void OnMouseWheel(UINT nFlags, short zDelta, int x, int y) = 0;
    virtual void OnKeyDown(WPARAM keyValue) = 0;
    virtual void OnKeyUp(WPARAM keyValue) = 0;
    virtual void OnDropFiles(WPARAM wParam) = 0;
    virtual void OnContextMenuCommand(WPARAM wParam) = 0;
    virtual void OnContextMenuClosed() {}
    virtual void OnScreenPickerResult(WPARAM, LPARAM) {}
    virtual bool CanBrowseLayers() const { return false; }
    // 当前图有没有旋转或镜像：右键「保存 ▸ 旋转/镜像保存到原图」据此置灰。
    virtual bool HasViewTransform() const { return false; }
    // 「反色显示」的当前状态与可用性（连续阅读按页块绘制，不走反色，菜单置灰）。
    virtual bool IsDisplayInverted() const { return false; }
    virtual bool CanInvertDisplay() const { return false; }
    virtual void OnFocusLost() {}
    virtual void OnCaptureLost() {}
    virtual void OnMaximizeRequested() = 0;

    virtual void OnResize(UINT width, UINT height) = 0;
    virtual void OnRequestExitOtherWindows() = 0;
    virtual void OnDestroy();

protected:
    HRESULT CreateDeviceResources();
    void CreateWindowSizeDependentResources();
    void DiscardDeviceResources();
    void ApplyWindowBackgroundMode();
    void SetPresentationBackdrop(bool enabled);
    // 交换链是支持预乘 alpha 的 DirectComposition 表面：透明图片和毛玻璃靠它。
    bool IsCompositionAlphaActive() const { return m_compositionAlphaActive; }
    // 毛玻璃可用：DWM 材质或 Win10 兼容模糊申请成功，且存在 alpha 合成表面。
    bool IsFrostedGlassActive() const { return m_compositionAlphaActive && m_isFrostedGlassActive; }
    bool IsCompatibilityBlurActive() const {return m_compatibilityBlurActive;}
    // 毛玻璃只铺在图片所在的那块：传本帧图片在客户区里的矩形（空矩形=收起）。
    // 模糊放在主窗口正下方的一个无边框层窗口上，主窗口自己不再申请系统材质——
    // 否则 Windows 会把整个窗口背后都模糊掉，图片外那圈透明灰就和选黑/白/棋盘格时不一样了。
    void SetFrostRegion(const RECT& clientRect);
    bool IsBackgroundRemoteSession() const {return m_backgroundRemoteSession;}

    // 关闭淡出期间吞掉所有鼠标、键盘和右键菜单消息：窗口已经看不见了，但还要替背后的窗口挡住点击。
    void SetInputSuspended(bool suspended) { m_inputSuspended = suspended; }
    void SetWindowTransitionsDisabled(bool disabled) {
        if (!m_hWnd) return;
        const BOOL value = disabled ? TRUE : FALSE;
        DwmSetWindowAttribute(m_hWnd, DWMWA_TRANSITIONS_FORCEDISABLED, &value, sizeof(value));
    }

    // CPU 画布数据呈现到屏幕
    void PresentCanvas(const uint8_t* data, int width, int height, int stride);

    template<class Interface>
    void SafeRelease(Interface*& pInterfaceToRelease);

    void loadSettings(bool openImageOnCursorMonitor);

    // 窗口句柄已经有了、D3D 设备还没开始建的时刻。
    // 建设备要七十毫秒，这段时间业务层可以先把图片解码派出去，两件事并行跑。
    virtual void onWindowCreated() {}
    // 沉浸显示和全屏会把窗口撑满显示器，这时 GetWindowPlacement 的
    // rcNormalPosition 已经是显示器尺寸。业务层在这两种形态下交回进入前的
    // 普通窗口位置，保存时用它，否则「在沉浸/全屏里关闭」会把满屏当成普通窗口记下来。
    virtual bool framedPlacementForSave(WINDOWPLACEMENT&) const { return false; }
    void saveSettings() const;

protected:
    HINSTANCE m_hAppInst = nullptr;
    HWND m_hWnd = nullptr;
    std::wstring m_wndCaption = L"D3D11App";
    BOOL m_fRunning = TRUE;

    // D3D11 设备
    ID3D11Device* m_pD3DDevice = nullptr;
    ID3D11DeviceContext* m_pD3DDeviceContext = nullptr;
    // DXGI 交换链 (Win7 兼容)
    IDXGISwapChain* m_pSwapChain = nullptr;
    // CPU 可写暂存纹理，用于 CPU→GPU 数据传输。
    // 使用两张轮换：Map 暂存纹理需等待 GPU 读完上一次 CopyResource，
    // 单张会让每帧都发生一次 CPU-GPU 同步等待。
    static constexpr UINT STAGING_TEXTURE_COUNT = 2;
    ID3D11Texture2D* m_pStagingTextures[STAGING_TEXTURE_COUNT] = {};
    UINT m_stagingIndex = 0;
    // 暂存纹理尺寸
    UINT m_stagingWidth = 0;
    UINT m_stagingHeight = 0;
    // 所创设备特性等级
    D3D_FEATURE_LEVEL m_featureLevel;

    int winWidth = 800;
    int winHeight = 600;
    bool hasInitWinSize = false;
    bool m_isFrostedGlassActive = false;
    bool m_compatibilityBlurActive=false,m_backgroundRemoteSession=false;
    bool m_presentationBackdropRequested = false;
    HWND m_frostLayer = nullptr;   // 毛玻璃层窗口（见 SetFrostRegion）
    RECT m_frostRect{};            // 当前铺的区域（主窗口客户区坐标）
    bool m_frostShown = false;
    bool CreateFrostLayer(bool compatibility);
    void DestroyFrostLayer();
    void PlaceFrostLayer();
    bool m_compositionAlphaActive = false;
    bool m_inputSuspended = false;
    UINT m_swapChainBufferCount = 1;
    IDCompositionDevice* m_pCompositionDevice = nullptr;
    IDCompositionTarget* m_pCompositionTarget = nullptr;
    IDCompositionVisual* m_pCompositionVisual = nullptr;
    cv::Mat mainCanvas;
};
