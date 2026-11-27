// WindowEnum.cpp - see WindowEnum.h.
#include "WindowEnum.h"

#include <dwmapi.h>

#pragma comment(lib, "dwmapi.lib")

namespace dd
{
    namespace
    {
        struct EnumState
        {
            const EnumOptions* options;
            std::vector<TopWindow>* result;
            RECT virtualScreen;
        };

        bool IsCloaked(HWND hwnd)
        {
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
            {
                return cloaked != 0;
            }
            return false;
        }

        bool ClassIs(const wchar_t* cls, const wchar_t* name)
        {
            return _wcsicmp(cls, name) == 0;
        }

        BOOL CALLBACK EnumProc(HWND hwnd, LPARAM param)
        {
            auto* state = reinterpret_cast<EnumState*>(param);
            const EnumOptions& opt = *state->options;

            if (state->result->size() >= opt.maxWindows)
            {
                return FALSE;
            }
            if (hwnd == opt.exclude || !IsWindowVisible(hwnd) || IsIconic(hwnd) || IsCloaked(hwnd))
            {
                return TRUE;
            }

            wchar_t cls[128] = {};
            GetClassNameW(hwnd, cls, 128);

            // The desktop itself and shell plumbing are never "buildings".
            if (ClassIs(cls, L"Progman") || ClassIs(cls, L"WorkerW") ||
                ClassIs(cls, L"DancingDesktopOverlayWindow") ||
                ClassIs(cls, L"Windows.UI.Core.CoreWindow"))
            {
                return TRUE;
            }

            const bool isTaskbar = ClassIs(cls, L"Shell_TrayWnd") || ClassIs(cls, L"Shell_SecondaryTrayWnd");
            if (isTaskbar && !opt.includeTaskbars)
            {
                return TRUE;
            }

            const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (!isTaskbar)
            {
                // Tool windows and click-through overlays (other apps' HUDs etc.).
                if ((exStyle & WS_EX_TOOLWINDOW) || (exStyle & WS_EX_TRANSPARENT))
                {
                    return TRUE;
                }
                // Fully transparent layered windows.
                if (exStyle & WS_EX_LAYERED)
                {
                    BYTE alpha = 255;
                    DWORD flags = 0;
                    if (GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) && (flags & LWA_ALPHA) && alpha == 0)
                    {
                        return TRUE;
                    }
                }
            }

            TopWindow w;
            w.hwnd = hwnd;
            w.isTaskbar = isTaskbar;
            w.isMaximized = IsZoomed(hwnd) != FALSE;
            if (!GetWindowRect(hwnd, &w.windowRect) || !GetVisibleFrame(hwnd, w.frame))
            {
                return TRUE;
            }

            const int width = w.frame.right - w.frame.left;
            const int height = w.frame.bottom - w.frame.top;
            if (width < opt.minWidth || height < opt.minHeight)
            {
                return TRUE;
            }
            RECT onScreen{};
            if (!IntersectRect(&onScreen, &w.frame, &state->virtualScreen))
            {
                return TRUE;
            }

            state->result->push_back(w);
            return TRUE;
        }
    }

    bool GetVisibleFrame(HWND hwnd, RECT& frame)
    {
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
        {
            return true;
        }
        return GetWindowRect(hwnd, &frame) != FALSE;
    }

    std::vector<TopWindow> EnumerateTopWindows(const EnumOptions& options)
    {
        std::vector<TopWindow> result;
        EnumState state{};
        state.options = &options;
        state.result = &result;
        state.virtualScreen.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        state.virtualScreen.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        state.virtualScreen.right = state.virtualScreen.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        state.virtualScreen.bottom = state.virtualScreen.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
        EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&state));
        return result;
    }
}
