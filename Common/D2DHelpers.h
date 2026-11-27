// D2DHelpers.h - small Direct2D conveniences.
#pragma once

#include "Util.h"

#include <d2d1_1.h>
#include <d2d1_1helper.h>

namespace dd
{
    // An offscreen bitmap that can be drawn into and then drawn from.
    inline ComPtr<ID2D1Bitmap1> CreateTargetBitmap(ID2D1DeviceContext* dc, UINT width, UINT height)
    {
        ComPtr<ID2D1Bitmap1> bitmap;
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        ThrowIfFailed(dc->CreateBitmap(D2D1::SizeU(width, height), nullptr, 0, &props, &bitmap),
            "CreateBitmap (offscreen target)");
        return bitmap;
    }

    // Temporarily redirects drawing into 'target'. Must be called outside of a
    // BeginDraw/EndDraw pair on the same device context.
    template <typename DrawFn>
    void DrawIntoBitmap(ID2D1DeviceContext* dc, ID2D1Bitmap1* target, bool clear, DrawFn&& draw)
    {
        ComPtr<ID2D1Image> previous;
        dc->GetTarget(&previous);
        dc->SetTarget(target);
        dc->BeginDraw();
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        if (clear)
        {
            dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        }
        draw();
        dc->EndDraw();
        dc->SetTarget(previous.Get());
    }

    inline D2D1_RECT_F ToRectF(const RECT& r, POINT origin)
    {
        return D2D1::RectF(static_cast<float>(r.left - origin.x), static_cast<float>(r.top - origin.y),
            static_cast<float>(r.right - origin.x), static_cast<float>(r.bottom - origin.y));
    }

    inline ComPtr<ID2D1SolidColorBrush> MakeBrush(ID2D1DeviceContext* dc, const D2D1_COLOR_F& color)
    {
        ComPtr<ID2D1SolidColorBrush> brush;
        ThrowIfFailed(dc->CreateSolidColorBrush(color, &brush), "CreateSolidColorBrush");
        return brush;
    }

    // Radial brush centred on (0,0) with radius 1: scale it with the world
    // transform. Colour fades from 'inner' at the centre to transparent.
    inline ComPtr<ID2D1RadialGradientBrush> MakeSoftBrush(ID2D1DeviceContext* dc, const D2D1_COLOR_F& inner, float midAlpha)
    {
        D2D1_GRADIENT_STOP stops[3];
        stops[0] = { 0.0f, inner };
        stops[1] = { 0.55f, D2D1::ColorF(inner.r, inner.g, inner.b, inner.a * midAlpha) };
        stops[2] = { 1.0f, D2D1::ColorF(inner.r, inner.g, inner.b, 0.0f) };
        ComPtr<ID2D1GradientStopCollection> collection;
        // Call through ID2D1RenderTarget: ID2D1DeviceContext's own overload hides the simple one.
        ID2D1RenderTarget* rt = dc;
        ThrowIfFailed(rt->CreateGradientStopCollection(stops, 3, &collection), "CreateGradientStopCollection");
        ComPtr<ID2D1RadialGradientBrush> brush;
        ThrowIfFailed(dc->CreateRadialGradientBrush(
            D2D1::RadialGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 0), 1.0f, 1.0f),
            collection.Get(), &brush), "CreateRadialGradientBrush");
        return brush;
    }
}
