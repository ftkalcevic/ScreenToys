// DesktopIcons.cpp - see DesktopIcons.h.
//
// The desktop is a shell folder view hosted by Explorer. We find it through
// IShellWindows, then ask its IFolderView for each item's position, and the
// shell item for its picture and display name.
#include "DesktopIcons.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <exdisp.h>
#include <commctrl.h>
#include <knownfolders.h>
#include <cstdarg>

#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")

using namespace dd;

namespace swat
{
    namespace
    {
        // Copies an HBITMAP (as returned by IShellItemImageFactory) into a
        // premultiplied BGRA Direct2D bitmap.
        ComPtr<ID2D1Bitmap> BitmapFromHbitmap(ID2D1DeviceContext* dc, HBITMAP hbmp)
        {
            ComPtr<ID2D1Bitmap> result;
            BITMAP bm{};
            if (!GetObjectW(hbmp, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0)
            {
                return result;
            }
            const int w = bm.bmWidth;
            const int h = std::abs(bm.bmHeight);
            std::vector<uint32_t> px(static_cast<size_t>(w) * h);

            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h; // top-down
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            HDC screen = GetDC(nullptr);
            const int lines = GetDIBits(screen, hbmp, 0, static_cast<UINT>(h), px.data(), &bi, DIB_RGB_COLORS);
            ReleaseDC(nullptr, screen);
            if (lines != h)
            {
                return result;
            }

            // Work out what kind of alpha we were given.
            bool anyAlpha = false;
            bool straight = false;
            for (uint32_t p : px)
            {
                const uint32_t a = p >> 24;
                if (a)
                {
                    anyAlpha = true;
                }
                if (((p >> 16) & 0xFF) > a || ((p >> 8) & 0xFF) > a || (p & 0xFF) > a)
                {
                    straight = true;
                }
            }
            for (uint32_t& p : px)
            {
                if (!anyAlpha)
                {
                    p |= 0xFF000000u; // no alpha channel at all: opaque
                }
                else if (straight)
                {
                    const uint32_t a = p >> 24;
                    const uint32_t r = ((p >> 16) & 0xFF) * a / 255;
                    const uint32_t g = ((p >> 8) & 0xFF) * a / 255;
                    const uint32_t b = (p & 0xFF) * a / 255;
                    p = (a << 24) | (r << 16) | (g << 8) | b;
                }
            }

            D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
            ComPtr<ID2D1Bitmap1> bitmap;
            if (SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)),
                px.data(), static_cast<UINT32>(w * 4), &props, &bitmap)))
            {
                result = bitmap;
            }
            return result;
        }
    }

    namespace
    {
        bool g_quiet = false; // positions-only reads (every few seconds): report failures only

        // Shows up in Visual Studio's Output window (or DebugView).
        void Trace(const wchar_t* fmt, ...)
        {
            wchar_t buf[512];
            va_list args;
            va_start(args, fmt);
            _vsnwprintf_s(buf, _TRUNCATE, fmt, args);
            va_end(args);
            OutputDebugStringW(L"[Swat icons] ");
            OutputDebugStringW(buf);
            OutputDebugStringW(L"\n");
        }

        // The desktop's list view: Progman (or a WorkerW) > SHELLDLL_DefView > SysListView32.
        HWND FindDesktopListView()
        {
            HWND list = nullptr;
            HWND defView = FindWindowExW(FindWindowW(L"Progman", nullptr), nullptr, L"SHELLDLL_DefView", nullptr);
            if (!defView)
            {
                for (HWND w = FindWindowExW(nullptr, nullptr, L"WorkerW", nullptr); w && !defView;
                    w = FindWindowExW(nullptr, w, L"WorkerW", nullptr))
                {
                    defView = FindWindowExW(w, nullptr, L"SHELLDLL_DefView", nullptr);
                }
            }
            if (defView)
            {
                list = FindWindowExW(defView, nullptr, L"SysListView32", nullptr);
            }
            return list;
        }
    }

    bool DesktopIcons::Load(ID2D1DeviceContext* dc, POINT origin, float scale, bool visuals)
    {
        m_icons.clear();
        m_scale = scale;
        m_visuals = visuals;
        g_quiet = !visuals;

        if (!m_dwrite)
        {
            if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()))))
            {
                return false;
            }
            if (FAILED(m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f * scale, L"", &m_format)))
            {
                return false;
            }
            m_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            m_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            m_format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            ComPtr<IDWriteInlineObject> ellipsis;
            if (SUCCEEDED(m_dwrite->CreateEllipsisTrimmingSign(m_format.Get(), &ellipsis)))
            {
                DWRITE_TRIMMING trimming{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                m_format->SetTrimming(&trimming, ellipsis.Get());
            }
            m_white = MakeBrush(dc, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
            m_shadow = MakeBrush(dc, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.75f));
        }

        if (LoadFromShellView(dc, origin))
        {
            if (!g_quiet) Trace(L"%d icons from the shell view", static_cast<int>(m_icons.size()));
            return true;
        }
        m_icons.clear();
        if (LoadFromListView(dc, origin))
        {
            if (!g_quiet) Trace(L"%d icons from the list view", static_cast<int>(m_icons.size()));
            return true;
        }
        m_icons.clear();
        Trace(L"no desktop icons found");
        return false;
    }

    void DesktopIcons::AddIcon(ID2D1DeviceContext* dc, IShellItem* item, const wchar_t* name, POINT cell,
        POINT origin, float cellW, float cellH, float iconPx)
    {
        const float scale = m_scale;
        DesktopIcon icon;
        const float x = static_cast<float>(cell.x - origin.x);
        const float y = static_cast<float>(cell.y - origin.y);
        icon.image = D2D1::RectF(x + (cellW - iconPx) * 0.5f, y + 3.0f * scale,
            x + (cellW + iconPx) * 0.5f, y + 3.0f * scale + iconPx);
        icon.label = D2D1::RectF(x + 1.0f, icon.image.bottom + 2.0f * scale,
            x + cellW - 1.0f, std::max(icon.image.bottom + 2.0f * scale + 12.0f * scale * 2.7f, y + cellH));

        if (!m_visuals)
        {
            m_icons.push_back(std::move(icon));
            return;
        }

        ComPtr<IShellItemImageFactory> factory;
        if (item && SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&factory))))
        {
            HBITMAP hbmp = nullptr;
            const SIZE size{ static_cast<LONG>(iconPx), static_cast<LONG>(iconPx) };
            if (SUCCEEDED(factory->GetImage(size, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hbmp)) && hbmp)
            {
                icon.bitmap = BitmapFromHbitmap(dc, hbmp);
                DeleteObject(hbmp);
            }
        }
        if (!icon.bitmap)
        {
            // No picture: use the stock "document" icon so there's still something to stand on.
            SHSTOCKICONINFO sii{};
            sii.cbSize = sizeof(sii);
            if (SUCCEEDED(SHGetStockIconInfo(SIID_DOCNOASSOC, SHGSI_ICON | SHGSI_LARGEICON, &sii)) && sii.hIcon)
            {
                ICONINFO ii{};
                if (GetIconInfo(sii.hIcon, &ii))
                {
                    if (ii.hbmColor)
                    {
                        icon.bitmap = BitmapFromHbitmap(dc, ii.hbmColor);
                        DeleteObject(ii.hbmColor);
                    }
                    if (ii.hbmMask)
                    {
                        DeleteObject(ii.hbmMask);
                    }
                }
                DestroyIcon(sii.hIcon);
            }
        }

        if (name && *name)
        {
            const float lw = icon.label.right - icon.label.left;
            const float lh = 12.0f * scale * 2.7f; // two lines at most
            m_dwrite->CreateTextLayout(name, static_cast<UINT32>(wcslen(name)), m_format.Get(), lw, lh, &icon.text);
        }
        m_icons.push_back(std::move(icon));
    }

    bool DesktopIcons::LoadFromShellView(ID2D1DeviceContext* dc, POINT origin)
    {
        const float scale = m_scale;

        // Find the desktop's folder view.
        ComPtr<IShellWindows> windows;
        HRESULT hr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows));
        if (FAILED(hr))
        {
            Trace(L"CoCreateInstance(ShellWindows) failed 0x%08X", static_cast<unsigned>(hr));
            return false;
        }
        VARIANT loc;
        VariantInit(&loc);
        loc.vt = VT_I4;
        loc.lVal = CSIDL_DESKTOP;
        VARIANT empty;
        VariantInit(&empty);
        long hwndLong = 0;
        ComPtr<IDispatch> dispatch;
        hr = windows->FindWindowSW(&loc, &empty, SWC_DESKTOP, &hwndLong, SWFO_NEEDDISPATCH, &dispatch);
        if (hr != S_OK || !dispatch)
        {
            Trace(L"FindWindowSW failed 0x%08X (running elevated?)", static_cast<unsigned>(hr));
            return false;
        }
        ComPtr<IServiceProvider> provider;
        ComPtr<IShellBrowser> browser;
        ComPtr<IShellView> view;
        ComPtr<IFolderView> folderView;
        if (FAILED(dispatch.As(&provider)) ||
            FAILED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
            FAILED(browser->QueryActiveShellView(&view)) ||
            FAILED(view.As(&folderView)))
        {
            Trace(L"could not get the desktop's IFolderView");
            return false;
        }

        HWND viewHwnd = nullptr;
        view->GetWindow(&viewHwnd);
        HWND listHwnd = viewHwnd ? FindWindowExW(viewHwnd, nullptr, L"SysListView32", nullptr) : nullptr;
        HWND coordHwnd = listHwnd ? listHwnd : viewHwnd;
        if (!coordHwnd || !IsWindowVisible(coordHwnd))
        {
            Trace(L"desktop view hidden (\"Show desktop icons\" is off?)");
            return false;
        }

        // Sizes: icon cell spacing and icon picture size.
        POINT spacing{ static_cast<LONG>(75 * scale), static_cast<LONG>(75 * scale) };
        folderView->GetSpacing(&spacing);
        int iconSize = 48;
        ComPtr<IFolderView2> folderView2;
        if (SUCCEEDED(folderView.As(&folderView2)))
        {
            FOLDERVIEWMODE mode{};
            folderView2->GetViewModeAndIconSize(&mode, &iconSize);
        }
        const float cellW = static_cast<float>(spacing.x);
        const float cellH = static_cast<float>(spacing.y);
        const float iconPx = std::min(iconSize * scale, cellW * 0.7f);

        ComPtr<IShellFolder> folder;
        if (FAILED(folderView->GetFolder(IID_PPV_ARGS(&folder))))
        {
            Trace(L"IFolderView::GetFolder failed");
            return false;
        }
        int count = 0;
        folderView->ItemCount(SVGIO_ALLVIEW, &count);
        count = std::min(count, 400);
        if (!g_quiet) Trace(L"shell view: %d items, cell %dx%d, icon %d", count, spacing.x, spacing.y, iconSize);

        for (int i = 0; i < count; ++i)
        {
            PITEMID_CHILD pidl = nullptr;
            if (FAILED(folderView->Item(i, &pidl)) || !pidl)
            {
                continue;
            }
            POINT pt{};
            const bool havePos = SUCCEEDED(folderView->GetItemPosition(pidl, &pt));
            ComPtr<IShellItem> item;
            const bool haveItem = SUCCEEDED(SHCreateItemWithParent(nullptr, folder.Get(), pidl, IID_PPV_ARGS(&item)));
            CoTaskMemFree(pidl);
            if (!havePos || !haveItem)
            {
                continue;
            }
            ClientToScreen(coordHwnd, &pt);
            PWSTR name = nullptr;
            if (m_visuals)
            {
                item->GetDisplayName(SIGDN_NORMALDISPLAY, &name);
            }
            AddIcon(dc, item.Get(), name, pt, origin, cellW, cellH, iconPx);
            CoTaskMemFree(name);
        }
        return !m_icons.empty();
    }

    bool DesktopIcons::LoadFromListView(ID2D1DeviceContext* dc, POINT origin)
    {
        const float scale = m_scale;
        HWND list = FindDesktopListView();
        if (!list || !IsWindowVisible(list))
        {
            Trace(L"desktop list view not found or hidden");
            return false;
        }
        const int count = std::min(static_cast<int>(SendMessageW(list, LVM_GETITEMCOUNT, 0, 0)), 400);
        if (count <= 0)
        {
            Trace(L"desktop list view is empty");
            return false;
        }
        const DWORD spacing = static_cast<DWORD>(SendMessageW(list, LVM_GETITEMSPACING, FALSE, 0));
        float cellW = static_cast<float>(LOWORD(spacing));
        float cellH = static_cast<float>(HIWORD(spacing));
        if (cellW < 16.0f || cellH < 16.0f)
        {
            cellW = cellH = 75.0f * scale;
        }
        const float iconPx = std::min(48.0f * scale, cellW * 0.7f);

        // The list view lives in Explorer: positions and labels have to be read
        // through a buffer in Explorer's memory.
        DWORD pid = 0;
        GetWindowThreadProcessId(list, &pid);
        HANDLE process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, pid);
        if (!process)
        {
            Trace(L"OpenProcess(explorer) failed %u", GetLastError());
            return false;
        }
        constexpr int kTextChars = 260;
        const SIZE_T bufSize = sizeof(LVITEMW) + sizeof(POINT) + kTextChars * sizeof(wchar_t);
        BYTE* remote = static_cast<BYTE*>(VirtualAllocEx(process, nullptr, bufSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!remote)
        {
            Trace(L"VirtualAllocEx failed %u", GetLastError());
            CloseHandle(process);
            return false;
        }
        BYTE* remoteItem = remote;
        BYTE* remotePoint = remote + sizeof(LVITEMW);
        BYTE* remoteText = remotePoint + sizeof(POINT);

        // Desktop folder items by display name, for the pictures.
        std::vector<std::pair<std::wstring, ComPtr<IShellItem>>> items;
        ComPtr<IShellItem> desktop;
        if (m_visuals && SUCCEEDED(SHGetKnownFolderItem(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&desktop))))
        {
            ComPtr<IEnumShellItems> e;
            if (SUCCEEDED(desktop->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&e))))
            {
                ComPtr<IShellItem> child;
                while (e->Next(1, child.ReleaseAndGetAddressOf(), nullptr) == S_OK)
                {
                    PWSTR name = nullptr;
                    if (SUCCEEDED(child->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name)
                    {
                        items.emplace_back(name, child);
                        CoTaskMemFree(name);
                    }
                }
            }
        }

        for (int i = 0; i < count; ++i)
        {
            SIZE_T done = 0;
            // Position.
            if (!SendMessageW(list, LVM_GETITEMPOSITION, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(remotePoint)))
            {
                continue;
            }
            POINT pt{};
            if (!ReadProcessMemory(process, remotePoint, &pt, sizeof(pt), &done))
            {
                continue;
            }
            // Label.
            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT;
            lvi.iItem = i;
            lvi.pszText = reinterpret_cast<LPWSTR>(remoteText);
            lvi.cchTextMax = kTextChars;
            wchar_t text[kTextChars] = {};
            if (WriteProcessMemory(process, remoteItem, &lvi, sizeof(lvi), &done) &&
                SendMessageW(list, LVM_GETITEMTEXTW, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(remoteItem)) > 0)
            {
                ReadProcessMemory(process, remoteText, text, sizeof(text) - sizeof(wchar_t), &done);
            }
            // The position is of the item's icon cell, in list view client coordinates.
            ClientToScreen(list, &pt);
            IShellItem* match = nullptr;
            for (const auto& entry : items)
            {
                if (_wcsicmp(entry.first.c_str(), text) == 0)
                {
                    match = entry.second.Get();
                    break;
                }
            }
            AddIcon(dc, match, text, pt, origin, cellW, cellH, iconPx);
        }

        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        CloseHandle(process);
        return !m_icons.empty();
    }

    void DesktopIcons::Update(float dt)
    {
        for (DesktopIcon& icon : m_icons)
        {
            icon.bump = std::max(0.0f, icon.bump - dt);
        }
    }

    void DesktopIcons::Bump(int index)
    {
        if (index >= 0 && index < static_cast<int>(m_icons.size()))
        {
            m_icons[index].bump = 0.35f;
        }
    }

    void DesktopIcons::Draw(ID2D1DeviceContext* dc)
    {
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        for (const DesktopIcon& icon : m_icons)
        {
            if (icon.gone)
            {
                continue;
            }
            // Squash down a little and spring back when landed on.
            float dy = 0.0f;
            if (icon.bump > 0.0f)
            {
                const float t = 1.0f - icon.bump / 0.35f;
                dy = 4.0f * m_scale * std::sin(t * kPi * 2.0f) * (1.0f - t);
            }
            if (icon.bitmap)
            {
                const D2D1_RECT_F r = D2D1::RectF(icon.image.left, icon.image.top + dy, icon.image.right, icon.image.bottom + dy);
                dc->DrawBitmap(icon.bitmap.Get(), &r, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, nullptr);
            }
            if (icon.text)
            {
                const D2D1_POINT_2F p = D2D1::Point2F(icon.label.left, icon.label.top + dy);
                dc->DrawTextLayout(D2D1::Point2F(p.x + 1.0f, p.y + 1.0f), icon.text.Get(), m_shadow.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                dc->DrawTextLayout(p, icon.text.Get(), m_white.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    }
}
