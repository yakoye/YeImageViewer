#pragma once

#include "MatWindow.h"
#include "PrintAdjustments.h"
#include "PrintLayout.h"
#include "TextDrawer.h"
#include "SettingsTheme.h"
#include "SoftShapes.h"

// 全局变量存储UI状态
struct PrintParams {
    //double topMargin = 5.0;       // 上边距百分比
    //double bottomMargin = 5.0;    // 下边距百分比
    //double leftMargin = 5.0;      // 左边距百分比
    //double rightMargin = 5.0;     // 右边距百分比
    //int layoutMode = 0;           // 0=适应, 1=填充, 2=原始比例
    uint32_t brightness = 100;      // 亮度调整 (0 ~ 200)
    uint32_t contrast = 100;        // 对比度调整 (0 ~ 200)
    uint32_t colorMode = 1;         // 颜色模式 0:彩色  1:黑白  2:黑白文档 3:黑白抖动(二值像素)
    bool invertColors = false;      // 是否反相
    int rotation = 0;               // 打印时再额外顺时针转几个 90°（只对这一次）
    PrintLayout::FitMode fitMode = PrintLayout::FitMode::Fit;
    int percent = PrintLayout::DEFAULT_PERCENT;   // 自定义尺寸：以「适应页面」为 100%
    PrintLayout::Orientation orientation = PrintLayout::Orientation::Auto;

    bool confirmed = false;       // 用户点击确认
    bool saveToFile = false;      // 保存到文件
    bool mousePressing = false;   // 鼠标左键是否按住状态
    bool mousePressingBrightnessBar = false;
    bool mousePressingContrastBar = false;
    bool mousePressingPercentBar = false;
    cv::Mat previewImage;         // 预览图像

};

class Printer : public MatWindow {
private:
    static inline const wchar_t* windowsClassName = L"HuabangImageViewerPrinterWnd";

    const int winWidth = 800;
    const int winHeight = 950;

    PrintParams params{};
    TextDrawer textDrawer;
    TextDrawer smallText;

    // 新增的两行选项（旋转/纸张、尺寸）和预览区。绘制与命中共用这些矩形。
    static constexpr int OPTION_TOP = 150;
    static constexpr int PREVIEW_TOP = 250;
    static inline const cv::Rect rotateLabelRect{ 0, 150, 90, 50 };
    static inline const cv::Rect rotateLeftRect{ 90, 155, 110, 40 };
    static inline const cv::Rect rotateRightRect{ 205, 155, 110, 40 };
    static inline const cv::Rect rotateValueRect{ 318, 150, 72, 50 };
    static inline const cv::Rect paperLabelRect{ 392, 150, 86, 50 };
    static inline const cv::Rect orientationRects[3]{
        { 480, 155, 104, 40 }, { 587, 155, 104, 40 }, { 694, 155, 104, 40 } };
    static inline const cv::Rect sizeLabelRect{ 0, 200, 90, 50 };
    static inline const cv::Rect fitModeRects[3]{
        { 90, 205, 120, 40 }, { 213, 205, 120, 40 }, { 336, 205, 100, 40 } };
    static inline const cv::Rect percentBarRect{ 452, 212, 236, 26 };
    static inline const cv::Rect percentValueRect{ 696, 200, 102, 50 };

    // 默认打印机的纸张（0.1 mm），预览按它的比例画页面。取不到就当 A4。
    int paperWidthTenthMm = 2100;
    int paperHeightTenthMm = 2970;
    HGLOBAL m_devMode = nullptr;
    HGLOBAL m_devNames = nullptr;
    cv::Mat m_inputBgrMat;  // 输入的图像
    cv::Mat m_uiCanvas;     // UI 画布
    // 统一界面第三批（docs/规范/统一界面设计.md）：原来顶上两行按钮和拖动条是资源图切片（中英各一套、深色靠反相），
    // 现在全部按设置窗口的令牌现画：分段控件、次按钮、主按钮、圆角滑杆。命中区域和以前完全一样。
    static const SettingsTheme::Colors& theme() { return SettingsTheme::get(GlobalVar::isCurrentUIDarkMode); }
    explicit Printer(std::nullptr_t){Init();}

    void Init() {
        textDrawer.setSize(24);
        smallText.setSize(20);

        m_uiCanvas = cv::Mat(winHeight, winWidth, CV_8UC4, jarkUtils::to_cv_scalar(theme().page));

        params.brightness = GlobalVar::settingParameter.printerBrightness;
        params.contrast = GlobalVar::settingParameter.printerContrast;
        params.colorMode = GlobalVar::settingParameter.printercolorMode;
        params.invertColors = GlobalVar::settingParameter.printerInvertColors;

        // 异常情况则恢复默认值
        if (params.brightness > 200) params.brightness = 100;
        if (params.contrast > 200) params.contrast = 100;
        if (params.colorMode > 3) params.colorMode = 1;

        const uint32_t* options = GlobalVar::settingParameter.reserve;
        params.fitMode = static_cast<PrintLayout::FitMode>(std::min<uint32_t>(
            options[PrintOptions::FIT_MODE], static_cast<uint32_t>(PrintLayout::FitMode::Custom)));
        params.percent = PrintLayout::clampPercent(static_cast<int>(
            std::min<uint32_t>(options[PrintOptions::PERCENT], 100000u)));
        params.orientation = static_cast<PrintLayout::Orientation>(std::min<uint32_t>(
            options[PrintOptions::ORIENTATION], static_cast<uint32_t>(PrintLayout::Orientation::Landscape)));
    }

    static cv::Mat rotateQuarter(const cv::Mat& image, int quarterTurns) {
        switch (((quarterTurns % 4) + 4) % 4) {
        case 1: { cv::Mat out; cv::rotate(image, out, cv::ROTATE_90_CLOCKWISE); return out; }
        case 2: { cv::Mat out; cv::rotate(image, out, cv::ROTATE_180); return out; }
        case 3: { cv::Mat out; cv::rotate(image, out, cv::ROTATE_90_COUNTERCLOCKWISE); return out; }
        default: return image;
        }
    }

