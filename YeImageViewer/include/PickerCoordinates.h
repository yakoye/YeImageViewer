#pragma once
#include <windows.h>
#include <cstdint>
#include <string_view>

namespace PickerCoordinates {
struct Point {
    int64_t x=0,y=0;
    bool operator==(const Point&) const = default;
};
inline Point relative(int x,int y,int originX,int originY) {
    return {int64_t(x)-originX,int64_t(y)-originY};
}

// 会话开始前固定鼠标所在顶层窗口；覆盖层出现后不再用 WindowFromPoint 找原点。
// 仅重新抓屏时更新同一窗口的位置，快照和坐标属于同一时刻。
class WindowReference {
    HWND window=nullptr;
    DWORD process=0,thread=0;
public:
    POINT origin{};
    bool valid=false;
    void capture(POINT cursor) {
        window=GetAncestor(WindowFromPoint(cursor),GA_ROOT);
        thread=GetWindowThreadProcessId(window,&process);
        wchar_t name[128]{};GetClassNameW(window,name,128);
        if(window==GetDesktopWindow() || window==GetShellWindow() ||
            std::wstring_view(name)==L"WorkerW" || std::wstring_view(name)==L"Progman")window=nullptr;
        update();
    }
    void update() {
        valid=false;DWORD currentProcess=0;
        const DWORD currentThread=GetWindowThreadProcessId(window,&currentProcess);
        if(!window || !IsWindow(window) || !IsWindowVisible(window) || IsIconic(window) ||
            currentProcess!=process || currentThread!=thread)return;
        RECT client{};POINT next{};
        if(!GetClientRect(window,&client) || client.right<=0 || client.bottom<=0 || !ClientToScreen(window,&next))return;
        origin=next;valid=true;
    }
};
}
