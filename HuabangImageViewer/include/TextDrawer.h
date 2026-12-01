#pragma once
#include "jarkUtils.h"
#include "TextRenderingPolicy.h"

// https://github.com/nothings/stb
// 整个工程只能一个源文件定义 STB_TRUETYPE_IMPLEMENTATION， 其他地方只需include
#include "stb_truetype.h"


class TextDrawer {
public:
    std::vector<std::vector<uint8_t>> asciiCache;

    TextDrawer() {}
    ~TextDrawer() {}

    void setLineGap(float percent);
    void setSize(int newSize);
    int getSize() const { return fontSize; }
    // 字重（FW_NORMAL / FW_SEMIBOLD …）。只影响走系统 ClearType 的那条路径和 measureWidth。
    void setWeight(int weight) { fontWeight = weight; }
    int getWeight() const { return fontWeight; }

    // str : UTF-8
    void putText(cv::Mat& img, const int x, const int y, const char* str, intUnion color,
        bool isAdaptiveFG = false, bool enhanceGlyphCoverage = true);

    //Rect {x, y, width, height}
    void putAlignCenter(cv::Mat& img, cv::Rect rect, const char* str, intUnion color,
        bool isAdaptiveFG = false, bool enhanceGlyphCoverage = true);

    //Rect {x, y, width, height}
    void putAlignLeft(cv::Mat& img, cv::Rect rect, const char* str, intUnion color,
        bool isAdaptiveFG = false, bool enhanceGlyphCoverage = true);

    // Draws complete multiline text inside rect without adding an ellipsis.
    void putWrappedLeft(cv::Mat& img, cv::Rect rect, const char* str, intUnion color,
        bool isAdaptiveFG = false, bool enhanceGlyphCoverage = true);

    // 用与绘制相同的字体（含中文字体回退）量出单行文字的像素宽度。排版时据此留足空间，
    // 不必按字符猜宽度——猜窄了 putAlignCenter 会把文字截成省略号。
    // reserveEllipsis 为自动省略绘制保留一个平均字符的边界余量，避免完整文字
    // 在刚好等于 DT_CALCRECT 的宽度里仍被 DT_END_ELLIPSIS 截断。
    int measureWidth(const char* str, bool reserveEllipsis = false) const;

private:
    bool hasInit = false;
    float scale = 0;
    float lineGapPercent = 0.1f;
    stbtt_fontinfo info{};

    int fontSize = 16;
    int fontWeight = 400;

    vector<uint8_t> wordBuff;
    vector<uint8_t> fontFileBuffer;

    bool Init();
    void drawNativeText(cv::Mat& img, cv::Rect rect, const char* str,
        intUnion color, UINT format);
    int putWord(cv::Mat& img, int x, int y, const int codePoint, intUnion color,
        bool isAdaptiveFG, bool enhanceGlyphCoverage);
};