    // 常见纸张的尺寸（0.1 mm）。认不出的按 A4。
    static bool paperSizeTenthMm(short paper, int& width, int& height) {
        switch (paper) {
        case DMPAPER_LETTER: width = 2159; height = 2794; return true;
        case DMPAPER_LEGAL: width = 2159; height = 3556; return true;
        case DMPAPER_A3: width = 2970; height = 4200; return true;
        case DMPAPER_A4: width = 2100; height = 2970; return true;
        case DMPAPER_A5: width = 1480; height = 2100; return true;
        case DMPAPER_B4: width = 2500; height = 3540; return true;
        case DMPAPER_B5: width = 1820; height = 2570; return true;
        default: return false;
        }
    }

    // 取默认打印机的设置：预览要纸张比例，正式打印时再把纸张方向写进去交给打印对话框。
    void loadDefaultPrinter() {
        PRINTDLGW pd{};
        pd.lStructSize = sizeof(pd);
        pd.Flags = PD_RETURNDEFAULT;
        if (!PrintDlgW(&pd))
            return;
        m_devMode = pd.hDevMode;
        m_devNames = pd.hDevNames;
        if (auto* mode = m_devMode ? static_cast<DEVMODEW*>(GlobalLock(m_devMode)) : nullptr) {
            int width = 0, height = 0;
            if ((mode->dmFields & DM_PAPERWIDTH) && (mode->dmFields & DM_PAPERLENGTH) &&
                mode->dmPaperWidth > 0 && mode->dmPaperLength > 0) {
                width = mode->dmPaperWidth;
                height = mode->dmPaperLength;
            }
            else if (mode->dmFields & DM_PAPERSIZE) {
                paperSizeTenthMm(mode->dmPaperSize, width, height);
            }
            if (width > 0 && height > 0) {
                paperWidthTenthMm = std::min(width, height);
                paperHeightTenthMm = std::max(width, height);
            }
            GlobalUnlock(m_devMode);
        }
    }

    void releasePrinterHandles() {
        if (m_devMode) GlobalFree(m_devMode);
        if (m_devNames) GlobalFree(m_devNames);
        m_devMode = m_devNames = nullptr;
    }

    // 旋转之后这次打印要不要横放纸张。
    bool wantsLandscape(int imageWidth, int imageHeight) const {
        int width = 0, height = 0;
        PrintLayout::rotatedSize(imageWidth, imageHeight, params.rotation, width, height);
        return PrintLayout::landscapePage(params.orientation, width, height);
    }

    // 预览区里的「纸」：按纸张比例和方向缩进预览区，四周留 16 像素。
    cv::Rect previewPageRect(int imageWidth, int imageHeight) const {
        const bool landscape = wantsLandscape(imageWidth, imageHeight);
        const double paperW = landscape ? paperHeightTenthMm : paperWidthTenthMm;
        const double paperH = landscape ? paperWidthTenthMm : paperHeightTenthMm;
        const int areaW = winWidth - 32, areaH = winHeight - PREVIEW_TOP - 32;
        const double scale = std::min(areaW / paperW, areaH / paperH);
        const int w = std::max(1, static_cast<int>(std::lround(paperW * scale)));
        const int h = std::max(1, static_cast<int>(std::lround(paperH * scale)));
        return { (winWidth - w) / 2, PREVIEW_TOP + (winHeight - PREVIEW_TOP - h) / 2, w, h };
    }

    // 预览里图片画在画布的哪里。离屏测试也用它核对像素。
    cv::Rect previewImageRect() const {
        if (params.previewImage.empty()) return {};
        int width = 0, height = 0;
        PrintLayout::rotatedSize(params.previewImage.cols, params.previewImage.rows, params.rotation, width, height);
        const auto page = previewPageRect(params.previewImage.cols, params.previewImage.rows);
        const auto layout = PrintLayout::layoutOnPage(width, height, page.width, page.height,
            params.fitMode, params.percent);
        if (!layout.valid) return {};
        return { page.x + layout.destX, page.y + layout.destY, layout.destWidth, layout.destHeight };
    }

    static int percentFromX(int x) {
        const double t = std::clamp(static_cast<double>(x - percentBarRect.x) / percentBarRect.width, 0.0, 1.0);
        return PrintLayout::clampPercent(static_cast<int>(std::lround(
            PrintLayout::MIN_PERCENT + t * (PrintLayout::MAX_PERCENT - PrintLayout::MIN_PERCENT))));
    }

