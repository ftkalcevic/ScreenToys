// Main.cpp - SWAT Team entry point.
//
// Runs until you pick Exit from the tray icon or press Ctrl+Alt+Q. The overlay
// is click-through, so you can keep using your desktop while the team works.
// Tray menu "Demolish the windows!" sends the team in to blow up every window
// (a one-off show on a frozen copy of the desktop); "Restore desktop" ends it.
//
// Optional command line: number of agents, e.g. "Swat.exe 10" (default 6).
#include "Swat.h"

#include <objbase.h>

using namespace dd;

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ LPWSTR cmdLine, _In_ int)
{
    InitProcessDpiAwareness();
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int count = 6;
    if (cmdLine && *cmdLine)
    {
        const int n = _wtoi(cmdLine);
        if (n > 0 && n <= 50)
        {
            count = n;
        }
    }

    int exitCode = 0;
    try
    {
        Overlay overlay;
        OverlayOptions options;
        options.title = L"SWAT Team (right-click to exit)";
        options.clickThrough = true;
        options.clickQuits = false; // during the demolition mission clicks are just swallowed
        options.trayIcon = true;
        options.activate = false;
        overlay.Create(instance, options);

        swat::Team team(overlay, count);

        Timer timer;
        float topmostTimer = 0.0f;
        while (overlay.PumpMessages())
        {
            const float dt = timer.Tick();
            topmostTimer += dt;
            if (topmostTimer > 1.0f)
            {
                overlay.KeepTopmost();
                topmostTimer = 0.0f;
            }
            team.OnCommand(overlay.TakeTrayCommand());
            team.Update(dt);
            if (!team.Render())
            {
                break; // Graphics device lost.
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
