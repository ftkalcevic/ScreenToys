// Overlay.cpp - see Overlay.h.
#include "Overlay.h"
#include "AppIcon.h"

#include <shellapi.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace dd
{
    namespace
    {
        const wchar_t* kClassName = L"DesktopToysOverlayWindow";

        // The program's own icon (IDI_APPICON in its .rc file) at the given
        // size, picked from the sizes in the .ico. Falls back to the stock icon.
        HICON LoadAppIcon(HINSTANCE instance, int size)
        {
            HICON icon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                size, size, LR_DEFAULTCOLOR));
            return icon ? icon : static_cast<HICON>(CopyIcon(LoadIconW(nullptr, IDI_APPLICATION)));
        }
        constexpr UINT kTrayMessage = WM_APP + 1;
        constexpr UINT kTrayId = 1;
        constexpr int kHotkeyId = 1;
        constexpr UINT kMenuExit = 1;
        constexpr UINT kMenuScreenshot = 2;

        BOOL CALLBACK MonitorEnumProc(HMONITOR monitor, HDC, LPRECT, LPARAM param)
        {
            auto* list = reinterpret_cast<std::vector<MonitorInfo>*>(param);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(monitor, &mi))
            {
                list->push_back({ mi.rcMonitor, mi.rcWork });
            }
            return TRUE;
        }
    }

    void InitProcessDpiAwareness()
    {
        // Windows 10 1703+. Fall back to the older API if it is not available.
        if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
        {
            SetProcessDPIAware();
        }
    }

    std::vector<MonitorInfo> GetMonitors()
    {
        std::vector<MonitorInfo> list;
        EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, reinterpret_cast<LPARAM>(&list));
        return list;
    }

    Overlay::~Overlay()
    {
        RemoveTrayIcon();
        if (m_trayIcon)
        {
            DestroyIcon(m_trayIcon);
            m_trayIcon = nullptr;
        }
        if (m_hwnd)
        {
            if (m_hotkey)
            {
                UnregisterHotKey(m_hwnd, kHotkeyId);
            }
            SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
            DestroyWindow(m_hwnd);
            m_hwnd = nullptr;
        }
    }

    void Overlay::Create(HINSTANCE instance, const OverlayOptions& options)
    {
        m_options = options;
        m_instance = instance;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &Overlay::WndProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadAppIcon(instance, GetSystemMetrics(SM_CXICON));
        wc.hIconSm = LoadAppIcon(instance, GetSystemMetrics(SM_CXSMICON));
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc); // Fails harmlessly if already registered.

        m_origin.x = GetSystemMetrics(SM_XVIRTUALSCREEN);
        m_origin.y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        m_width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        m_height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        m_dpiScale = static_cast<float>(GetDpiForSystem()) / 96.0f;

        // WS_EX_NOREDIRECTIONBITMAP: content comes only from DirectComposition.
        // WS_EX_LAYERED + WS_EX_TRANSPARENT: mouse input passes through.
        // WS_EX_TOOLWINDOW: keeps it off the taskbar and Alt+Tab.
        DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED;
        if (m_options.clickThrough)
        {
            exStyle |= WS_EX_TRANSPARENT;
        }
        if (!m_options.activate)
        {
            exStyle |= WS_EX_NOACTIVATE;
        }

        m_hwnd = CreateWindowExW(exStyle, kClassName, m_options.title, WS_POPUP,
            m_origin.x, m_origin.y, m_width, m_height,
            nullptr, nullptr, instance, this);
        if (!m_hwnd)
        {
            ThrowIfFailed(HRESULT_FROM_WIN32(GetLastError()), "CreateWindowEx");
        }

        // A layered window must have its attributes set before it is shown.
        SetLayeredWindowAttributes(m_hwnd, 0, 255, LWA_ALPHA);

        CreateGraphics();

        m_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
        if (m_options.trayIcon)
        {
            AddTrayIcon();
        }
        // Ctrl+Alt+Q always quits.
        m_hotkey = RegisterHotKey(m_hwnd, kHotkeyId, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'Q') != FALSE;

        ShowWindow(m_hwnd, m_options.activate ? SW_SHOW : SW_SHOWNOACTIVATE);
        if (m_options.activate)
        {
            SetForegroundWindow(m_hwnd);
        }
        KeepTopmost();
    }

    void Overlay::CreateGraphics()
    {
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
            nullptr, 0, D3D11_SDK_VERSION, &m_d3d, nullptr, nullptr);
        if (FAILED(hr))
        {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                nullptr, 0, D3D11_SDK_VERSION, &m_d3d, nullptr, nullptr);
        }
        ThrowIfFailed(hr, "D3D11CreateDevice");

        ComPtr<IDXGIDevice> dxgiDevice;
        ThrowIfFailed(m_d3d.As(&dxgiDevice), "Query IDXGIDevice");

        ComPtr<IDXGIFactory2> dxgiFactory;
        ThrowIfFailed(CreateDXGIFactory2(0, IID_PPV_ARGS(&dxgiFactory)), "CreateDXGIFactory2");

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(m_width);
        desc.Height = static_cast<UINT>(m_height);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        ThrowIfFailed(dxgiFactory->CreateSwapChainForComposition(dxgiDevice.Get(), &desc, nullptr, &m_swapChain),
            "CreateSwapChainForComposition");

        D2D1_FACTORY_OPTIONS factoryOptions{};
        ThrowIfFailed(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
            &factoryOptions, reinterpret_cast<void**>(m_d2dFactory.GetAddressOf())), "D2D1CreateFactory");
        ThrowIfFailed(m_d2dFactory->CreateDevice(dxgiDevice.Get(), &m_d2dDevice), "ID2D1Factory1::CreateDevice");
        ThrowIfFailed(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_dc), "CreateDeviceContext");
        // Work in raw pixels: 1 DIP == 1 pixel.
        m_dc->SetDpi(96.0f, 96.0f);

        ComPtr<IDXGISurface2> surface;
        ThrowIfFailed(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)), "IDXGISwapChain1::GetBuffer");
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        ThrowIfFailed(m_dc->CreateBitmapFromDxgiSurface(surface.Get(), &props, &m_target), "CreateBitmapFromDxgiSurface");
        m_dc->SetTarget(m_target.Get());

        ThrowIfFailed(DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&m_dcompDevice)), "DCompositionCreateDevice");
        ThrowIfFailed(m_dcompDevice->CreateTargetForHwnd(m_hwnd, TRUE, &m_dcompTarget), "CreateTargetForHwnd");
        ThrowIfFailed(m_dcompDevice->CreateVisual(&m_dcompVisual), "CreateVisual");
        ThrowIfFailed(m_dcompVisual->SetContent(m_swapChain.Get()), "IDCompositionVisual::SetContent");
        ThrowIfFailed(m_dcompTarget->SetRoot(m_dcompVisual.Get()), "IDCompositionTarget::SetRoot");
        ThrowIfFailed(m_dcompDevice->Commit(), "IDCompositionDevice::Commit");
    }

    bool Overlay::PumpMessages()
    {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                m_quit = true;
                return false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return !m_quit;
    }

    ID2D1DeviceContext* Overlay::BeginDraw()
    {
        m_dc->BeginDraw();
        m_dc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        return m_dc.Get();
    }

    bool Overlay::EndDraw()
    {
        HRESULT hr = m_dc->EndDraw();
        if (FAILED(hr))
        {
            return false;
        }
        hr = m_swapChain->Present(1, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        {
            return false;
        }
        if (m_screenshotAt != 0 && GetTickCount64() >= m_screenshotAt)
        {
            m_screenshotAt = 0;
            CopyScreenToClipboard();
        }
        return true;
    }

    void Overlay::CopyScreenToClipboard()
    {
        // Grab what's on screen (the desktop with the overlay composed on top)
        // across every monitor, and put it on the clipboard as a bitmap.
        const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        HDC screen = GetDC(nullptr);
        if (!screen)
        {
            return;
        }
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP bitmap = CreateCompatibleBitmap(screen, w, h);
        bool ok = false;
        if (mem && bitmap)
        {
            HGDIOBJ old = SelectObject(mem, bitmap);
            ok = BitBlt(mem, 0, 0, w, h, screen, x, y, SRCCOPY | CAPTUREBLT) != FALSE;
            SelectObject(mem, old);
        }
        if (mem)
        {
            DeleteDC(mem);
        }
        ReleaseDC(nullptr, screen);

        if (ok && OpenClipboard(m_hwnd))
        {
            EmptyClipboard();
            if (SetClipboardData(CF_BITMAP, bitmap))
            {
                bitmap = nullptr; // the clipboard owns it now
            }
            CloseClipboard();
        }
        if (bitmap)
        {
            DeleteObject(bitmap);
        }
        MessageBeep(ok ? MB_OK : MB_ICONWARNING);
    }

    void Overlay::KeepTopmost()
    {
        if (m_hwnd)
        {
            SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
    }

    void Overlay::SetClickThrough(bool clickThrough)
    {
        m_options.clickThrough = clickThrough;
        if (!m_hwnd)
        {
            return;
        }
        LONG_PTR ex = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
        ex = clickThrough ? (ex | WS_EX_TRANSPARENT) : (ex & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT));
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, ex);
        SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    void Overlay::AddTrayIcon()
    {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = m_hwnd;
        nid.uID = kTrayId;
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = kTrayMessage;
        if (!m_trayIcon)
        {
            // Small icon size for the tray at the current DPI (16 px at 100%).
            const UINT dpi = GetDpiForWindow(m_hwnd);
            m_trayIcon = LoadAppIcon(m_instance, GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : 96));
        }
        nid.hIcon = m_trayIcon;
        wcsncpy_s(nid.szTip, m_options.title, _TRUNCATE);
        m_trayAdded = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    }

    void Overlay::RemoveTrayIcon()
    {
        if (m_trayAdded)
        {
            NOTIFYICONDATAW nid{};
            nid.cbSize = sizeof(nid);
            nid.hWnd = m_hwnd;
            nid.uID = kTrayId;
            Shell_NotifyIconW(NIM_DELETE, &nid);
            m_trayAdded = false;
        }
    }

    void Overlay::ShowTrayMenu()
    {
        HMENU menu = CreatePopupMenu();
        if (!menu)
        {
            return;
        }
        for (const TrayMenuItem& item : m_trayItems)
        {
            AppendMenuW(menu, MF_STRING | (item.enabled ? MF_ENABLED : MF_GRAYED), item.id, item.text.c_str());
        }
        if (!m_trayItems.empty())
        {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
        AppendMenuW(menu, MF_STRING, kMenuScreenshot, L"Copy screenshot to clipboard");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit  (Ctrl+Alt+Q)");
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(m_hwnd); // Required so the menu closes when clicking elsewhere.
        UINT cmd = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
            pt.x, pt.y, 0, m_hwnd, nullptr));
        PostMessageW(m_hwnd, WM_NULL, 0, 0);
        DestroyMenu(menu);
        if (cmd == kMenuExit)
        {
            m_quit = true;
        }
        else if (cmd == kMenuScreenshot)
        {
            // Wait for the menu to fade out and a couple of fresh frames first.
            m_screenshotAt = GetTickCount64() + 300;
        }
        else if (cmd != 0)
        {
            m_trayCommand = cmd;
        }
    }

    LRESULT CALLBACK Overlay::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_NCCREATE)
        {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            auto* self = static_cast<Overlay*>(cs->lpCreateParams);
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<Overlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self)
        {
            return self->HandleMessage(msg, wp, lp);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT Overlay::HandleMessage(UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == m_taskbarCreatedMsg && m_taskbarCreatedMsg != 0)
        {
            // Explorer restarted: put the tray icon back.
            if (m_options.trayIcon)
            {
                m_trayAdded = false;
                AddTrayIcon();
            }
            return 0;
        }

        switch (msg)
        {
        case WM_HOTKEY:
            if (wp == kHotkeyId)
            {
                m_quit = true;
            }
            return 0;

        case kTrayMessage:
            switch (LOWORD(lp))
            {
            case WM_RBUTTONUP:
            case WM_CONTEXTMENU:
            case WM_LBUTTONDBLCLK:
                ShowTrayMenu();
                break;
            }
            return 0;

        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            // A full-screen overlay that takes clicks covers the taskbar, so the
            // tray icon can't be reached: offer the same menu on a right-click.
            if (!m_options.clickThrough && m_options.trayIcon)
            {
                ShowTrayMenu();
            }
            return 0;

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            // With a menu, the right button opens it instead of quitting.
            if (!m_options.clickThrough && m_options.clickQuits && !(msg == WM_RBUTTONDOWN && m_options.trayIcon))
            {
                m_quit = true;
            }
            return 0;

        case WM_KEYDOWN:
            if (wp == VK_ESCAPE)
            {
                m_quit = true;
            }
            return 0;

        case WM_CLOSE:
            m_quit = true;
            return 0;

        case WM_DESTROY:
            return 0;
        }
        return DefWindowProcW(m_hwnd, msg, wp, lp);
    }
}