    // 选项按钮：选中 = 强调色描边、正文色；未选 = 卡片底 + 淡描边、次要文字色
    void drawOptionButton(const cv::Rect& rect, const char* text, bool selected) {
        const auto& t = theme();
        if (selected) SoftShapes::fillOutlined(m_uiCanvas, rect, t.segmentOn, t.accent, SettingsTheme::RADIUS_CONTROL, 2);
        else SoftShapes::fillOutlined(m_uiCanvas, rect, t.card, t.cardBorder, SettingsTheme::RADIUS_CONTROL, 1);   // 浅色主题下控件底和页底同色，用卡片底 + 淡描边
        smallText.putAlignCenter(m_uiCanvas, rect, text, selected ? t.text : t.textMuted);
    }
    // 动作按钮（左转 / 右转 / 另存为）：次按钮，卡片底 + 控件描边
    void drawActionButton(const cv::Rect& rect, const char* text) {
        const auto& t = theme();
        SoftShapes::fillOutlined(m_uiCanvas, rect, t.card, t.controlBorder, SettingsTheme::RADIUS_CONTROL, 1);
        smallText.putAlignCenter(m_uiCanvas, rect, text, t.text);
    }
    // 顶上一行：颜色模式（4 段）、正色 / 反色（2 段）、另存为、打印（主按钮）。
    // 命中仍按原来的 100 像素一列（见 onLButtonDown / onLButtonUp）。
    void drawTopControls() {
        const auto& t = theme();
        cv::rectangle(m_uiCanvas, cv::Rect(0, 0, winWidth, OPTION_TOP), jarkUtils::to_cv_scalar(t.page), -1);
        const char* modes[4]{ tr("彩色", "Color", "彩色"), tr("黑白", "Grayscale", "黑白"),
            tr("黑白文档", "Document", "黑白文件"), tr("黑白抖动", "Dither", "黑白抖動") };
        for (int i = 0; i < 4; ++i)
            drawOptionButton({ i * 100 + 4, 8, 92, 34 }, modes[i], static_cast<int>(params.colorMode) == i);
        drawOptionButton({ 404, 8, 92, 34 }, tr("正色", "Normal", "正色"), !params.invertColors);
        drawOptionButton({ 504, 8, 92, 34 }, tr("反色", "Inverted", "反色"), params.invertColors);
        drawActionButton({ 604, 8, 92, 34 }, tr("另存为", "Save as", "另存新檔"));
        const cv::Rect print{ 704, 8, 92, 34 };
        SoftShapes::fillRounded(m_uiCanvas, print, t.accent, SettingsTheme::RADIUS_CONTROL);
        smallText.putAlignCenter(m_uiCanvas, print, tr("打印", "Print", "列印"), t.onAccent);

        // 两条拖动条：标签 / 数值 / 滑杆（滑杆热区仍是 x 250~750）
        const char* names[2]{ tr("亮度", "Brightness", "亮度"), tr("对比度", "Contrast", "對比"), };
        const uint32_t values[2]{ params.brightness, params.contrast };
        for (int i = 0; i < 2; ++i) {
            const int y = 50 + i * 50;
            smallText.putAlignLeft(m_uiCanvas, { 16, y + 10, 100, 30 }, names[i], t.text);
            textDrawer.putAlignLeft(m_uiCanvas, { 120, y + 10, 120, 30 }, std::format("{:3} %", values[i]).c_str(), t.text);
            drawProgressBar(m_uiCanvas, { 250, y + 10, 500, 30 }, values[i] / 200.0);
        }
        cv::line(m_uiCanvas, { 0, OPTION_TOP - 1 }, { winWidth, OPTION_TOP - 1 }, SoftShapes::scalar(t.divider), 1);
    }

    void drawOptionRows() {
        cv::rectangle(m_uiCanvas, cv::Rect(0, OPTION_TOP, winWidth, PREVIEW_TOP - OPTION_TOP),
            jarkUtils::to_cv_scalar(theme().page), -1);
        const auto fg = theme().text;
        smallText.putAlignCenter(m_uiCanvas, rotateLabelRect, tr("旋转", "Rotate", "旋轉"), fg);
        drawActionButton(rotateLeftRect, tr("左转 90°", "Left 90°", "左轉 90°"));
        drawActionButton(rotateRightRect, tr("右转 90°", "Right 90°", "右轉 90°"));
        smallText.putAlignCenter(m_uiCanvas, rotateValueRect,
            std::format("{}°", (((params.rotation % 4) + 4) % 4) * 90).c_str(), fg);

        smallText.putAlignCenter(m_uiCanvas, paperLabelRect, tr("纸张", "Paper", "紙張"), fg);
        const char* orientationNames[3]{ tr("自动", "Auto", "自動"),
            tr("纵向", "Portrait", "縱向"), tr("横向", "Landscape", "橫向") };
        for (int i = 0; i < 3; ++i)
            drawOptionButton(orientationRects[i], orientationNames[i],
                static_cast<int>(params.orientation) == i);

        smallText.putAlignCenter(m_uiCanvas, sizeLabelRect, tr("尺寸", "Size", "尺寸"), fg);
        const char* fitNames[3]{ tr("适应页面", "Fit page", "適應頁面"),
            tr("铺满页面", "Fill page", "鋪滿頁面"), tr("自定义", "Custom", "自訂") };
        for (int i = 0; i < 3; ++i)
            drawOptionButton(fitModeRects[i], fitNames[i], static_cast<int>(params.fitMode) == i);

        drawProgressBar(m_uiCanvas, percentBarRect, static_cast<double>(params.percent - PrintLayout::MIN_PERCENT) /
            (PrintLayout::MAX_PERCENT - PrintLayout::MIN_PERCENT));
        smallText.putAlignCenter(m_uiCanvas, percentValueRect, std::format("{} %", params.percent).c_str(),
            params.fitMode == PrintLayout::FitMode::Custom ? fg : theme().textMuted);
    }

