// Overlay.cpp - see Overlay.h.
#include "Overlay.h"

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
        const wchar_t* kClassName = L"DancingDesktopOverlayWindow";
        constexpr UINT kTrayMessage = WM_APP + 1;
        constexpr UINT kTrayId = 1;
        constexpr int kHotkeyId = 1;
        constexpr UINT kMenuExit = 1;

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

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &Overlay::WndProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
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
        return true;
    }

    void Overlay::KeepTopmost()
    {
        if (m_hwnd)
        {
            SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        }
    }

    void Overlay::AddTrayIcon()
    {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = m_hwnd;
        nid.uID = kTrayId;
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = kTrayMessage;
        nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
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

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            if (!m_options.clickThrough)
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
