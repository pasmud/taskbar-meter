#pragma once

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <cwchar>

namespace meter {

// Compare against the physical monitor, not its work area. A normal maximized
// window ends at the taskbar. Borderless windows may be off by a pixel at scale.
inline bool coversScreen(const RECT &bounds, const RECT &screen) {
    return bounds.left <= screen.left + 1 && bounds.top <= screen.top + 1 &&
           bounds.right >= screen.right - 1 && bounds.bottom >= screen.bottom - 1;
}

inline bool shellSurface(HWND window) {
    if (window == GetDesktopWindow() || window == GetShellWindow()) return true;
    wchar_t name[64]{};
    GetClassNameW(window, name, 64);
    return !wcscmp(name, L"WorkerW") || !wcscmp(name, L"Progman") ||
           !wcscmp(name, L"Shell_TrayWnd") || !wcscmp(name, L"Shell_SecondaryTrayWnd");
}

inline bool coversDisplay(HWND window, const RECT &screen) {
    RECT bounds{};
    if (!window || !IsWindowVisible(window) || IsIconic(window) ||
        !GetWindowRect(window, &bounds) || !coversScreen(bounds, screen) ||
        shellSurface(window)) return false;

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked) return false;
    // Exclude invisible resize borders, particularly on maximized windows.
    RECT frame{};
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) &&
        !IsRectEmpty(&frame)) return coversScreen(frame, screen);
    return true;
}

class FullscreenGuard {
    HWND covering = nullptr;
public:
    bool blocked(HWND foreground, HMONITOR monitor, const RECT &screen) {
        // A focus transition or a click on a second display need not mean
        // the original fullscreen app has left the taskbar display.
        if (coversDisplay(foreground, screen)) {
            covering = foreground;
            return true;
        }
        if (!foreground || MonitorFromWindow(foreground, MONITOR_DEFAULTTONULL) != monitor) {
            if (coversDisplay(covering, screen)) return true;
            covering = nullptr;
            return false;
        }

        covering = nullptr;
        if (shellSurface(foreground) || IsIconic(foreground) || !IsWindowVisible(foreground)) return false;
        // Exclusive Direct3D may switch display mode before its window resizes.
        QUERY_USER_NOTIFICATION_STATE state{};
        return SUCCEEDED(SHQueryUserNotificationState(&state)) && state == QUNS_RUNNING_D3D_FULL_SCREEN;
    }
};

// Receive Windows accessibility notifications on our own UI thread. Nothing
// runs inside other applications. The normal meter timer is also a fallback
// if Windows cannot supply either notification.
class DisplayEvents {
    inline static HWND target = nullptr;
    inline static HWND watched = nullptr;
    inline static bool pending = false;
    HWINEVENTHOOK focus = nullptr, size = nullptr;

    static void CALLBACK changed(HWINEVENTHOOK, DWORD event, HWND window, LONG object,
                                 LONG child, DWORD, DWORD) {
        if (event == EVENT_OBJECT_LOCATIONCHANGE &&
            (window != watched || object != OBJID_WINDOW || child != CHILDID_SELF)) return;
        if (target && !pending) pending = PostMessageW(target, check, 0, 0) != FALSE;
    }
public:
    static constexpr UINT check = WM_APP + 73;

    void watch(HWND window) {
        if (watched == window) return;
        if (size) UnhookWinEvent(size);
        size = nullptr;
        watched = window;
        const auto thread = window ? GetWindowThreadProcessId(window, nullptr) : 0;
        if (thread && !shellSurface(window)) {
            size = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE,
                nullptr, changed, 0, thread, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        }
    }
    void start(HWND window) {
        target = window;
        focus = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, changed, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        watch(GetForegroundWindow());
    }
    void dispatch() {
        pending = false;
        watch(GetForegroundWindow());
    }
    void stop() {
        target = nullptr;
        if (focus) UnhookWinEvent(focus);
        focus = nullptr;
        watch(nullptr);
        pending = false;
    }
};

} // namespace meter