    void drawPreview(const cv::Mat& adjustedBgra) {
        cv::rectangle(m_uiCanvas, cv::Rect(0, PREVIEW_TOP, winWidth, winHeight - PREVIEW_TOP),
            jarkUtils::to_cv_scalar(theme().page), -1);
        const auto page = previewPageRect(adjustedBgra.cols, adjustedBgra.rows);
        // 纸永远是白的，深色界面也一样，不然看不出留白
        cv::rectangle(m_uiCanvas, page, cv::Scalar(255, 255, 255, 255), -1);
        cv::rectangle(m_uiCanvas, cv::Rect(page.x - 1, page.y - 1, page.width + 2, page.height + 2),
            jarkUtils::to_cv_scalar(theme().controlBorder), 1);

        const cv::Mat rotated = rotateQuarter(adjustedBgra, params.rotation);
        const auto layout = PrintLayout::layoutOnPage(rotated.cols, rotated.rows, page.width, page.height,
            params.fitMode, params.percent);
        if (!layout.valid) return;
        cv::Mat placed;
        cv::resize(rotated(cv::Rect(layout.srcX, layout.srcY, layout.srcWidth, layout.srcHeight)), placed,
            cv::Size(layout.destWidth, layout.destHeight), 0, 0, cv::INTER_AREA);
        placed.copyTo(m_uiCanvas(cv::Rect(page.x + layout.destX, page.y + layout.destY,
            layout.destWidth, layout.destHeight)));
    }

public:
    // 三语 × 浅深色把打印窗口画成 PNG，给改界面时人眼核对（--transform-render-selftest 的输出目录里 print-*.png）
    static void renderSamples(const std::filesystem::path& directory){
        const auto language=GlobalVar::settingParameter.UI_LANG;const bool dark=GlobalVar::isCurrentUIDarkMode;
        cv::Mat sample(600,900,CV_8UC3);for(int y=0;y<sample.rows;++y)for(int x=0;x<sample.cols;++x)sample.at<cv::Vec3b>(y,x)=cv::Vec3b(uint8_t(x*255/899),uint8_t(y*255/599),uint8_t(160));
        for(uint32_t lang=0;lang<3;++lang)for(bool theme:{false,true}){
            GlobalVar::settingParameter.UI_LANG=lang;GlobalVar::isCurrentUIDarkMode=theme;
            Printer printer(nullptr);printer.params.previewImage=sample;printer.params.colorMode=1;printer.drawingUI();
            std::vector<uchar> png;cv::imencode(".png",printer.m_uiCanvas,png);
            std::ofstream(directory/std::format("print-{}-{}.png",lang==0?"zh":lang==1?"en":"tw",theme?"dark":"light"),std::ios::binary).write(reinterpret_cast<const char*>(png.data()),png.size());
        }
        GlobalVar::settingParameter.UI_LANG=language;GlobalVar::isCurrentUIDarkMode=dark;
    }
    static bool offscreenPreviewTest(){
        const auto language=GlobalVar::settingParameter.UI_LANG;const bool dark=GlobalVar::isCurrentUIDarkMode;bool okay=true;
        for(uint32_t lang=0;lang<3;++lang)for(bool theme:{false,true}){
            GlobalVar::settingParameter.UI_LANG=lang;GlobalVar::isCurrentUIDarkMode=theme;
            Printer printer(nullptr);printer.params.colorMode=0;printer.params.brightness=printer.params.contrast=100;printer.params.invertColors=false;
            printer.params.previewImage=cv::Mat(800,800,CV_8UC3,cv::Scalar(60,100,140));printer.drawingUI();
            const cv::Rect placed=printer.previewImageRect();
            okay &= placed.width>0 && placed.y>=PREVIEW_TOP && placed.br().y<=printer.winHeight;
            if(placed.width>0){cv::Mat expected(placed.height,placed.width,CV_8UC4,cv::Scalar(60,100,140,255));
            okay &= cv::norm(printer.m_uiCanvas(placed),expected,cv::NORM_INF)==0;}
        }
        GlobalVar::settingParameter.UI_LANG=language;GlobalVar::isCurrentUIDarkMode=dark;return okay;
    }

    // 打印选项（论坛 121 楼）：旋转方向、纸张方向、铺满、自定义比例在预览里真的生效。
    // 预览和出纸共用 rotateQuarter / layoutOnPage，这里盯住预览这一侧的像素。
    static bool offscreenOptionsTest(){
        Printer printer(nullptr);printer.params.colorMode=0;printer.params.brightness=printer.params.contrast=100;printer.params.invertColors=false;
        printer.params.fitMode=PrintLayout::FitMode::Fit;printer.params.orientation=PrintLayout::Orientation::Auto;printer.params.percent=100;
        // 左红右蓝的横图。右转 90° 之后红在上、蓝在下，纸张自动转成纵向。
        cv::Mat image(200,400,CV_8UC3,cv::Scalar(0,0,255));image(cv::Rect(200,0,200,200)).setTo(cv::Scalar(255,0,0));
        printer.params.previewImage=image;bool okay=true;
        printer.params.rotation=1;printer.drawingUI();
        const cv::Rect placed=printer.previewImageRect();
        okay &= placed.width>0 && placed.height>placed.width;
        if(placed.width>0){
            const auto top=printer.m_uiCanvas.at<cv::Vec4b>(placed.y+placed.height/4,placed.x+placed.width/2);
            const auto bottom=printer.m_uiCanvas.at<cv::Vec4b>(placed.y+placed.height*3/4,placed.x+placed.width/2);
            okay &= top[2]>200 && top[0]<50 && bottom[0]>200 && bottom[2]<50;
        }
        auto page=[&]{return printer.previewPageRect(image.cols,image.rows);};
        okay &= page().height>page().width;
        // 不转：纸张自动横放
        printer.params.rotation=0;okay &= page().width>page().height;
        // 指定纵向则不跟着图片转
        printer.params.orientation=PrintLayout::Orientation::Portrait;okay &= page().height>page().width;
        // 铺满：图片盖满整张纸
        printer.params.fitMode=PrintLayout::FitMode::Fill;printer.drawingUI();
        okay &= printer.previewImageRect()==page();
        // 自定义 50%：边长约为适应页面的一半
        printer.params.fitMode=PrintLayout::FitMode::Fit;const int fitWidth=printer.previewImageRect().width;
        printer.params.fitMode=PrintLayout::FitMode::Custom;printer.params.percent=50;printer.drawingUI();
        okay &= std::abs(printer.previewImageRect().width*2-fitWidth)<=2;
        // 滑杆两端
        okay &= percentFromX(percentBarRect.x-50)==PrintLayout::MIN_PERCENT &&
            percentFromX(percentBarRect.br().x+50)==PrintLayout::MAX_PERCENT;
        return okay;
    }
    static inline volatile bool isWorking = false;
    static inline volatile HWND hwnd = nullptr;

