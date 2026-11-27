// Capture.cpp - see Capture.h.
#include "Capture.h"

#include <wincodec.h>
#include <functional>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

namespace dd
{
    namespace
    {
        // Creates a 32-bit top-down DIB, lets 'draw' paint into it, and copies
        // the pixels out with alpha forced to opaque.
        bool RenderToImage(int width, int height, const std::function<bool(HDC)>& draw, CapturedImage& out)
        {
            if (width <= 0 || height <= 0)
            {
                return false;
            }

            HDC screenDc = GetDC(nullptr);
            if (!screenDc)
            {
                return false;
            }
            HDC memDc = CreateCompatibleDC(screenDc);

            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = width;
            bi.bmiHeader.biHeight = -height; // Negative = top-down.
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;

            void* bits = nullptr;
            HBITMAP dib = CreateDIBSection(screenDc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            bool ok = false;
            if (memDc && dib && bits)
            {
                HGDIOBJ old = SelectObject(memDc, dib);
                ok = draw(memDc);
                GdiFlush();
                if (ok)
                {
                    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
                    out.width = width;
                    out.height = height;
                    out.pixels.resize(count);
                    const uint32_t* src = static_cast<const uint32_t*>(bits);
                    for (size_t i = 0; i < count; ++i)
                    {
                        out.pixels[i] = src[i] | 0xFF000000u; // GDI leaves alpha undefined.
                    }
                }
                SelectObject(memDc, old);
            }
            if (dib)
            {
                DeleteObject(dib);
            }
            if (memDc)
            {
                DeleteDC(memDc);
            }
            ReleaseDC(nullptr, screenDc);
            return ok;
        }

        bool IsAllBlack(const CapturedImage& img)
        {
            for (uint32_t p : img.pixels)
            {
                if ((p & 0x00FFFFFFu) != 0)
                {
                    return false;
                }
            }
            return true;
        }
    }

    bool CaptureScreen(const RECT& rect, CapturedImage& out)
    {
        const int width = rect.right - rect.left;
        const int height = rect.bottom - rect.top;
        return RenderToImage(width, height, [&](HDC memDc)
        {
            HDC screenDc = GetDC(nullptr);
            BOOL result = BitBlt(memDc, 0, 0, width, height, screenDc, rect.left, rect.top, SRCCOPY | CAPTUREBLT);
            ReleaseDC(nullptr, screenDc);
            return result != FALSE;
        }, out);
    }

    CapturedImage CropImage(const CapturedImage& src, int x, int y, int width, int height)
    {
        CapturedImage out;
        // Clip the requested rectangle to the source image.
        const int x0 = Clamp(x, 0, src.width);
        const int y0 = Clamp(y, 0, src.height);
        const int x1 = Clamp(x + width, 0, src.width);
        const int y1 = Clamp(y + height, 0, src.height);
        if (x1 <= x0 || y1 <= y0)
        {
            return out;
        }
        out.width = x1 - x0;
        out.height = y1 - y0;
        out.pixels.resize(static_cast<size_t>(out.width) * out.height);
        for (int row = 0; row < out.height; ++row)
        {
            const uint32_t* s = &src.pixels[static_cast<size_t>(y0 + row) * src.width + x0];
            std::copy(s, s + out.width, &out.pixels[static_cast<size_t>(row) * out.width]);
        }
        return out;
    }

    bool CaptureWindow(HWND hwnd, const RECT& windowRect, const RECT& frame, CapturedImage& out)
    {
        const int width = windowRect.right - windowRect.left;
        const int height = windowRect.bottom - windowRect.top;
        CapturedImage full;
        const bool ok = RenderToImage(width, height, [&](HDC memDc)
        {
            return PrintWindow(hwnd, memDc, PW_RENDERFULLCONTENT) != FALSE;
        }, full);
        if (!ok)
        {
            return false;
        }

        out = CropImage(full,
            frame.left - windowRect.left, frame.top - windowRect.top,
            frame.right - frame.left, frame.bottom - frame.top);
        if (out.Empty() || IsAllBlack(out))
        {
            out = CapturedImage{};
            return false;
        }
        return true;
    }

    ComPtr<ID2D1Bitmap> CreateBitmap(ID2D1DeviceContext* dc, const CapturedImage& image)
    {
        ComPtr<ID2D1Bitmap> result;
        if (image.Empty())
        {
            return result;
        }
        const UINT32 maxSize = dc->GetMaximumBitmapSize();
        if (static_cast<UINT32>(image.width) > maxSize || static_cast<UINT32>(image.height) > maxSize)
        {
            return result;
        }
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        ComPtr<ID2D1Bitmap1> bitmap;
        HRESULT hr = dc->CreateBitmap(D2D1::SizeU(image.width, image.height), image.pixels.data(),
            static_cast<UINT32>(image.width * 4), &props, &bitmap);
        if (SUCCEEDED(hr))
        {
            result = bitmap;
        }
        return result;
    }

    ComPtr<ID2D1Bitmap> LoadBitmapFromFile(ID2D1DeviceContext* dc, const wchar_t* path)
    {
        ComPtr<ID2D1Bitmap> result;
        if (!path || !*path)
        {
            return result;
        }

        ComPtr<IWICImagingFactory> wic;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        {
            return result;
        }
        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(wic->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)))
        {
            return result;
        }
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, &frame)))
        {
            return result;
        }

        ComPtr<IWICBitmapSource> source = frame;
        UINT w = 0, h = 0;
        frame->GetSize(&w, &h);
        const UINT maxSize = dc->GetMaximumBitmapSize();
        if (w > maxSize || h > maxSize)
        {
            // Shrink very large images so Direct2D can hold them.
            const double scale = static_cast<double>(maxSize) / static_cast<double>(std::max(w, h));
            ComPtr<IWICBitmapScaler> scaler;
            if (FAILED(wic->CreateBitmapScaler(&scaler)) ||
                FAILED(scaler->Initialize(frame.Get(),
                    std::max(1u, static_cast<UINT>(w * scale)), std::max(1u, static_cast<UINT>(h * scale)),
                    WICBitmapInterpolationModeFant)))
            {
                return result;
            }
            source = scaler;
        }

        ComPtr<IWICFormatConverter> converter;
        if (FAILED(wic->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA,
                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeMedianCut)))
        {
            return result;
        }

        ComPtr<ID2D1Bitmap1> bitmap;
        if (SUCCEEDED(dc->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &bitmap)))
        {
            result = bitmap;
        }
        return result;
    }
}
