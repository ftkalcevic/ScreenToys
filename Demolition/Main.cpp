// Main.cpp - Window Demolition entry point.
//
// Freezes the desktop, then demolishes every window front-to-back. Your real
// windows are never touched: the show plays on an overlay, and when it's over
// (or you press Esc / click / Ctrl+Alt+Q) the overlay fades away.
#include "Demolition.h"

#include <objbase.h>

using namespace dd;

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int)
{
    InitProcessDpiAwareness();
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int exitCode = 0;
    try
    {
        // 1. Grab everything while the desktop is untouched.
        demo::DesktopSnapshot snapshot = demo::TakeSnapshot();

        // 2. Cover the screen. The overlay takes the mouse so stray clicks
        //    can't land on windows you can't see; any click ends the show.
        Overlay overlay;
        OverlayOptions options;
        options.title = L"Window Demolition";
        options.clickThrough = false;
        options.trayIcon = false;
        options.activate = true;
        overlay.Create(instance, options);

        demo::DemolitionShow show(overlay, snapshot);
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