    Printer(const cv::Mat& image) {
        requestExitFlag = false;
        isWorking = true;

        Init();
        PrintMatImage(image);
        GlobalVar::settingParameter.printerBrightness = params.brightness;
        GlobalVar::settingParameter.printerContrast = params.contrast;
        GlobalVar::settingParameter.printercolorMode = params.colorMode;
        GlobalVar::settingParameter.printerInvertColors = params.invertColors;
        GlobalVar::settingParameter.reserve[PrintOptions::FIT_MODE] = static_cast<uint32_t>(params.fitMode);
        GlobalVar::settingParameter.reserve[PrintOptions::PERCENT] = static_cast<uint32_t>(params.percent);
        GlobalVar::settingParameter.reserve[PrintOptions::ORIENTATION] = static_cast<uint32_t>(params.orientation);
        releasePrinterHandles();

        requestExitFlag = false;
        isWorking = false;
        hwnd = nullptr;
    }

    ~Printer() { releasePrinterHandles(); }

    static void requestExit() {
        if (hwnd)
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }

    // 灰度/BGR/BGRA统一到BGR
    cv::Mat matToBGR(const cv::Mat& image) {
        if (image.empty())
            return {};

        cv::Mat bgrMat;
        if (image.channels() == 1) {
            cv::cvtColor(image, bgrMat, cv::COLOR_GRAY2BGR);
        }
        else if (image.channels() == 3) {
            bgrMat = image.clone();
        }
        else if (image.channels() == 4) {
            // Alpha混合白色背景 (255, 255, 255)
            const int width = image.cols;
            const int height = image.rows;
            bgrMat = cv::Mat(height, width, CV_8UC3);
            for (int y = 0; y < height; y++) {
                const BYTE* srcRow = image.ptr<BYTE>(y);
                BYTE* desRow = bgrMat.ptr<BYTE>(y);

                for (int x = 0; x < width; x++) {
                    BYTE b = srcRow[x * 4];
                    BYTE g = srcRow[x * 4 + 1];
                    BYTE r = srcRow[x * 4 + 2];
                    BYTE a = srcRow[x * 4 + 3];

                    if (a == 0) {
                        desRow[x * 3] = 255;
                        desRow[x * 3 + 1] = 255;
                        desRow[x * 3 + 2] = 255;
                    }
                    else if (a == 255) {
                        desRow[x * 3] = b;
                        desRow[x * 3 + 1] = g;
                        desRow[x * 3 + 2] = r;
                    }
                    else {
                        desRow[x * 3] = static_cast<BYTE>((b * a + 255 * (255 - a) + 255) >> 8);     // B
                        desRow[x * 3 + 1] = static_cast<BYTE>((g * a + 255 * (255 - a) + 255) >> 8); // G
                        desRow[x * 3 + 2] = static_cast<BYTE>((r * a + 255 * (255 - a) + 255) >> 8); // R
                    }
                }
            }
        }

        return bgrMat;
    }

    // 均衡全图亮度 再调整亮度对比度 适合打印文档
    static cv::Mat balancedImageBrightness(const cv::Mat& input_img) {
        if (input_img.type() != CV_8UC3) {
            MessageBoxW(nullptr, L"balancedImageBrightness转换图像错误: 只接受BGR/CV_8UC3类型图像", getUIStringW(14), MB_OK | MB_ICONERROR);
            return {};
        }

        int kernel_size = std::max(input_img.cols, input_img.rows) / 20;
        if (kernel_size < 3)
            kernel_size = 3;

        // 确保核大小为奇数
        kernel_size |= 1;

        // 转换为灰度图像
        cv::Mat gray;
        if (input_img.channels() == 3) {
            cvtColor(input_img, gray, cv::COLOR_BGR2GRAY);
        }
        else {
            gray = input_img.clone();
        }

        // 估计背景（使用大核模糊）
        cv::Mat background;
        GaussianBlur(gray, background, cv::Size(kernel_size, kernel_size), 0);

        // 从原始图像中减去背景
        cv::Mat corrected;
        // 相当于：corrected = gray * 1 + background * (-1) + 128
        addWeighted(gray, 1.0, background, -1.0, 128, corrected);

        // 增强对比度（归一化到0-255范围）
        normalize(corrected, corrected, 0, 255, cv::NORM_MINMAX);
        corrected.convertTo(corrected, CV_8U);

        cvtColor(corrected, corrected, cv::COLOR_GRAY2BGR);
        return corrected;
    }


    // 将cv::Mat转换为HBITMAP
    HBITMAP MatToHBITMAP(const cv::Mat& image) {
        if (image.empty()) {
            MessageBoxW(nullptr, L"MatToHBITMAP转换图像错误: 空图像", getUIStringW(14), MB_OK | MB_ICONERROR);
            return nullptr;
        }
        if (image.type() != CV_8UC3) {
            MessageBoxW(nullptr, L"MatToHBITMAP转换图像错误: 只接受BGR/CV_8UC3类型图像", getUIStringW(14), MB_OK | MB_ICONERROR);
            return nullptr;
        }

        const int width = image.cols;
        const int height = image.rows;

        const int stride = (width * 3 + 3) & ~3;  // 4字节对齐

        // 准备BITMAPINFO结构
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = width;
        bmi.bmiHeader.biHeight = height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 24;          // 24位RGB
        bmi.bmiHeader.biCompression = BI_RGB;
        bmi.bmiHeader.biSizeImage = stride * height;

        // 创建DIB并复制数据
        HDC hdcScreen = GetDC(nullptr);
        void* pBits;
        HBITMAP hBitmap = CreateDIBSection(
            hdcScreen, &bmi, DIB_RGB_COLORS, &pBits, nullptr, 0);
        ReleaseDC(nullptr, hdcScreen);

        if (hBitmap) {
            for (int y = 0; y < height; y++) {
                const BYTE* srcRow = image.ptr<BYTE>(height - 1 - y);
                BYTE* dstRow = static_cast<BYTE*>(pBits) + y * stride;
                memcpy(dstRow, srcRow, stride);
            }
        }

        return hBitmap;
    }

