// WindowEnum.h - lists the visible top-level application windows.
#pragma once

#include "Util.h"

namespace dd
{
    struct TopWindow
    {
        HWND hwnd = nullptr;
        RECT frame{};      // Visible frame (DWM extended frame bounds), screen coordinates.
        RECT windowRect{}; // GetWindowRect (includes invisible resize borders).
        bool isTaskbar = false;
        bool isMaximized = false;
    };

    struct EnumOptions
    {
        HWND exclude = nullptr;      // Usually our own overlay.
        bool includeTaskbars = false;
        int minWidth = 40;
        int minHeight = 40;
        size_t maxWindows = 64;
    };

    // Returns windows front-to-back (index 0 is topmost in z-order).
    std::vector<TopWindow> EnumerateTopWindows(const EnumOptions& options);

    // Visible frame bounds of a window (falls back to GetWindowRect).
    bool GetVisibleFrame(HWND hwnd, RECT& frame);
}
