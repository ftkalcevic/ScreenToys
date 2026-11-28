// DesktopIcons.h - reads the desktop icons (position, picture and label) from
// the shell so the SWAT team can play on them once the windows are gone.
#pragma once

#include "../Common/Util.h"
#include "../Common/D2DHelpers.h"

#include <dwrite.h>
#include <shobjidl.h>

namespace swat
{
    struct DesktopIcon
    {
        D2D1_RECT_F image{};  // icon picture, overlay coordinates
        D2D1_RECT_F label{};  // label box under it
        ComPtr<ID2D1Bitmap> bitmap;
        ComPtr<IDWriteTextLayout> text;
        float bump = 0.0f;    // > 0 while wobbling after an agent lands on it
        bool gone = false;    // knocked off its spot (Army): no longer drawn here
    };

    class DesktopIcons
    {
    public:
        // Reads the icons. Returns false if there are none (or they're hidden).
        // COM must be initialised (apartment threaded) on this thread.
        // visuals = false: positions only (no pictures or labels), for playing
        // on the real icons in normal mode. Cheap enough to call every few seconds.
        bool Load(ID2D1DeviceContext* dc, POINT origin, float scale, bool visuals = true);
        void Clear() { m_icons.clear(); }

        void Update(float dt);
        void Draw(ID2D1DeviceContext* dc);
        void Bump(int index);
        void SetGone(int index) { if (index >= 0 && index < static_cast<int>(m_icons.size())) m_icons[index].gone = true; }

        const std::vector<DesktopIcon>& Icons() const { return m_icons; }

    private:
        // Way 1: ask Explorer's desktop folder view (IShellWindows / IFolderView).
        bool LoadFromShellView(ID2D1DeviceContext* dc, POINT origin);
        // Way 2 (fallback): read the desktop list view control directly, and
        // match its labels to the desktop folder's items for the pictures.
        bool LoadFromListView(ID2D1DeviceContext* dc, POINT origin);
        // Adds one icon whose cell's top-left is at 'cell' (screen coordinates).
        void AddIcon(ID2D1DeviceContext* dc, IShellItem* item, const wchar_t* name, POINT cell,
            POINT origin, float cellW, float cellH, float iconPx);

        float m_scale = 1.0f;
        bool m_visuals = true;
        std::vector<DesktopIcon> m_icons;
        ComPtr<IDWriteFactory> m_dwrite;
        ComPtr<IDWriteTextFormat> m_format;
        ComPtr<ID2D1SolidColorBrush> m_white;
        ComPtr<ID2D1SolidColorBrush> m_shadow;
    };
}