    // 算法在 PrintAdjustments.h，那边有单元测试。这里只负责把 Mat 的数据
    // 指针和步长交过去。
    static void adjustBrightnessContrast(cv::Mat& src, uint32_t brightnessInt, uint32_t contrastInt) {
        if (src.empty() || src.type() != CV_8UC3)
            return;

        PrintAdjustments::applyBrightnessContrast(src.data, src.cols, src.rows, 3,
            src.step, brightnessInt, contrastInt);
    }

    // 图像处理 调整对比度 彩色 黑白
    static void ApplyImageAdjustments(cv::Mat& image, uint32_t brightness, uint32_t contrast, uint32_t colorMode, bool invertColors) {
        if (image.empty()) return;

        if (colorMode == 1 || colorMode == 3) { // 黑白、黑白抖动也需要先灰度
            cv::Mat gray;
            cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
            cv::cvtColor(gray, image, cv::COLOR_GRAY2BGR);
        }else if (colorMode == 2) {
            image = balancedImageBrightness(image);
        }

        // brightness: 0 ~ 200, 100是中间值，亮度不增不减
        // contrast:   0 ~ 200, 100是中间值，对比度不增不减
        adjustBrightnessContrast(image, brightness, contrast);

        if (colorMode == 3) // 最后处理 黑白抖动
            floydSteinbergDithering(image);

        if (invertColors) {
            // 走 PrintAdjustments 那一份：出图用的和测过的是同一段代码
            PrintAdjustments::invertColors(image.data, image.cols, image.rows,
                image.channels(), image.step);
        }
    }

    // 误差扩散抖动算法。算法在 PrintAdjustments.h，那边有单元测试。
    static void floydSteinbergDithering(cv::Mat& image) {
        cv::cvtColor(image, image, cv::COLOR_BGR2GRAY);
        PrintAdjustments::floydSteinbergDither(image.data, image.cols, image.rows, image.step);
        cv::cvtColor(image, image, cv::COLOR_GRAY2BGR);
    }

    // 滑杆：细轨道（控件描边色）+ 已选部分强调色 + 圆钮，和设置窗口的滑块同一个样子。rect 是热区，轨道画在它的竖直中线上。
    void drawProgressBar(cv::Mat& image, cv::Rect rect, double progress) {
        const auto& t = theme();
        progress = std::clamp(progress, 0.0, 1.0);
        const int trackH = 4, cy = rect.y + rect.height / 2;
        SoftShapes::fillRounded(image, { rect.x, cy - trackH / 2, rect.width, trackH }, t.controlBorder, trackH / 2);
        const int filled = static_cast<int>(std::lround(rect.width * progress));
        if (filled > 0) SoftShapes::fillRounded(image, { rect.x, cy - trackH / 2, filled, trackH }, t.accent, trackH / 2);
        const double knobX = rect.x + rect.width * progress;
        SoftShapes::fillDisc(image, knobX, cy, 9, t.card);
        SoftShapes::strokeDisc(image, knobX, cy, 9, 1.5, t.controlBorder);
        SoftShapes::fillDisc(image, knobX, cy, 5, t.accent);
    }

    // 反相
    cv::Mat toInvertedMat(const cv::Mat& src) {
        std::vector<cv::Mat> bgra(4);
        cv::split(src, bgra);

        // 仅对 B、G、R 通道取反 (255 - pixel_value)
        bgra[0] = 255 - bgra[0]; // B
        bgra[1] = 255 - bgra[1]; // G
        bgra[2] = 255 - bgra[2]; // R

        cv::Mat dst;
        cv::merge(bgra, dst);
        return dst;
    }

    void onPaint(HDC hdc) override {
        if (!m_uiCanvas.empty())
            blitMat(hdc, m_uiCanvas);
    }

    void onLButtonDown() override {
        params.mousePressing = true;

        if ((200 < m_x) && (m_x <= 800) && (50 < m_y) && (m_y < 100)) {
            params.mousePressingBrightnessBar = true;
            params.brightness = m_x < 250 ? 0 : (m_x > 750 ? 200 : ((m_x - 250) * 200 / 500));
            isNeedRefreshUI = true;
        }

        if ((200 < m_x) && (m_x <= 800) && (100 < m_y) && (m_y < 150)) {
            params.mousePressingContrastBar = true;
            params.contrast = m_x < 250 ? 0 : (m_x > 750 ? 200 : ((m_x - 250) * 200 / 500));
            isNeedRefreshUI = true;
        }

        if ((0 < m_x) && (m_x < 100) && (m_y < 50)) { // 彩色
            if (params.colorMode != 0) {
                if (params.colorMode >= 2) { // 若之前是黑白文档/抖动模式，则恢复默认亮度对比度
                    params.brightness = 100;
                    params.contrast = 100;
                }
                params.colorMode = 0;
                isNeedRefreshUI = true;
            }
        }

        if ((100 < m_x) && (m_x < 200) && (m_y < 50)) { // 黑白
            if (params.colorMode != 1) {
                if (params.colorMode >= 2) { // 若之前是黑白文档/抖动模式，则恢复默认亮度对比度
                    params.brightness = 100;
                    params.contrast = 100;
                }
                params.colorMode = 1;
                isNeedRefreshUI = true;
            }
        }

        if ((200 < m_x) && (m_x < 300) && (m_y < 50)) { // 黑白文档
            if (params.colorMode != 2) {
                params.colorMode = 2;
                params.brightness = 160;
                params.contrast = 180;
                isNeedRefreshUI = true;
            }
        }

        if ((300 < m_x) && (m_x < 400) && (m_y < 50)) { // 黑白抖动
            if (params.colorMode != 3) {
                params.colorMode = 3;
                params.brightness = 80;
                params.contrast = 100;
                isNeedRefreshUI = true;
            }
        }

        const cv::Point point(m_x, m_y);
        if (rotateLeftRect.contains(point)) {
            params.rotation = (params.rotation + 3) % 4;
            isNeedRefreshUI = true;
        }
        if (rotateRightRect.contains(point)) {
            params.rotation = (params.rotation + 1) % 4;
            isNeedRefreshUI = true;
        }
        for (int i = 0; i < 3; ++i) {
            if (orientationRects[i].contains(point)) {
                params.orientation = static_cast<PrintLayout::Orientation>(i);
                isNeedRefreshUI = true;
            }
            if (fitModeRects[i].contains(point)) {
                params.fitMode = static_cast<PrintLayout::FitMode>(i);
                isNeedRefreshUI = true;
            }
        }
        // 滑杆热区上下各放宽几像素，拖动它就是选了「自定义」
        if (cv::Rect(percentBarRect.x - 6, percentBarRect.y - 8, percentBarRect.width + 12,
                percentBarRect.height + 16).contains(point)) {
            params.mousePressingPercentBar = true;
            params.fitMode = PrintLayout::FitMode::Custom;
            params.percent = percentFromX(m_x);
            isNeedRefreshUI = true;
        }

        if ((400 < m_x) && (m_x < 500) && (m_y < 50)) { // 正色
            if (params.invertColors) {
                params.invertColors = false;
                isNeedRefreshUI = true;
            }
        }
        if ((500 < m_x) && (m_x < 600) && (m_y < 50)) { // 反色
            if (!params.invertColors) {
                params.invertColors = true;
                isNeedRefreshUI = true;
            }
        }
    }

