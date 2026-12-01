#pragma once
#include <windows.h>
#include <shlobj.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// 「复制文件」：把当前图片文件本身放进剪贴板（和在资源管理器里选中文件按 Ctrl+C 一样，维护者 2026-12-01）。
// 粘贴到资源管理器 = 复制出一份原文件；粘贴到聊天软件 / 浏览器（ChatGPT、微信等）= 作为原图附件发出去，
// 不经过解码再编码，画质、EXIF、动图、透明度都原样保留。「复制图片」放的是屏幕上那一帧的像素，两者不同。
//
// 剪贴板里只放文件（CF_HDROP）和「首选操作 = 复制」，不放文字路径：有些输入框见到文字就先贴文字，
// 原图就发不出去了。要路径的话用「复制文件路径」。
namespace ClipboardFile {
    // CF_HDROP 的内容：DROPFILES 头 + 宽字符路径 + 两个结尾零（列表结束）。纯函数，单元测试直接测。
    inline std::vector<uint8_t> buildDropFiles(const std::wstring& path) {
        const std::size_t chars = path.size() + 2;   // 路径自己的结尾零 + 列表结束的零
        std::vector<uint8_t> data(sizeof(DROPFILES) + chars * sizeof(wchar_t), 0);
        auto* header = reinterpret_cast<DROPFILES*>(data.data());
        header->pFiles = sizeof(DROPFILES);
        header->fWide = TRUE;
        std::memcpy(data.data() + sizeof(DROPFILES), path.data(), path.size() * sizeof(wchar_t));
        return data;
    }

    inline HGLOBAL globalCopy(const void* bytes, std::size_t size) {
        HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size);
        if (!handle) return nullptr;
        if (void* target = GlobalLock(handle)) {
            std::memcpy(target, bytes, size);
            GlobalUnlock(handle);
            return handle;
        }
        GlobalFree(handle);
        return nullptr;
    }

    // 剪贴板是全机器共享的，别的程序可能正占着；重试几次再放弃。
    inline bool copyFile(HWND owner, const std::wstring& path) {
        if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
        bool opened = false;
        for (int attempt = 0; attempt < 10 && !(opened = OpenClipboard(owner) != FALSE); ++attempt) Sleep(15);
        if (!opened) return false;
        EmptyClipboard();
        const auto drop = buildDropFiles(path);
        HGLOBAL dropHandle = globalCopy(drop.data(), drop.size());
        bool ok = dropHandle && SetClipboardData(CF_HDROP, dropHandle);
        if (!ok && dropHandle) GlobalFree(dropHandle);
        if (ok) {
            // 告诉资源管理器这是「复制」不是「剪切」，粘贴后原文件还在
            const DWORD effect = DROPEFFECT_COPY;
            if (HGLOBAL effectHandle = globalCopy(&effect, sizeof(effect)))
                if (!SetClipboardData(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT), effectHandle))
                    GlobalFree(effectHandle);
        }
        CloseClipboard();
        return ok;
    }
}
