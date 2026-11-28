// Main.cpp - Army entry point.
//
// Freezes a copy of the desktop (windows and icons), then army vehicles drive
// along the bottom of the screen shelling it. Your real windows and icons are
// never touched: it all happens on the frozen copy, which covers the screen
// until you quit (Esc, Ctrl+Alt+Q, or right-click the tray icon > Exit).
#include "Army.h"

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

        // 2. Cover the screen. The overlay takes the mouse so clicks can't
        //    land on real windows hidden under the frozen copy.
        Overlay overlay;
        OverlayOptions options;
        options.title = L"Army (Esc to exit)";
        options.clickThrough = false;
        options.clickQuits = false;
        options.trayIcon = true;
        options.activate = true;
        overlay.Create(instance, options);

        army::Army army(overlay, snapshot);
        snapshot = demo::DesktopSnapshot{}; // free the CPU copies

        Timer timer;
        float topmostTimer = 0.0f;
        while (overlay.PumpMessages() && !army.Done())
        {
            const float dt = timer.Tick();
            topmostTimer += dt;
            if (topmostTimer > 1.0f)
            {
                overlay.KeepTopmost();
                topmostTimer = 0.0f;
            }
            army.OnCommand(overlay.TakeTrayCommand());
            army.Update(dt);
            if (!army.Render())
            {
                break; // graphics device lost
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