    void onLButtonUp() override {
        params.mousePressing = false;
        params.mousePressingBrightnessBar = false;
        params.mousePressingContrastBar = false;
        params.mousePressingPercentBar = false;

        if ((600 < m_x) && (m_x < 700) && (m_y < 50)) { //另存为
            params.saveToFile = true;
        }
        if ((700 < m_x) && (m_x < 800) && (m_y < 50)) { // 确定按钮
            params.confirmed = true;
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        }
    }

    void onRButtonUp() override {
        if (GlobalVar::settingParameter.rightClickAction == 1) {
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        }
    }

    void onMouseMove(WPARAM keyState) override {
        if (params.mousePressing) {
            if (params.mousePressingBrightnessBar) {
                params.brightness = m_x < 250 ? 0 : (m_x > 750 ? 200 : ((m_x - 250) * 200 / 500));
                isNeedRefreshUI = true;
            }
            else if (params.mousePressingContrastBar) {
                params.contrast = m_x < 250 ? 0 : (m_x > 750 ? 200 : ((m_x - 250) * 200 / 500));
                isNeedRefreshUI = true;
            }
            else if (params.mousePressingPercentBar) {
                params.percent = percentFromX(m_x);
                isNeedRefreshUI = true;
            }
        }
    }

    void onMouseWheel(int delta) override {
        if ((100 < m_x) && (m_x < 800) && (50 < m_y) && (m_y < 100)) {
            params.brightness += (delta > 0) ? 1 : -1;
            isNeedRefreshUI = true;
            if (params.brightness > INT_MAX) params.brightness = 0;
            if (params.brightness > 200) params.brightness = 200;
        }
        else if ((100 < m_x) && (m_x < 800) && (100 < m_y) && (m_y < 150)) {
            params.contrast += (delta > 0) ? 1 : -1;
            isNeedRefreshUI = true;
            if (params.contrast > INT_MAX) params.contrast = 0;
            if (params.contrast > 200) params.contrast = 200;
        }
        else if (cv::Rect(percentBarRect.x - 6, 200, percentValueRect.br().x - percentBarRect.x + 6, 50)
                .contains(cv::Point(m_x, m_y))) {
            params.fitMode = PrintLayout::FitMode::Custom;
            params.percent = PrintLayout::clampPercent(params.percent + ((delta > 0) ? 5 : -5));
            isNeedRefreshUI = true;
        }
    }

    void onKeyDown(WPARAM key) override {
        if (key == VK_ESCAPE) {
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        }
    }

    void drawingUI() override {
        cv::Mat adjusted = params.previewImage.clone();
        ApplyImageAdjustments(adjusted, params.brightness, params.contrast, params.colorMode, params.invertColors);
        cv::cvtColor(adjusted, adjusted, cv::COLOR_BGR2BGRA);

        // 上面 150 是原有的按钮和两条拖动条，接着两行打印选项，下面是按纸张比例画的预览页
        drawPreview(adjusted);
        drawOptionRows();
        
        drawTopControls();
    }

    void idleTask() override {
        if (params.saveToFile) {
            params.saveToFile = false;

            std::thread saveImageThread([](cv::Mat image, PrintParams* params) {
                auto [filePath, isJPG] = jarkUtils::saveImageDialogW(getUIStringW(23));
                if (filePath.empty())
                    return;

                ApplyImageAdjustments(image, params->brightness, params->contrast, params->colorMode, params->invertColors);

                std::vector<uchar> buffer;
                if (cv::imencode(isJPG ? ".jpg" : ".png", image, buffer)) {
                    std::ofstream file(filePath, std::ios::binary);
                    if (file.is_open()) {
                        file.write(reinterpret_cast<const char*>(buffer.data()), buffer.size());
                        file.close();
                    }
                }
                }, m_inputBgrMat.clone(), &params);
            saveImageThread.detach();
        }
    }

    // 打印前预处理
    bool ImagePreprocessingForPrint() {
        if (m_inputBgrMat.empty() || m_inputBgrMat.type() != CV_8UC3) {
            return false;
        }

        // 按最长边缩进 winWidth 见方的预览画布。边长由 PrintLayout 算并保证至少 1 像素：
        // 以前这里只算缩放系数，一张 10000x1 的图高度会算成 0，预览窗口建不起来，
        // 点「打印」什么都不发生，也没有任何提示。
        const auto preview = PrintLayout::previewSize(m_inputBgrMat.cols, m_inputBgrMat.rows, winWidth);
        if (!preview.valid)
            return false;

        cv::resize(m_inputBgrMat, params.previewImage, cv::Size(preview.width, preview.height));

        if (params.previewImage.empty() || params.previewImage.rows <= 0 || params.previewImage.cols <= 0) {
            return false;
        }

        loadDefaultPrinter();

        // 创建UI窗口
        if (!createWindow(winWidth, winHeight, windowsClassName, getUIStringW(40)))
            return false;

        hwnd = m_hwnd;
        runMessageLoop();

        // 用户是否确定打印
        return params.confirmed;
    }


