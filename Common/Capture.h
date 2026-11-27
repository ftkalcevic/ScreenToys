// Capture.h - grabbing window and screen pixels into Direct2D bitmaps.
//
// Window contents are captured with PrintWindow(PW_RENDERFULLCONTENT), which
// works for occluded windows and most DirectX / browser windows. Windows that
// refuse (elevated windows when we're not elevated, apps using
// SetWindowDisplayAffinity, UAC prompts) fall back to a plain screen grab of
// whatever was visible at that spot.
#pragma once

#include "Util.h"

#include <d2d1_1.h>

namespace dd
{
    struct CapturedImage
    {
        int width = 0;
        int height = 0;
        std::vector<uint32_t> pixels; // 32-bit BGRA, opaque, top-down rows.

        bool Empty() const { return width <= 0 || height <= 0 || pixels.empty(); }
    };

    // Copies a rectangle of the screen (screen coordinates).
    bool CaptureScreen(const RECT& rect, CapturedImage& out);

    // Renders a window into an image and crops it to 'frame' (screen coords,
    // normally the DWM visible frame). Returns false if the window refused
    // or rendered nothing but black.
    bool CaptureWindow(HWND hwnd, const RECT& windowRect, const RECT& frame, CapturedImage& out);

    // Crops a sub-rectangle out of an image (coordinates relative to the image).
    CapturedImage CropImage(const CapturedImage& src, int x, int y, int width, int height);

    // Uploads an image to a Direct2D bitmap.
    ComPtr<ID2D1Bitmap> CreateBitmap(ID2D1DeviceContext* dc, const CapturedImage& image);

    // Loads an image file (e.g. the wallpaper) with WIC. COM must be initialised.
    ComPtr<ID2D1Bitmap> LoadBitmapFromFile(ID2D1DeviceContext* dc, const wchar_t* path);
}
