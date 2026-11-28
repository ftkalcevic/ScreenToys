// Overlay.h - a fullscreen, topmost, layered overlay window that spans every
// monitor and is rendered with Direct2D on a D3D11 / DirectComposition swap
// chain with per-pixel alpha.
#pragma once

#include "Util.h"

#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <dcomp.h>

namespace dd
{
    struct OverlayOptions
    {
        const wchar_t* title = L"Desktop Toys";
        // true:  mouse clicks pass straight through to the windows underneath.
        // false: the overlay takes the mouse; any click or Esc asks to quit.
        bool clickThrough = true;
        // When not click-through: does a mouse click ask to quit?
        bool clickQuits = true;
        // Show a notification-area icon with an Exit menu item.
        bool trayIcon = true;
        // Activate the overlay when shown (so it receives keyboard input).
        bool activate = false;
    };

    struct TrayMenuItem
    {
        UINT id = 0;          // command id (use values from 100 up)
        std::wstring text;
        bool enabled = true;
    };

    class Overlay
    {
    public:
        Overlay() = default;
        ~Overlay();
        Overlay(const Overlay&) = delete;
        Overlay& operator=(const Overlay&) = delete;

        // Creates the window and graphics. Throws std::runtime_error on failure.
        void Create(HINSTANCE instance, const OverlayOptions& options);

        // Pumps pending window messages. Returns false once the app should exit.
        bool PumpMessages();

        // Begin/End a frame. BeginDraw clears to fully transparent.
        ID2D1DeviceContext* BeginDraw();
        // Ends drawing and presents. Returns false if the device was lost.
        bool EndDraw();

        // Re-asserts topmost z-order (other topmost windows can push in front).
        void KeepTopmost();

        // Extra tray menu items, shown above Exit.
        void SetTrayMenu(const std::vector<TrayMenuItem>& items) { m_trayItems = items; }
        // The id of the tray menu item picked since the last call, or 0.
        UINT TakeTrayCommand() { const UINT c = m_trayCommand; m_trayCommand = 0; return c; }

        // Switch mouse click-through on or off at runtime.
        void SetClickThrough(bool clickThrough);

        bool QuitRequested() const { return m_quit; }
        void RequestQuit() { m_quit = true; }

        HWND Hwnd() const { return m_hwnd; }
        ID2D1DeviceContext* Dc() const { return m_dc.Get(); }
        ID2D1Factory1* Factory() const { return m_d2dFactory.Get(); }

        // Size of the overlay (the whole virtual screen) in physical pixels.
        int Width() const { return m_width; }
        int Height() const { return m_height; }
        // Screen coordinate of the overlay's top-left corner. Subtract this
        // from screen coordinates to get overlay (drawing) coordinates.
        POINT Origin() const { return m_origin; }

        // Rough UI scale factor (system DPI / 96).
        float DpiScale() const { return m_dpiScale; }

    private:
        static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
        LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);
        void CreateGraphics();
        void AddTrayIcon();
        void RemoveTrayIcon();
        void ShowTrayMenu();
        void CopyScreenToClipboard(); // the whole (virtual) screen as shown, overlay included

        HWND m_hwnd = nullptr;
        OverlayOptions m_options;
        int m_width = 0;
        int m_height = 0;
        POINT m_origin{};
        float m_dpiScale = 1.0f;
        bool m_quit = false;
        ULONGLONG m_screenshotAt = 0; // when to take a screenshot (once the menu has faded away), 0 = none
        bool m_trayAdded = false;
        HINSTANCE m_instance = nullptr;
        HICON m_trayIcon = nullptr; // Loaded from the exe's IDI_APPICON resource.
        bool m_hotkey = false;
        UINT m_taskbarCreatedMsg = 0;
        std::vector<TrayMenuItem> m_trayItems;
        UINT m_trayCommand = 0;

        ComPtr<ID3D11Device> m_d3d;
        ComPtr<IDXGISwapChain1> m_swapChain;
        ComPtr<ID2D1Factory1> m_d2dFactory;
        ComPtr<ID2D1Device> m_d2dDevice;
        ComPtr<ID2D1DeviceContext> m_dc;
        ComPtr<ID2D1Bitmap1> m_target;
        ComPtr<IDCompositionDevice> m_dcompDevice;
        ComPtr<IDCompositionTarget> m_dcompTarget;
        ComPtr<IDCompositionVisual> m_dcompVisual;
    };

    // Call once at the start of WinMain: per-monitor DPI awareness so that all
    // window rectangles and captures are in physical pixels.
    void InitProcessDpiAwareness();

    // Monitor rectangles (screen coordinates).
    struct MonitorInfo
    {
        RECT bounds;
        RECT work;
    };
    std::vector<MonitorInfo> GetMonitors();
}