    // 打印图像函数
    void PrintMatImage(const cv::Mat& image) {
        m_inputBgrMat = matToBGR(image);

        if (m_inputBgrMat.empty()) {
            MessageBoxW(nullptr, L"图像转换到BGR发生错误", getUIStringW(14), MB_OK | MB_ICONERROR);
            return;
        }

        if (!jarkUtils::limitSizeTo16K(m_inputBgrMat)) {
            MessageBoxW(nullptr, L"调整图像尺寸发生错误", getUIStringW(14), MB_OK | MB_ICONERROR);
            return;
        }

        auto confirmFlag = ImagePreprocessingForPrint();

        if (!confirmFlag) { // 取消打印
            return;
        }

        // 初始化打印对话框
        PRINTDLGW pd{};
        pd.lStructSize = sizeof(pd);
        pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION;

        // 把这里选的纸张方向带进系统打印对话框，用户在那边还能再改。
        if (auto* mode = m_devMode ? static_cast<DEVMODEW*>(GlobalLock(m_devMode)) : nullptr) {
            mode->dmFields |= DM_ORIENTATION;
            mode->dmOrientation = wantsLandscape(m_inputBgrMat.cols, m_inputBgrMat.rows) ?
                DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
            GlobalUnlock(m_devMode);
        }
        pd.hDevMode = m_devMode;
        pd.hDevNames = m_devNames;

        // 显示打印对话框
        const BOOL accepted = PrintDlgW(&pd);
        // 对话框可能换了一块新的句柄回来，以返回的为准，析构时统一释放
        m_devMode = pd.hDevMode;
        m_devNames = pd.hDevNames;
        if (!accepted)
            return;
        if (!pd.hDC) {
            MessageBoxW(nullptr, L"无法获得打印机参数", getUIStringW(14), MB_OK | MB_ICONERROR);
            return;
        }

        // 准备文档信息
        DOCINFOW di{};
        di.cbSize = sizeof(di);
        di.lpszDocName = L"Huabang ImageViewer Printed Image";
        di.lpszOutput = nullptr;

        // 开始打印作业
        if (StartDocW(pd.hDC, &di) <= 0) {
            DeleteDC(pd.hDC);
            return;
        }

        // 开始新页面
        if (StartPage(pd.hDC) <= 0) {
            EndDoc(pd.hDC);
            DeleteDC(pd.hDC);
            MessageBoxW(nullptr, L"无法初始化打印业StartPage", getUIStringW(14), MB_OK | MB_ICONERROR);
            return;
        }

        // 获取打印页面尺寸
        int pageWidth = GetDeviceCaps(pd.hDC, HORZRES);
        int pageHeight = GetDeviceCaps(pd.hDC, VERTRES);

        // 旋转、尺寸模式与预览同一套算法。边长和偏移都由 PrintLayout 算，它保证至少
        // 1 像素、源矩形在图内、目标矩形整块落在页内——直接拿来建 ROI 不会越界。
        const cv::Mat rotated = rotateQuarter(m_inputBgrMat, params.rotation);
        const auto placement = PrintLayout::layoutOnPage(
            rotated.cols, rotated.rows, pageWidth, pageHeight, params.fitMode, params.percent);
        if (!placement.valid) {
            EndPage(pd.hDC);
            EndDoc(pd.hDC);
            DeleteDC(pd.hDC);
            MessageBoxW(nullptr, L"无法为该图像尺寸排版打印页面", getUIStringW(14), MB_OK | MB_ICONERROR);
            return;
        }

        // 缩放图像
        cv::Mat resized;
        const cv::Mat source = rotated(cv::Rect(placement.srcX, placement.srcY,
            placement.srcWidth, placement.srcHeight));
        cv::resize(source, resized, cv::Size(placement.destWidth, placement.destHeight), 0, 0,
            placement.destWidth < source.cols ? cv::INTER_AREA : cv::INTER_LINEAR);
        // 使用之前调整的参数处理图像
        ApplyImageAdjustments(resized, params.brightness, params.contrast, params.colorMode, params.invertColors);

        cv::Mat output(pageHeight, pageWidth, m_inputBgrMat.type(), cv::Scalar(255, 255, 255));
        cv::Mat roi(output, cv::Rect(placement.destX, placement.destY,
            placement.destWidth, placement.destHeight));
        resized.copyTo(roi);

        HBITMAP hBitmap = MatToHBITMAP(output);
        if (!hBitmap) {
            MessageBoxW(nullptr, L"无法转换图像到打印格式HBITMAP", getUIStringW(14), MB_OK | MB_ICONERROR);
            return;
        }

        // 创建内存DC
        HDC hdcMem = CreateCompatibleDC(pd.hDC);
        SelectObject(hdcMem, hBitmap);

        SetStretchBltMode(pd.hDC, COLORONCOLOR); // 尺寸一致，无需缩放
        SetBrushOrgEx(pd.hDC, 0, 0, nullptr);

        // 绘制到打印机DC
        StretchBlt(
            pd.hDC, 0, 0, pageWidth, pageHeight,
            hdcMem, 0, 0, pageWidth, pageHeight, SRCCOPY
        );

        // 清理资源
        DeleteDC(hdcMem);
        DeleteObject(hBitmap);

        // 结束页面和文档
        EndPage(pd.hDC);
        EndDoc(pd.hDC);
        DeleteDC(pd.hDC);

        return;
    }

};
