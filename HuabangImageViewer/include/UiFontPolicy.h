#pragma once
#include <string_view>

// 界面字体怎么选（维护者 2026-12-01：「加粗看着不太正常」）。
//
// 原来一律 CreateFontW(..., 600 半粗, L"Segoe UI")。Segoe UI 没有汉字，汉字靠系统字体链接借微软雅黑来画；
// 雅黑只有常规（400）和粗体（700）两个字面，没有半粗，于是 GDI 把常规字「人工加粗」——笔画往外描一圈，
// 糊成一团、字形发胖，和旁边真正有半粗字面的英文 Segoe UI Semibold 也不搭。
//
// 规则：
//   · 常规字重不变（Segoe UI + 系统字体链接，和以前一模一样）；
//   · 加粗时文字里有汉字 / 全角符号 → 直接用「Microsoft YaHei UI」的真粗体（700），不让 GDI 人工加粗；
//   · 加粗的纯西文仍用 Segoe UI 半粗（它有真正的半粗字面）。
namespace UiFontPolicy {
    inline constexpr const wchar_t* LATIN_FACE = L"Segoe UI";
    inline constexpr const wchar_t* CJK_FACE = L"Microsoft YaHei UI";
    inline constexpr int REGULAR = 400;
    inline constexpr int CJK_BOLD = 700;   // 雅黑的真粗体字面

    constexpr bool isCjk(wchar_t c) {
        return (c >= 0x2E80 && c <= 0x9FFF) ||   // 部首、标点、假名、注音、汉字
            (c >= 0xAC00 && c <= 0xD7AF) ||       // 韩文
            (c >= 0xF900 && c <= 0xFAFF) ||       // 兼容汉字
            (c >= 0xFF00 && c <= 0xFFEF);         // 全角符号
    }
    constexpr bool hasCjk(std::wstring_view text) {
        for (wchar_t c : text) if (isCjk(c)) return true;
        return false;
    }

    struct Choice { const wchar_t* face; int weight; };
    constexpr Choice choose(std::wstring_view text, int requestedWeight) {
        if (requestedWeight > REGULAR && hasCjk(text)) return { CJK_FACE, CJK_BOLD };
        return { LATIN_FACE, requestedWeight };
    }
    // 一个字体对象要画多种文字（如颜色面板左栏）时，按界面语言选：中文界面用雅黑真粗体
    constexpr Choice chooseForLanguage(bool chineseUi, int requestedWeight) {
        if (requestedWeight > REGULAR && chineseUi) return { CJK_FACE, CJK_BOLD };
        return { LATIN_FACE, requestedWeight };
    }
}
