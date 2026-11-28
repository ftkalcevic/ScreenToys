// Main.cpp - Window Demolition entry point.
//
// Freezes the desktop, then demolishes every window front-to-back. Your real
// windows are never touched: the show plays on an overlay, and when it's over
// (or you press Esc / click / Ctrl+Alt+Q) the overlay fades away.
#include "Demolition.h"

#include <objbase.h>
#include <cwctype>

using namespace dd;

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ LPWSTR cmdLine, _In_ int)
{
    InitProcessDpiAwareness();
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    // Rubble always falls to the bottom of the screen. Command line "window"
    // (or /window, -window, --window) piles it at the foot of each window instead.
    demo::ShowOptions showOptions;
    if (cmdLine)
    {
        std::wstring args(cmdLine);
        for (wchar_t& ch : args)
        {
            ch = static_cast<wchar_t>(towlower(ch));
        }
        showOptions.rubbleToFloor = args.find(L"window") == std::wstring::npos;
    }

    int exitCode = 0;
    try
    {
        // 1. Grab everything while the desktop is untouched.
        demo::DesktopSnapshot snapshot = demo::TakeSnapshot();

        // 2. Cover the screen. The overlay takes the mouse so stray clicks
        //    can't land on windows you can't see; a left click ends the show,
        //    a right click opens the menu (same as the tray icon's: copy a
        //    screenshot to the clipboard, or exit).
        Overlay overlay;
        OverlayOptions options;
        options.title = L"Window Demolition";
        options.clickThrough = false;
        options.trayIcon = true;
        options.activate = true;
        overlay.Create(instance, options);

        demo::DemolitionShow show(overlay, snapshot, showOptions);
        snapshot = demo::DesktopSnapshot{}; // Free the CPU copies.

        Timer timer;
        float topmostTimer = 0.0f;
        while (overlay.PumpMessages() && !show.Done())
        {
            if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
            {
                break;
            }
            const float dt = timer.Tick();
            topmostTimer += dt;
            if (topmostTimer > 1.0f)
            {
                overlay.KeepTopmost();
                topmostTimer = 0.0f;
            }
            show.Update(dt);
            if (!show.Render())
            {
                break; // Graphics device lost (driver reset etc.).
            }
        }
    }
    catch (const std::exception& e)
    {
        ShowError(e.what());
        exitCode = 1;
    }

    if (SUCCEEDED(coInit))
    {
        CoUninitialize();
    }
    return exitCode;
}
