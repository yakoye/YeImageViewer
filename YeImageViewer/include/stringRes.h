#pragma once

const char* const getUIString(const uint32_t stringidx = 0);
const wchar_t* const getUIStringW(const uint32_t stringidx = 0);
// 指定语言取字符串（0 简体 / 1 English / 2 繁體）。设置窗口的搜索要三种语言一起匹配。
const char* const getUIStringIn(const uint32_t stringidx, const uint32_t language);
