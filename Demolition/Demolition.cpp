// Demolition.cpp - see Demolition.h.
#include "Demolition.h"

using namespace dd;
using D2D1::Matrix3x2F;

namespace demo
{
    namespace
    {
        constexpr float kChargeTime = 1.4f;   // Blinking charges before the blast.
        constexpr float kHangTime = 0.30f;    // Pause after the last blast before the drop.
        constexpr float kChargeGap = 0.020f;  // Time between charges in the firing sequence.
        constexpr float kDebrisGravity = 1400.0f;
        constexpr float kPileFactor = 0.12f;  // How much each settled chunk raises the pile.
        constexpr float kShakeTime = 0.7f;
        constexpr int kMaxChunksPerBuilding = 500;

        D2D1_RECT_F Intersect(const D2D1_RECT_F& a, const D2D1_RECT_F& b)
        {
            return D2D1::RectF(std::max(a.left, b.left), std::max(a.top, b.top),
                std::min(a.right, b.right), std::min(a.bottom, b.bottom));
        }

        bool IsEmpty(const D2D1_RECT_F& r) { return r.right <= r.left || r.bottom <= r.top; }

        // Charge LEDs blink, faster in the last 30% of the countdown. Shared by
        // the drawing and the beeps so they stay in step.
        bool ChargeLedOn(float stateTime)
        {
            const float rate = stateTime > kChargeTime * 0.7f ? 0.12f : 0.3f;
            return std::fmod(stateTime, rate) < rate * 0.5f;
        }

        void DrawBitmapPart(ID2D1DeviceContext* dc, ID2D1Bitmap* bmp, const D2D1_RECT_F& dest,
            const D2D1_RECT_F* src, D2D1_INTERPOLATION_MODE mode, float opacity = 1.0f)
        {
            dc->DrawBitmap(bmp, &dest, opacity, mode, src, nullptr);
        }
    }

    // ------------------------------------------------------------------
    // Snapshot (runs before the overlay exists)
    // ------------------------------------------------------------------

    DesktopSnapshot TakeSnapshot()
    {
        DesktopSnapshot snap;
        snap.virtualScreen.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        snap.virtualScreen.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        snap.virtualScreen.right = snap.virtualScreen.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        snap.virtualScreen.bottom = snap.virtualScreen.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);

        EnumOptions opt;
        opt.includeTaskbars = true;
        opt.maxWindows = 40;
        const std::vector<TopWindow> windows = EnumerateTopWindows(opt);

        CaptureScreen(snap.virtualScreen, snap.screen);

        for (const TopWindow& w : windows)
        {
            if (w.isTaskbar)
            {
                snap.taskbars.push_back(w.frame);
                continue;
            }

            CapturedWindow cw;
            cw.info = w;
            cw.rect = w.frame;
            if (!CaptureWindow(w.hwnd, w.windowRect, w.frame, cw.image))
            {
                // The window refused (elevated, protected, ...). Use what was
                // visible on screen at that spot instead.
                RECT clipped{};
                if (snap.screen.Empty() || !IntersectRect(&clipped, &w.frame, &snap.virtualScreen))
                {
                    continue;
                }
                cw.image = CropImage(snap.screen,
                    clipped.left - snap.virtualScreen.left, clipped.top - snap.virtualScreen.top,
                    clipped.right - clipped.left, clipped.bottom - clipped.top);
                cw.rect = clipped;
                cw.fromScreen = true;
            }
            if (cw.image.Empty())
            {
                continue;
            }
            // Keep the rectangle exactly the size of the image.
            cw.rect.right = cw.rect.left + cw.image.width;
            cw.rect.bottom = cw.rect.top + cw.image.height;
            snap.windows.push_back(std::move(cw));
        }
        return snap;
    }

    // ------------------------------------------------------------------
    // Setup
    // ------------------------------------------------------------------

    DemolitionShow::DemolitionShow(Overlay& overlay, const DesktopSnapshot& snapshot, const ShowOptions& options)
        : m_overlay(overlay), m_options(options)
    {
        ID2D1DeviceContext* dc = overlay.Dc();
        m_scale = overlay.DpiScale();
        m_width = static_cast<float>(overlay.Width());
        m_height = static_cast<float>(overlay.Height());
        const POINT origin = overlay.Origin();

        m_brush = MakeBrush(dc, D2D1::ColorF(D2D1::ColorF::White));
        m_dustBrush[0] = MakeSoftBrush(dc, D2D1::ColorF(0.62f, 0.58f, 0.52f, 1.0f), 0.55f);
        m_dustBrush[1] = MakeSoftBrush(dc, D2D1::ColorF(0.50f, 0.47f, 0.43f, 1.0f), 0.55f);
        m_dustBrush[2] = MakeSoftBrush(dc, D2D1::ColorF(0.74f, 0.71f, 0.66f, 1.0f), 0.55f);
        m_flashBrush = MakeSoftBrush(dc, D2D1::ColorF(1.0f, 0.93f, 0.65f, 1.0f), 0.6f);

        m_screen = CreateBitmap(dc, snapshot.screen);

        // Sound. If there's no audio device the show just runs silently.
        m_audio.Init();
        // Real recordings from the Sounds folder next to the exe if present
        // (see README), otherwise the sounds generated in code.
        m_beeps = LoadSoundVariants(L"countdown_beep");
        if (m_beeps.empty())
        {
            m_beeps.push_back(MakeTone(2200.0f, 0.06f, 0.7f));
        }
        m_bangs = LoadSoundVariants(L"explosion");
        if (m_bangs.empty())
        {
            for (unsigned i = 0; i < 3; ++i)
            {
                m_bangs.push_back(MakeExplosion(0.9f, 1234u + i * 77u));
            }
        }
        m_rumbles = LoadSoundVariants(L"collapse_rumble");
        if (m_rumbles.empty())
        {
            for (unsigned i = 0; i < 2; ++i)
            {
                m_rumbles.push_back(MakeRumble(4.5f, 1.8f, 999u + i * 31u));
            }
        }
        // Shell impacts (Army): a deep boom with a rolling tail.
        m_impacts = LoadSoundVariants(L"impact_rumble");
        if (m_impacts.empty())
        {
            for (unsigned i = 0; i < 3; ++i)
            {
                m_impacts.push_back(MakeRumble(2.2f, 0.25f, 4242u + i * 53u));
            }
        }

        for (const MonitorInfo& m : GetMonitors())
        {
            m_monitors.push_back(ToRectF(m.bounds, origin));
            m_workAreas.push_back(ToRectF(m.work, origin));
        }
        m_floorBin = 6.0f * m_scale;
        m_floorPile.assign(static_cast<size_t>(m_width / m_floorBin) + 2, 0.0f);
        for (const RECT& r : snapshot.taskbars)
        {
            m_taskbars.push_back(ToRectF(r, origin));
        }
        // The floor on each monitor is the top of a taskbar along its bottom
        // edge, or the bottom of the screen if it has none. (The work area can
        // keep space back for other reasons, which left rubble floating on a
        // screen without a taskbar.)
        for (size_t m = 0; m < m_monitors.size() && m < m_workAreas.size(); ++m)
        {
            const D2D1_RECT_F& mon = m_monitors[m];
            float floorY = mon.bottom;
            for (const D2D1_RECT_F& t : m_taskbars)
            {
                const bool across = t.left < mon.right - 1.0f && t.right > mon.left + 1.0f;
                const bool alongBottom = t.bottom >= mon.bottom - 2.0f && t.bottom <= mon.bottom + 2.0f &&
                    t.top > mon.top + (mon.bottom - mon.top) * 0.5f;
                if (across && alongBottom && (t.right - t.left) > (mon.right - mon.left) * 0.5f)
                {
                    floorY = std::min(floorY, t.top);
                }
            }
            m_workAreas[m].left = mon.left; // whole width, even beside a side taskbar
            m_workAreas[m].right = mon.right;
            m_workAreas[m].bottom = floorY;
        }

        // Wallpaper (used behind windows once they're gone).
        wchar_t path[MAX_PATH] = {};
        if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0) && path[0])
        {
            m_wallpaper = LoadBitmapFromFile(dc, path);
        }
        const COLORREF desk = GetSysColor(COLOR_DESKTOP);
        m_desktopColor = D2D1::ColorF(GetRValue(desk) / 255.0f, GetGValue(desk) / 255.0f, GetBValue(desk) / 255.0f, 1.0f);

        // Buildings.
        for (const CapturedWindow& cw : snapshot.windows)
        {
            Building b;
            b.rect = ToRectF(cw.rect, origin);
            b.hwnd = cw.info.hwnd;
            b.bitmap = CreateBitmap(dc, cw.image);
            if (!b.bitmap)
            {
                continue;
            }
            const float w = b.W();
            const float h = b.H();
            // Chunk size: about a "floor" tall, but never too many chunks.
            b.rowH = Clamp(h / 14.0f, 18.0f * m_scale, 64.0f * m_scale);
            b.rowH = std::max(b.rowH, std::sqrt(w * h / kMaxChunksPerBuilding));
            b.rows = std::max(1, static_cast<int>(std::ceil(h / b.rowH)));
            b.gravity = 500.0f + h * 0.6f;
            b.tiltMax = Random().Uniform(2.0f, 7.0f) * Random().Sign();

            const float margin = w * 0.25f + 40.0f * m_scale;
            b.pileX0 = b.rect.left - margin;
            b.pileBin = 6.0f * m_scale;
            b.pile.assign(static_cast<size_t>((w + 2 * margin) / b.pileBin) + 1, 0.0f);
            m_buildings.push_back(std::move(b));
        }

        for (int i = 0; i < static_cast<int>(m_buildings.size()); ++i)
        {
            m_order.push_back(i);
        }

        m_background = CreateTargetBitmap(dc, overlay.Width(), overlay.Height());
        m_rubble = CreateTargetBitmap(dc, overlay.Width(), overlay.Height());
        DrawIntoBitmap(dc, m_rubble.Get(), true, [] {});
        BakeBackground(snapshot);

        // With lots of windows, start the next one sooner.
        m_nextStart = 0.8f;
    }

    void DemolitionShow::DrawWallpaper(ID2D1DeviceContext* dc)
    {
        if (!m_wallpaper)
        {
            m_brush->SetColor(m_desktopColor);
            dc->FillRectangle(D2D1::RectF(0, 0, m_width, m_height), m_brush.Get());
            return;
        }
        const D2D1_SIZE_F size = m_wallpaper->GetSize();
        for (const D2D1_RECT_F& mon : m_monitors)
        {
            // "Fill" style: cover the monitor, cropping the overflow.
            const float mw = mon.right - mon.left;
            const float mh = mon.bottom - mon.top;
            const float scale = std::max(mw / size.width, mh / size.height);
            const float dw = size.width * scale;
            const float dh = size.height * scale;
            const D2D1_RECT_F dest = D2D1::RectF(mon.left + (mw - dw) / 2, mon.top + (mh - dh) / 2,
                mon.left + (mw + dw) / 2, mon.top + (mh + dh) / 2);
            dc->PushAxisAlignedClip(mon, D2D1_ANTIALIAS_MODE_ALIASED);
            DrawBitmapPart(dc, m_wallpaper.Get(), dest, nullptr, D2D1_INTERPOLATION_MODE_LINEAR);
            dc->PopAxisAlignedClip();
        }
    }

    void DemolitionShow::BakeBackground(const DesktopSnapshot& snapshot)
    {
        (void)snapshot;
        ID2D1DeviceContext* dc = m_overlay.Dc();
        DrawIntoBitmap(dc, m_background.Get(), true, [&]
        {
            const D2D1_RECT_F full = D2D1::RectF(0, 0, m_width, m_height);
            if (m_options.wallpaperBackground)
            {
                DrawWallpaper(dc); // the caller draws the icons itself
                return;
            }
            if (m_screen)
            {
                // The real desktop (icons and all) wherever no window covers it...
                DrawBitmapPart(dc, m_screen.Get(), full, nullptr, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            }
            else
            {
                DrawWallpaper(dc);
            }
            // ...and plain wallpaper behind each window, revealed when it falls.
            for (const Building& b : m_buildings)
            {
                const D2D1_RECT_F r = Intersect(b.rect, full);
                if (IsEmpty(r))
                {
                    continue;
                }
                dc->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
                DrawWallpaper(dc);
                dc->PopAxisAlignedClip();
            }
        });
    }

    // ------------------------------------------------------------------
    // Simulation
    // ------------------------------------------------------------------

    void DemolitionShow::StartCharging(Building& b)
    {
        b.state = Building::State::Charging;
        b.stateTime = 0.0f;
        b.ledOn = false;
        if (!b.charges.empty())
        {
            return; // charges were planted for us
        }
        const float w = b.W();
        const float h = b.H();
        const int n = Clamp(static_cast<int>(w / (140.0f * m_scale)) + 1, 2, 10);
        const float yLow = b.rect.bottom - std::min(b.rowH * 0.5f, 20.0f * m_scale);
        for (int i = 0; i < n; ++i)
        {
            b.charges.push_back(D2D1::Point2F(b.rect.left + w * (i + 0.5f) / n, yLow));
        }
        if (h > 240.0f * m_scale)
        {
            const float yMid = b.rect.top + h * 0.55f;
            for (int i = 0; i < n; ++i)
            {
                b.charges.push_back(D2D1::Point2F(b.rect.left + w * (i + 0.5f) / n, yMid));
            }
        }
    }

    void DemolitionShow::Detonate(int index)
    {
        Building& b = m_buildings[index];
        b.state = Building::State::Collapsing;
        b.stateTime = 0.0f;
        b.fall = 0.0f;
        b.fallVel = 0.0f;

        // Fire the charges one after another, kChargeGap apart. The sounds are
        // queued now with exact delays; the flashes and smoke follow frame by frame.
        const int count = static_cast<int>(b.charges.size());
        for (int i = 0; i < count; ++i)
        {
            PendingCharge pc;
            pc.x = b.charges[i].x;
            pc.y = b.charges[i].y;
            pc.delay = i * kChargeGap;
            m_pending.push_back(pc);
            // Turn each bang down when there are lots of charges so the mix doesn't clip.
            const float volume = Clamp(1.2f / std::sqrt(static_cast<float>(std::max(1, count))), 0.25f, 0.7f);
            m_audio.Play(PickSound(m_bangs), volume, Random().Uniform(0.85f, 1.15f), pc.delay);
        }
        // Don't start dropping until the last charge has gone off.
        b.hangTime = kHangTime + std::max(0, count - 1) * kChargeGap;
        b.charges.clear();
        SpawnDust(b, Clamp(static_cast<int>(b.W() / (30.0f * m_scale)), 4, 40),
            b.rect.bottom - b.rowH, b.rect.bottom, 1.4f);
    }

    void DemolitionShow::FireCharge(const PendingCharge& c)
    {
        Flash f;
        f.x = c.x;
        f.y = c.y;
        f.radius = Random().Uniform(40.0f, 75.0f) * m_scale;
        f.age = 0.0f;
        f.life = 0.28f;
        m_flashes.push_back(f);

        // A puff of smoke at the charge.
        for (int i = 0; i < 4; ++i)
        {
            Dust d;
            d.x = c.x + Random().Uniform(-8.0f, 8.0f) * m_scale;
            d.y = c.y + Random().Uniform(-6.0f, 6.0f) * m_scale;
            d.vx = Random().Uniform(-60.0f, 60.0f) * m_scale;
            d.vy = Random().Uniform(-50.0f, 10.0f) * m_scale;
            d.radius = Random().Uniform(8.0f, 16.0f) * m_scale;
            d.growth = Random().Uniform(25.0f, 50.0f) * m_scale;
            d.life = Random().Uniform(1.5f, 3.0f);
            d.alpha = 0.6f;
            d.shade = Random().Int(0, 2);
            m_dust.push_back(d);
        }
        m_shakeTime = kShakeTime;
    }

    void DemolitionShow::SpawnDust(const Building& b, int count, float yTop, float yBottom, float speed)
    {
        const float w = b.W();
        const float cx = (b.rect.left + b.rect.right) * 0.5f;
        const float s = Clamp(w / (800.0f * m_scale), 0.5f, 2.0f) * m_scale;
        for (int i = 0; i < count; ++i)
        {
            Dust d;
            d.x = Random().Uniform(b.rect.left - 0.05f * w, b.rect.right + 0.05f * w);
            d.y = Random().Uniform(yTop, yBottom);
            const float side = (d.x - cx) / std::max(1.0f, w * 0.5f);
            d.vx = (side * Random().Uniform(20.0f, 90.0f) + Random().Uniform(-15.0f, 15.0f)) * speed * m_scale;
            d.vy = -Random().Uniform(10.0f, 50.0f) * speed * m_scale;
            d.radius = Random().Uniform(15.0f, 35.0f) * s;
            d.growth = Random().Uniform(20.0f, 45.0f) * s;
            d.life = Random().Uniform(3.0f, 6.0f);
            d.alpha = Random().Uniform(0.4f, 0.65f);
            d.shade = Random().Int(0, 2);
            m_dust.push_back(d);
        }
    }

    void DemolitionShow::SpawnRow(int index, int row)
    {
        Building& b = m_buildings[index];
        const float w = b.W();
        const float h = b.H();
        const float srcBottom = h - row * b.rowH;
        const float srcTop = std::max(0.0f, srcBottom - b.rowH);
        if (srcBottom <= srcTop)
        {
            return;
        }
        const float rowHeight = srcBottom - srcTop;
        const int cols = std::max(2, static_cast<int>(std::round(w / b.rowH)));
        const float colW = w / cols;
        const float cx = (b.rect.left + b.rect.right) * 0.5f;
        const float groundY = b.rect.bottom;

        auto emit = [&](float sx0, float sy0, float sx1, float sy1)
        {
            Debris d;
            d.bitmap = b.bitmap.Get();
            d.src = D2D1::RectF(sx0, sy0, sx1, sy1);
            d.w = sx1 - sx0;
            d.h = sy1 - sy0;
            d.x = b.rect.left + (sx0 + sx1) * 0.5f;
            d.y = groundY - rowHeight + (sy0 - srcTop) + d.h * 0.5f;
            const float side = (d.x - cx) / std::max(1.0f, w * 0.5f);
            d.vx = side * Random().Uniform(40.0f, 220.0f) * m_scale + Random().Uniform(-30.0f, 30.0f) * m_scale;
            d.vy = -Random().Uniform(40.0f, 260.0f) * m_scale;
            d.angle = Random().Uniform(-10.0f, 10.0f);
            d.spin = Random().Uniform(-300.0f, 300.0f);
            d.building = index;
            m_debris.push_back(d);
        };

        for (int c = 0; c < cols; ++c)
        {
            const float sx0 = c * colW;
            const float sx1 = (c == cols - 1) ? w : (c + 1) * colW;
            if (Random().Chance(0.35f) && colW > 12.0f && rowHeight > 12.0f)
            {
                // Break this chunk into four smaller pieces.
                const float mx = (sx0 + sx1) * 0.5f + Random().Uniform(-0.15f, 0.15f) * colW;
                const float my = (srcTop + srcBottom) * 0.5f + Random().Uniform(-0.15f, 0.15f) * rowHeight;
                emit(sx0, srcTop, mx, my);
                emit(mx, srcTop, sx1, my);
                emit(sx0, my, mx, srcBottom);
                emit(mx, my, sx1, srcBottom);
            }
            else
            {
                emit(sx0, srcTop, sx1, srcBottom);
            }
        }

        SpawnDust(b, Clamp(static_cast<int>(w / (45.0f * m_scale)), 3, 30), groundY - rowHeight, groundY, 1.0f);
    }

    void DemolitionShow::UpdateBuilding(int index, float dt)
    {
        Building& b = m_buildings[index];
        b.stateTime += dt;
        switch (b.state)
        {
        case Building::State::Standing:
        case Building::State::Gone:
            break;

        case Building::State::Charging:
        {
            // Beep each time the LEDs light up; the last few come faster.
            const bool on = ChargeLedOn(b.stateTime);
            if (on && !b.ledOn)
            {
                m_audio.Play(m_beeps.front(), 0.5f, b.stateTime > kChargeTime * 0.7f ? 1.12f : 1.0f);
            }
            b.ledOn = on;
            if (b.stateTime >= kChargeTime)
            {
                Detonate(index);
            }
            break;
        }

        case Building::State::Collapsing:
        {
            if (b.stateTime < b.hangTime)
            {
                break;
            }
            if (!b.rumbling)
            {
                // The rumble of the fall: taller windows sound deeper (and,
                // played slower, last longer); bigger ones are louder.
                b.rumbling = true;
                const float bh = b.H();
                const float pitch = Clamp(1.25f - bh / (1600.0f * m_scale), 0.7f, 1.15f) * Random().Uniform(0.95f, 1.05f);
                const float area = b.W() * bh / (m_scale * m_scale);
                const float volume = Clamp(0.35f + area / 2.0e6f, 0.35f, 0.9f);
                m_audio.Play(PickSound(m_rumbles), volume, pitch);
            }
            const float h = b.H();
            b.fallVel += b.gravity * dt;
            b.fall = std::min(h, b.fall + b.fallVel * dt);
            const float progress = b.fall / h;
            b.tilt = b.tiltMax * std::pow(progress, 1.5f);

            // Every floor that drops below ground level turns into debris.
            while (b.rowsConsumed < b.rows && b.fall >= (b.rowsConsumed + 1) * b.rowH)
            {
                SpawnRow(index, b.rowsConsumed);
                ++b.rowsConsumed;
            }
            if (b.fall >= h)
            {
                while (b.rowsConsumed < b.rows)
                {
                    SpawnRow(index, b.rowsConsumed);
                    ++b.rowsConsumed;
                }
                b.state = Building::State::Gone;
                b.stateTime = 0.0f;
                // A final big billow of dust.
                SpawnDust(b, Clamp(static_cast<int>(b.W() / (25.0f * m_scale)), 6, 60),
                    b.rect.bottom - b.rowH * 2.0f, b.rect.bottom, 1.6f);
            }
            break;
        }
        }
    }

    float DemolitionShow::PileHeight(const Building& b, float x) const
    {
        const int i = static_cast<int>((x - b.pileX0) / b.pileBin);
        if (i < 0 || i >= static_cast<int>(b.pile.size()))
        {
            return 0.0f;
        }
        return b.pile[i];
    }

    void DemolitionShow::AddToPile(Building& b, float x, float width, float amount)
    {
        const int count = static_cast<int>(b.pile.size());
        const int i0 = static_cast<int>((x - width * 0.5f - b.pileX0) / b.pileBin);
        const int i1 = static_cast<int>((x + width * 0.5f - b.pileX0) / b.pileBin);
        const float cap = b.H() * 0.3f;
        for (int i = i0 - 1; i <= i1 + 1; ++i)
        {
            if (i < 0 || i >= count)
            {
                continue;
            }
            const float a = (i < i0 || i > i1) ? amount * 0.5f : amount; // soften the edges
            b.pile[i] = std::min(cap, b.pile[i] + a);
        }
    }

    float DemolitionShow::FloorAt(float x) const
    {
        for (const D2D1_RECT_F& w : m_workAreas)
        {
            if (x >= w.left && x < w.right)
            {
                return w.bottom;
            }
        }
        return m_height; // between monitors: bottom of the overlay
    }

    float DemolitionShow::GroundAt(const Building& b, float x) const
    {
        if (!m_options.rubbleToFloor)
        {
            return b.rect.bottom - PileHeight(b, x);
        }
        const int i = static_cast<int>(x / m_floorBin);
        const float pile = (i >= 0 && i < static_cast<int>(m_floorPile.size())) ? m_floorPile[i] : 0.0f;
        return FloorAt(x) - pile;
    }

    float DemolitionShow::MaxFloorPile() const
    {
        return std::min(34.0f * m_scale, m_height * 0.04f);
    }

    bool DemolitionShow::FloorSpotFull(const Debris& d) const
    {
        const float shortSide = std::min(d.w, d.h);
        const float longSide = std::max(d.w, d.h);
        const float scale = std::min(1.0f, 12.0f * m_scale / std::max(1.0f, shortSide));
        const float amount = shortSide * scale * 0.3f;
        const float halfW = longSide * scale * 0.5f;
        const int count = static_cast<int>(m_floorPile.size());
        const int i0 = std::max(0, static_cast<int>((d.x - halfW) / m_floorBin));
        const int i1 = std::min(count - 1, static_cast<int>((d.x + halfW) / m_floorBin));
        float h = 0.0f;
        for (int i = i0; i <= i1; ++i)
        {
            h = std::max(h, m_floorPile[i]);
        }
        return h + amount > MaxFloorPile();
    }

    void DemolitionShow::Settle(Building& b, Debris& d)
    {
        if (!m_options.rubbleToFloor)
        {
            AddToPile(b, d.x, d.w, d.h * kPileFactor);
            return;
        }
        // One long, low rubble heap along the bottom of the screen.
        //  - Each chunk is crushed: it lies down flat (short side up) and is
        //    shrunk so it is never thicker than kMaxChunk.
        //  - The heap never gets taller than kMaxPile. A chunk that lands on a
        //    full spot slides sideways to the nearest lower spot, so the heap
        //    spreads out along the floor instead of growing upwards.
        const float kMaxChunk = 12.0f * m_scale;
        const float kMaxPile = MaxFloorPile();

        const bool lieOnSide = d.h > d.w;
        const float shortSide = std::min(d.w, d.h);
        const float longSide = std::max(d.w, d.h);
        d.scale = shortSide > kMaxChunk ? kMaxChunk / shortSide : 1.0f;
        d.angle = (lieOnSide ? 90.0f : 0.0f) + (Random().Chance(0.5f) ? 180.0f : 0.0f) + Random().Uniform(-6.0f, 6.0f);
        const float flatW = longSide * d.scale;
        const float flatH = shortSide * d.scale;
        const float amount = flatH * 0.3f;

        const int count = static_cast<int>(m_floorPile.size());
        const int half = std::max(0, static_cast<int>(flatW * 0.5f / m_floorBin));
        auto heightAt = [&](int centre)
        {
            float h = 0.0f;
            for (int i = centre - half; i <= centre + half; ++i)
            {
                if (i >= 0 && i < count)
                {
                    h = std::max(h, m_floorPile[i]);
                }
            }
            return h;
        };

        // Roll downhill: from where it landed, find the nearest spot (either
        // side) that still has room. Small random bias so it doesn't always
        // spill the same way.
        int centre = Clamp(static_cast<int>(d.x / m_floorBin), 0, count - 1);
        if (heightAt(centre) + amount > kMaxPile)
        {
            const int dir = Random().Chance(0.5f) ? 1 : -1;
            int found = -1;
            for (int step = 1; step < count && found < 0; ++step)
            {
                for (int sgn : { dir, -dir })
                {
                    const int c = centre + sgn * step;
                    if (c >= 0 && c < count && heightAt(c) + amount <= kMaxPile)
                    {
                        found = c;
                        break;
                    }
                }
            }
            if (found >= 0)
            {
                centre = found;
            }
        }
        d.x = (centre + 0.5f) * m_floorBin;
        const float base = heightAt(centre);
        d.y = FloorAt(d.x) - base - flatH * 0.5f;

        for (int i = centre - half - 1; i <= centre + half + 1; ++i)
        {
            if (i < 0 || i >= count)
            {
                continue;
            }
            const float a = (i < centre - half || i > centre + half) ? amount * 0.5f : amount; // soften the edges
            m_floorPile[i] = std::min(kMaxPile, std::max(m_floorPile[i], base) + a);
        }
        // Bigger chunks kick up a little dust when they hit the ground.
        if (d.w * d.h > 400.0f * m_scale * m_scale && Random().Chance(0.35f))
        {
            Dust p;
            p.x = d.x;
            p.y = d.y;
            p.vx = Random().Uniform(-30.0f, 30.0f) * m_scale;
            p.vy = -Random().Uniform(10.0f, 40.0f) * m_scale;
            p.radius = Random().Uniform(8.0f, 16.0f) * m_scale;
            p.growth = Random().Uniform(15.0f, 30.0f) * m_scale;
            p.life = Random().Uniform(1.0f, 2.2f);
            p.alpha = 0.45f;
            p.shade = Random().Int(0, 2);
            m_dust.push_back(p);
        }
    }

    void DemolitionShow::UpdateDebris(float dt)
    {
        for (size_t i = 0; i < m_debris.size();)
        {
            Debris& d = m_debris[i];
            Building& b = m_buildings[d.building];
            d.age += dt;
            d.vy += kDebrisGravity * m_scale * dt;
            d.x += d.vx * dt;
            d.y += d.vy * dt;
            d.angle += d.spin * dt;

            const float rad = d.angle * kPi / 180.0f;
            const float halfH = 0.5f * (std::fabs(std::cos(rad)) * d.h + std::fabs(std::sin(rad)) * d.w);
            const float ground = GroundAt(b, d.x);

            bool remove = false;
            if (d.y + halfH >= ground && d.vy > 0.0f)
            {
                d.y = ground - halfH;
                if (m_options.rubbleToFloor && d.vy < 140.0f * m_scale && d.age < 6.0f && FloorSpotFull(d))
                {
                    // The heap is full here: tumble along the top of it towards
                    // the lower side and settle where there's room.
                    const float probe = 80.0f * m_scale;
                    const float left = FloorAt(d.x - probe) - GroundAt(b, d.x - probe);
                    const float right = FloorAt(d.x + probe) - GroundAt(b, d.x + probe);
                    float dir = left < right ? -1.0f : (right < left ? 1.0f : (d.vx < 0.0f ? -1.0f : 1.0f));
                    if (d.x < probe) dir = 1.0f;
                    if (d.x > m_width - probe) dir = -1.0f;
                    d.vx = dir * std::max(std::fabs(d.vx), 260.0f * m_scale);
                    d.vy = 0.0f;
                    d.spin = dir * 360.0f;
                }
                else if (d.vy < 140.0f * m_scale || d.age > 6.0f)
                {
                    Settle(b, d);
                    m_toBake.push_back(d);
                    remove = true;
                }
                else
                {
                    d.vy *= -0.3f;
                    d.vx *= 0.55f;
                    d.spin *= 0.5f;
                }
            }
            if (d.age > 12.0f || d.y > m_height + 500.0f)
            {
                remove = true;
            }

            if (remove)
            {
                m_debris[i] = m_debris.back();
                m_debris.pop_back();
            }
            else
            {
                ++i;
            }
        }
    }

    void DemolitionShow::UpdateParticles(float dt)
    {
        for (size_t i = 0; i < m_dust.size();)
        {
            Dust& d = m_dust[i];
            d.age += dt;
            if (d.age >= d.life)
            {
                m_dust[i] = m_dust.back();
                m_dust.pop_back();
                continue;
            }
            d.vx *= std::exp(-0.8f * dt);
            d.vy *= std::exp(-0.5f * dt);
            d.vy -= 6.0f * m_scale * dt; // warm dust drifts up
            d.x += d.vx * dt;
            d.y += d.vy * dt;
            d.radius += d.growth * dt;
            d.growth *= std::exp(-0.3f * dt);
            ++i;
        }

        for (size_t i = 0; i < m_flashes.size();)
        {
            Flash& f = m_flashes[i];
            f.age += dt;
            if (f.age >= f.life)
            {
                m_flashes[i] = m_flashes.back();
                m_flashes.pop_back();
                continue;
            }
            ++i;
        }
    }

    void DemolitionShow::BakeSettledDebris()
    {
        if (m_toBake.empty())
        {
            return;
        }
        ID2D1DeviceContext* dc = m_overlay.Dc();
        DrawIntoBitmap(dc, m_rubble.Get(), false, [&]
        {
            for (const Debris& d : m_toBake)
            {
                DrawDebris(dc, d, Matrix3x2F::Identity());
            }
            dc->SetTransform(Matrix3x2F::Identity());
        });
        m_toBake.clear();
    }

    void DemolitionShow::Update(float dt)
    {
        m_time += dt;
        m_shakeTime = std::max(0.0f, m_shakeTime - dt);

        // Demolish front-to-back so each blast reveals the windows behind.
        if (!m_options.manual && m_next < m_buildings.size() && m_time >= m_nextStart)
        {
            StartCharging(m_buildings[m_next]);
            ++m_next;
            m_nextStart = 1e9f; // Set properly once this one detonates.
        }

        for (int i = 0; i < static_cast<int>(m_buildings.size()); ++i)
        {
            const bool wasCharging = m_buildings[i].state == Building::State::Charging;
            UpdateBuilding(i, dt);
            if (wasCharging && m_buildings[i].state == Building::State::Collapsing)
            {
                const float gap = m_buildings.size() > 8 ? 0.9f : 1.6f;
                m_nextStart = m_time + gap;
            }
        }

        // Charges waiting their turn in the firing sequence.
        for (size_t i = 0; i < m_pending.size();)
        {
            m_pending[i].delay -= dt;
            if (m_pending[i].delay <= 0.0f)
            {
                FireCharge(m_pending[i]);
                m_pending.erase(m_pending.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }

        UpdateDebris(dt);
        UpdateParticles(dt);
        BakeSettledDebris();

        if (m_fadeRequested)
        {
            m_fade -= dt / 1.5f;
            if (m_fade <= 0.0f)
            {
                m_fade = 0.0f;
                m_done = true;
            }
            return;
        }
        if (!m_options.manual && Settled())
        {
            // Let the dust settle, then fade back to the real desktop.
            m_endTimer += dt;
            if (m_endTimer > 3.0f)
            {
                m_fade -= dt / 2.0f;
                if (m_fade <= 0.0f)
                {
                    m_fade = 0.0f;
                    m_done = true;
                }
            }
        }
    }

    // ------------------------------------------------------------------
    // Drawing
    // ------------------------------------------------------------------

    void DemolitionShow::DrawDebris(ID2D1DeviceContext* dc, const Debris& d, const Matrix3x2F& world)
    {
        dc->SetTransform(Matrix3x2F::Rotation(d.angle) * Matrix3x2F::Translation(d.x, d.y) * world);
        const float hw = d.w * 0.5f * d.scale;
        const float hh = d.h * 0.5f * d.scale;
        const D2D1_RECT_F dest = D2D1::RectF(-hw, -hh, hw, hh);
        DrawBitmapPart(dc, d.bitmap, dest, &d.src, D2D1_INTERPOLATION_MODE_LINEAR);
        // A coat of dust and a dark edge so the chunks read as rubble.
        m_brush->SetColor(D2D1::ColorF(0.55f, 0.52f, 0.47f, 0.22f));
        dc->FillRectangle(dest, m_brush.Get());
        m_brush->SetColor(D2D1::ColorF(0.1f, 0.1f, 0.1f, 0.35f));
        dc->DrawRectangle(dest, m_brush.Get(), 1.0f);
    }

    void DemolitionShow::DrawCharges(ID2D1DeviceContext* dc, const Building& b, const Matrix3x2F& shake, bool armed)
    {
        dc->SetTransform(shake);
        const float s = m_scale;
        // Armed: faster blinking as the countdown runs out. Not armed yet: a
        // slow standby blink.
        const bool on = armed ? ChargeLedOn(b.stateTime) : std::fmod(m_time, 1.0f) < 0.12f;

        // Det cord linking the charges.
        m_brush->SetColor(D2D1::ColorF(0.95f, 0.8f, 0.1f, 0.9f));
        for (size_t i = 1; i < b.charges.size(); ++i)
        {
            if (b.charges[i].y == b.charges[i - 1].y)
            {
                dc->DrawLine(b.charges[i - 1], b.charges[i], m_brush.Get(), 1.2f * s);
            }
        }
        for (const D2D1_POINT_2F& c : b.charges)
        {
            const D2D1_RECT_F box = D2D1::RectF(c.x - 7 * s, c.y - 4.5f * s, c.x + 7 * s, c.y + 4.5f * s);
            m_brush->SetColor(D2D1::ColorF(0.18f, 0.16f, 0.14f, 1.0f));
            dc->FillRectangle(box, m_brush.Get());
            m_brush->SetColor(D2D1::ColorF(0.45f, 0.35f, 0.2f, 1.0f));
            dc->DrawRectangle(box, m_brush.Get(), 1.0f);
            m_brush->SetColor(on ? D2D1::ColorF(1.0f, 0.1f, 0.05f, 1.0f) : D2D1::ColorF(0.35f, 0.05f, 0.05f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c.x + 3.5f * s, c.y), 2.2f * s, 2.2f * s), m_brush.Get());
            if (on)
            {
                dc->SetTransform(Matrix3x2F::Scale(9 * s, 9 * s) * Matrix3x2F::Translation(c.x + 3.5f * s, c.y) * shake);
                m_brush->SetColor(D2D1::ColorF(1.0f, 0.2f, 0.1f, 0.25f));
                dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(0, 0), 1, 1), m_brush.Get());
                dc->SetTransform(shake);
            }
        }
    }

    void DemolitionShow::DrawBuilding(ID2D1DeviceContext* dc, const Building& b, const Matrix3x2F& shake)
    {
        switch (b.state)
        {
        case Building::State::Gone:
            return;

        case Building::State::Standing:
        case Building::State::Charging:
            dc->SetTransform(b.state == Building::State::Charging ? shake : Matrix3x2F::Identity());
            DrawBitmapPart(dc, b.bitmap.Get(), b.rect, nullptr, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            if (!b.charges.empty())
            {
                DrawCharges(dc, b, shake, b.state == Building::State::Charging);
            }
            return;

        case Building::State::Collapsing:
        {
            const float w = b.W();
            const float h = b.H();
            const float visible = h - b.fall;
            if (visible <= 0.5f)
            {
                return;
            }
            // Everything below the ground line is hidden.
            dc->SetTransform(Matrix3x2F::Identity());
            const D2D1_RECT_F clip = D2D1::RectF(b.rect.left - w + shake._31, -100000.0f,
                b.rect.right + w + shake._31, b.rect.bottom + shake._32);
            dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);

            const D2D1_POINT_2F pivot = D2D1::Point2F((b.rect.left + b.rect.right) * 0.5f, b.rect.bottom);
            dc->SetTransform(Matrix3x2F::Rotation(b.tilt, pivot) * shake);
            const D2D1_RECT_F dest = D2D1::RectF(b.rect.left, b.rect.top + b.fall, b.rect.right, b.rect.bottom);
            const D2D1_RECT_F src = D2D1::RectF(0, 0, w, visible);
            DrawBitmapPart(dc, b.bitmap.Get(), dest, &src, D2D1_INTERPOLATION_MODE_LINEAR);

            // Grime creeping up from the base as it collapses.
            const float grime = std::min(visible, b.rowH * 2.0f);
            m_brush->SetColor(D2D1::ColorF(0.45f, 0.42f, 0.38f, 0.35f * std::min(1.0f, b.fall / b.rowH)));
            dc->FillRectangle(D2D1::RectF(b.rect.left, b.rect.bottom - grime, b.rect.right, b.rect.bottom), m_brush.Get());

            dc->SetTransform(Matrix3x2F::Identity());
            dc->PopAxisAlignedClip();
            return;
        }
        }
    }

    // ------------------------------------------------------------------
    // Weapons
    // ------------------------------------------------------------------

    int DemolitionShow::HitTest(float x, float y) const
    {
        for (const int i : m_order) // front to back
        {
            const Building& b = m_buildings[static_cast<size_t>(i)];
            if (b.state != Building::State::Standing && b.state != Building::State::Charging)
            {
                continue;
            }
            if (x < b.rect.left || x >= b.rect.right || y < b.rect.top || y >= b.rect.bottom || InGap(b, x))
            {
                continue;
            }
            bool inHole = false;
            for (const Building::Crater& c : b.craters)
            {
                const float dx = x - c.x, dy = y - c.y;
                if (dx * dx + dy * dy < c.r * c.r)
                {
                    inHole = true;
                    break;
                }
            }
            if (!inHole)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    float DemolitionShow::GroundY(float x) const
    {
        const float floor = FloorAt(x);
        if (!m_options.rubbleToFloor || m_floorPile.empty())
        {
            return floor;
        }
        const int i = Clamp(static_cast<int>(x / m_floorBin), 0, static_cast<int>(m_floorPile.size()) - 1);
        return floor - m_floorPile[static_cast<size_t>(i)];
    }

    void DemolitionShow::Collapse(int i)
    {
        if (i >= 0 && i < BuildingCount() && IsStanding(i))
        {
            m_buildings[static_cast<size_t>(i)].charges.clear();
            Detonate(i);
        }
    }

    void DemolitionShow::Blast(float x, float y, float radius, int building)
    {
        const float sc = m_scale;

        // Flash, smoke and a bang.
        Flash f;
        f.x = x;
        f.y = y;
        f.radius = radius * 2.2f;
        f.life = 0.3f;
        m_flashes.push_back(f);
        for (int i = 0; i < 7; ++i)
        {
            Dust d;
            d.x = x + Random().Uniform(-0.4f, 0.4f) * radius;
            d.y = y + Random().Uniform(-0.4f, 0.4f) * radius;
            d.vx = Random().Uniform(-70.0f, 70.0f) * sc;
            d.vy = Random().Uniform(-60.0f, 20.0f) * sc;
            d.radius = Random().Uniform(0.35f, 0.6f) * radius;
            d.growth = Random().Uniform(20.0f, 45.0f) * sc;
            d.life = Random().Uniform(1.2f, 2.6f);
            d.alpha = 0.6f;
            d.shade = Random().Int(0, 2);
            m_dust.push_back(d);
        }
        m_shakeTime = std::max(m_shakeTime, kShakeTime * 0.35f);
        // A low, heavy bang plus a rumble rolling on after it.
        m_audio.Play(PickSound(m_bangs), 0.6f, Random().Uniform(0.62f, 0.78f));
        m_audio.Play(PickSound(m_impacts), 0.55f, Random().Uniform(0.85f, 1.05f), 0.03f);

        if (building < 0 || building >= BuildingCount() || !IsStanding(building))
        {
            return;
        }
        Building& b = m_buildings[static_cast<size_t>(building)];
        ID2D1DeviceContext* dc = m_overlay.Dc();
        const D2D1_SIZE_U px = b.bitmap->GetPixelSize();
        if (px.width == 0 || px.height == 0)
        {
            return;
        }

        // First hit: switch the window to a copy we can paint holes into. The
        // original stays alive in case debris is still drawn from it.
        if (!b.canvas)
        {
            ComPtr<ID2D1Bitmap1> canvas = CreateTargetBitmap(dc, px.width, px.height);
            ID2D1Bitmap* original = b.bitmap.Get();
            DrawIntoBitmap(dc, canvas.Get(), true, [&]
            {
                DrawBitmapPart(dc, original, D2D1::RectF(0, 0, static_cast<float>(px.width), static_cast<float>(px.height)),
                    nullptr, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            });
            m_keepAlive.push_back(b.bitmap);
            b.canvas = canvas;
            b.bitmap = canvas;
        }

        // Window pixel coordinates of the hit.
        const float kx = px.width / std::max(1.0f, b.W());
        const float ky = px.height / std::max(1.0f, b.H());
        const float lx = (x - b.rect.left) * kx;
        const float ly = (y - b.rect.top) * ky;
        const float r = radius * kx;

        // 1. Copy the crater area out before it's blown away: those are the
        //    chunks that crumble and fall.
        const UINT32 x0 = static_cast<UINT32>(Clamp(lx - r, 0.0f, static_cast<float>(px.width)));
        const UINT32 y0 = static_cast<UINT32>(Clamp(ly - r, 0.0f, static_cast<float>(px.height)));
        const UINT32 x1 = static_cast<UINT32>(Clamp(lx + r, 0.0f, static_cast<float>(px.width)));
        const UINT32 y1 = static_cast<UINT32>(Clamp(ly + r, 0.0f, static_cast<float>(px.height)));
        if (x1 > x0 + 2 && y1 > y0 + 2)
        {
            ComPtr<ID2D1Bitmap1> chunk;
            const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
            const D2D1_RECT_U src = D2D1::RectU(x0, y0, x1, y1);
            const D2D1_POINT_2U zero = D2D1::Point2U(0, 0);
            if (SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(x1 - x0, y1 - y0), nullptr, 0, &props, &chunk)) &&
                SUCCEEDED(chunk->CopyFromBitmap(&zero, b.canvas.Get(), &src)))
            {
                m_keepAlive.push_back(chunk);
                const int n = 4;
                const float cw = (x1 - x0) / static_cast<float>(n);
                const float ch = (y1 - y0) / static_cast<float>(n);
                for (int gy = 0; gy < n; ++gy)
                {
                    for (int gx = 0; gx < n; ++gx)
                    {
                        const float cx = x0 + (gx + 0.5f) * cw;
                        const float cy = y0 + (gy + 0.5f) * ch;
                        const float ddx = cx - lx, ddy = cy - ly;
                        if (ddx * ddx + ddy * ddy > r * r * 0.8f)
                        {
                            continue; // corner of the square: not part of the hole
                        }
                        Debris d;
                        d.bitmap = chunk.Get();
                        d.src = D2D1::RectF(gx * cw, gy * ch, (gx + 1) * cw, (gy + 1) * ch);
                        d.w = cw / kx;
                        d.h = ch / ky;
                        d.x = b.rect.left + cx / kx;
                        d.y = b.rect.top + cy / ky;
                        const float len = std::max(1.0f, std::sqrt(ddx * ddx + ddy * ddy));
                        const float out = Random().Uniform(60.0f, 260.0f) * sc;
                        d.vx = ddx / len * out + Random().Uniform(-40.0f, 40.0f) * sc;
                        d.vy = ddy / len * out * 0.5f - Random().Uniform(60.0f, 220.0f) * sc;
                        d.angle = Random().Uniform(-20.0f, 20.0f);
                        d.spin = Random().Uniform(-500.0f, 500.0f);
                        d.building = building;
                        m_debris.push_back(d);
                    }
                }
            }
        }

        // 2. Scorch the edge, then blow out a ragged hole.
        ID2D1Factory* factory = nullptr;
        dc->GetFactory(&factory);
        ComPtr<ID2D1PathGeometry> hole;
        if (factory && SUCCEEDED(factory->CreatePathGeometry(&hole)))
        {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(hole->Open(&sink)))
            {
                constexpr int kPoints = 16;
                for (int i = 0; i < kPoints; ++i)
                {
                    const float a = i * 2.0f * kPi / kPoints;
                    const float rr = r * Random().Uniform(0.7f, 1.05f);
                    const D2D1_POINT_2F p = D2D1::Point2F(lx + std::cos(a) * rr, ly + std::sin(a) * rr);
                    if (i == 0)
                    {
                        sink->BeginFigure(p, D2D1_FIGURE_BEGIN_FILLED);
                    }
                    else
                    {
                        sink->AddLine(p);
                    }
                }
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
            }
            DrawIntoBitmap(dc, b.canvas.Get(), false, [&]
            {
                dc->SetTransform(Matrix3x2F::Scale(1.4f, 1.4f, D2D1::Point2F(lx, ly)));
                m_brush->SetColor(D2D1::ColorF(0.08f, 0.07f, 0.06f, 0.55f)); // soot
                dc->FillGeometry(hole.Get(), m_brush.Get());
                dc->SetTransform(Matrix3x2F::Identity());
                dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
                m_brush->SetColor(D2D1::ColorF(0, 0, 0, 0)); // punch through to transparent
                dc->FillGeometry(hole.Get(), m_brush.Get());
                dc->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
            });
            factory->Release();
        }
        b.craters.push_back({ x, y, radius * 0.8f });
        b.damage += kPi * radius * radius / std::max(1.0f, b.W() * b.H());
        ++b.hits;

        // Holes side by side cut through it: that slice comes down. (This can
        // add a building, so 'b' isn't used after it.)
        TryCollapseSlice(building, x, y, radius * 0.8f);

        // Most of it gone: down comes the rest.
        Building& left = m_buildings[static_cast<size_t>(building)];
        if (IsStanding(building) && (GapWidth(left) > left.W() * 0.75f || left.damage > 0.45f))
        {
            Detonate(building);
        }
    }

    bool DemolitionShow::InGap(const Building& b, float x)
    {
        for (const auto& g : b.gaps)
        {
            if (x >= g.first && x < g.second)
            {
                return true;
            }
        }
        return false;
    }

    float DemolitionShow::GapWidth(const Building& b, float extra0, float extra1)
    {
        // Total width of the collapsed slices (merged), optionally with one more.
        std::vector<std::pair<float, float>> gaps = b.gaps;
        if (extra1 > extra0)
        {
            gaps.push_back({ extra0, extra1 });
        }
        std::sort(gaps.begin(), gaps.end());
        float total = 0.0f, end = -1.0e9f;
        for (const auto& g : gaps)
        {
            const float a = std::max(g.first, std::max(end, b.rect.left));
            const float e = std::min(g.second, b.rect.right);
            if (e > a)
            {
                total += e - a;
            }
            end = std::max(end, g.second);
        }
        return total;
    }

    void DemolitionShow::TryCollapseSlice(int index, float x, float y, float craterR)
    {
        const Building& b = m_buildings[static_cast<size_t>(index)];
        // Three holes in a row across the window, or four stacked in a column.
        float rowX0 = 1.0e9f, rowX1 = -1.0e9f, colX0 = 1.0e9f, colX1 = -1.0e9f;
        int row = 0, column = 0;
        for (const Building::Crater& c : b.craters)
        {
            if (InGap(b, c.x))
            {
                continue;
            }
            const float reach = craterR + c.r;
            if (std::fabs(c.y - y) < reach * 0.9f && std::fabs(c.x - x) < reach * 2.2f)
            {
                ++row;
                rowX0 = std::min(rowX0, c.x - c.r);
                rowX1 = std::max(rowX1, c.x + c.r);
            }
            if (std::fabs(c.x - x) < reach * 0.6f)
            {
                ++column;
                colX0 = std::min(colX0, c.x - c.r);
                colX1 = std::max(colX1, c.x + c.r);
            }
        }
        if (row >= 3)
        {
            SliceOff(index, rowX0, rowX1);
        }
        else if (column >= 4)
        {
            SliceOff(index, colX0, colX1);
        }
    }

    void DemolitionShow::SliceOff(int index, float x0, float x1)
    {
        const float sc = m_scale;
        ID2D1DeviceContext* dc = m_overlay.Dc();
        Building& src = m_buildings[static_cast<size_t>(index)];
        if (!src.canvas)
        {
            return;
        }
        // Don't leave thin slivers standing: take them with the slice.
        const float sliver = 36.0f * sc;
        x0 = std::max(x0, src.rect.left);
        x1 = std::min(x1, src.rect.right);
        if (x0 - src.rect.left < sliver)
        {
            x0 = src.rect.left;
        }
        if (src.rect.right - x1 < sliver)
        {
            x1 = src.rect.right;
        }
        for (const auto& g : src.gaps)
        {
            if (g.second <= x0 && x0 - g.second < sliver)
            {
                x0 = std::min(x0, g.second);
            }
            if (g.first >= x1 && g.first - x1 < sliver)
            {
                x1 = std::max(x1, g.first);
            }
        }
        if (x1 - x0 < 8.0f * sc)
        {
            return;
        }
        // Hardly anything would be left: the whole window goes.
        if (GapWidth(src, x0, x1) > src.W() * 0.75f)
        {
            Detonate(index);
            return;
        }

        // The slice's pixels become a building of their own, which collapses.
        const D2D1_SIZE_U px = src.canvas->GetPixelSize();
        const float kx = px.width / std::max(1.0f, src.W());
        const UINT32 u0 = static_cast<UINT32>(Clamp((x0 - src.rect.left) * kx, 0.0f, static_cast<float>(px.width)));
        const UINT32 u1 = static_cast<UINT32>(Clamp((x1 - src.rect.left) * kx, 0.0f, static_cast<float>(px.width)));
        if (u1 <= u0 + 1 || px.height < 2)
        {
            return;
        }
        ComPtr<ID2D1Bitmap1> pixels;
        const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        const D2D1_RECT_U from = D2D1::RectU(u0, 0, u1, px.height);
        const D2D1_POINT_2U zero = D2D1::Point2U(0, 0);
        if (FAILED(dc->CreateBitmap(D2D1::SizeU(u1 - u0, px.height), nullptr, 0, &props, &pixels)) ||
            FAILED(pixels->CopyFromBitmap(&zero, src.canvas.Get(), &from)))
        {
            return;
        }
        m_keepAlive.push_back(pixels);

        Building slice;
        slice.rect = D2D1::RectF(src.rect.left + u0 / kx, src.rect.top, src.rect.left + u1 / kx, src.rect.bottom);
        slice.hwnd = src.hwnd;
        slice.bitmap = pixels;
        slice.rowH = src.rowH;
        slice.rows = src.rows;
        slice.gravity = src.gravity;
        slice.tiltMax = Random().Uniform(1.0f, 4.0f) * Random().Sign();
        const float margin = slice.W() * 0.25f + 40.0f * sc;
        slice.pileX0 = slice.rect.left - margin;
        slice.pileBin = src.pileBin;
        slice.pile.assign(static_cast<size_t>((slice.W() + 2 * margin) / slice.pileBin) + 1, 0.0f);

        // Blank the slice out of the window that's left standing.
        DrawIntoBitmap(dc, src.canvas.Get(), false, [&]
        {
            dc->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(u0), 0.0f, static_cast<float>(u1), static_cast<float>(px.height)),
                D2D1_ANTIALIAS_MODE_ALIASED);
            dc->Clear(D2D1::ColorF(0, 0, 0, 0));
            dc->PopAxisAlignedClip();
        });
        src.gaps.push_back({ slice.rect.left, slice.rect.right });
        src.craters.erase(std::remove_if(src.craters.begin(), src.craters.end(),
            [&](const Building::Crater& c) { return c.x >= slice.rect.left && c.x < slice.rect.right; }), src.craters.end());

        // Add it just in front of what's left of its window ('src' is invalid after this).
        const int k = static_cast<int>(m_buildings.size());
        m_buildings.push_back(std::move(slice));
        auto pos = std::find(m_order.begin(), m_order.end(), index);
        m_order.insert(pos, k);
        Detonate(k);
    }

    bool DemolitionShow::IsStanding(int i) const
    {
        const Building::State s = m_buildings[i].state;
        return s == Building::State::Standing || s == Building::State::Charging;
    }

    bool DemolitionShow::IsArmed(int i) const
    {
        return m_buildings[i].state == Building::State::Charging;
    }

    std::vector<D2D1_POINT_2F> DemolitionShow::SuggestCharges(int i, int maxCount) const
    {
        std::vector<D2D1_POINT_2F> result;
        const Building& b = m_buildings[i];
        // Keep the charges on screen even if the window hangs off the bottom.
        const D2D1_RECT_F r = Intersect(b.rect, D2D1::RectF(0, 0, m_width, FloorAt((b.rect.left + b.rect.right) * 0.5f)));
        if (IsEmpty(r))
        {
            return result;
        }
        const float w = r.right - r.left;
        const int n = Clamp(static_cast<int>(w / (250.0f * m_scale)) + 1, 2, std::max(2, maxCount));
        const float y = r.bottom - std::min(b.rowH * 0.5f, 20.0f * m_scale);
        for (int k = 0; k < n; ++k)
        {
            result.push_back(D2D1::Point2F(r.left + w * (k + 0.5f) / n, std::max(r.top + 4.0f * m_scale, y)));
        }
        return result;
    }

    void DemolitionShow::AddCharge(int i, D2D1_POINT_2F p)
    {
        m_buildings[i].charges.push_back(p);
    }

    void DemolitionShow::Arm(int i)
    {
        if (m_buildings[i].state == Building::State::Standing)
        {
            StartCharging(m_buildings[i]);
        }
    }

    bool DemolitionShow::Settled() const
    {
        for (const Building& b : m_buildings)
        {
            if (b.state != Building::State::Gone)
            {
                return false;
            }
        }
        return m_debris.empty() && m_pending.empty();
    }

    void DemolitionShow::BeginFadeOut()
    {
        m_fadeRequested = true;
    }

    bool DemolitionShow::Render()
    {
        ID2D1DeviceContext* dc = m_overlay.BeginDraw();
        Draw(dc);
        return m_overlay.EndDraw();
    }

    void DemolitionShow::Draw(ID2D1DeviceContext* dc)
    {
        const D2D1_RECT_F full = D2D1::RectF(0, 0, m_width, m_height);

        const bool fading = m_fade < 1.0f;
        if (fading)
        {
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr,
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), m_fade), nullptr);
        }

        DrawBitmapPart(dc, m_background.Get(), full, nullptr, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        if (m_underlay)
        {
            m_underlay(dc);
            dc->SetTransform(Matrix3x2F::Identity());
        }

        Matrix3x2F shake = Matrix3x2F::Identity();
        if (m_shakeTime > 0.0f)
        {
            const float amp = 8.0f * m_scale * (m_shakeTime / kShakeTime);
            shake = Matrix3x2F::Translation(Random().Uniform(-amp, amp), Random().Uniform(-amp, amp));
        }

        // Back-to-front.
        for (auto it = m_order.rbegin(); it != m_order.rend(); ++it)
        {
            DrawBuilding(dc, m_buildings[static_cast<size_t>(*it)], shake);
        }

        dc->SetTransform(shake);
        DrawBitmapPart(dc, m_rubble.Get(), full, nullptr, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);

        // The taskbar stays put (straight from the screen grab).
        dc->SetTransform(Matrix3x2F::Identity());
        if (m_screen)
        {
            for (const D2D1_RECT_F& t : m_taskbars)
            {
                DrawBitmapPart(dc, m_screen.Get(), t, &t, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            }
        }

        // Charges that haven't fired yet, LEDs lit solid.
        dc->SetTransform(shake);
        for (const PendingCharge& pc : m_pending)
        {
            const float s = m_scale;
            const D2D1_RECT_F box = D2D1::RectF(pc.x - 7 * s, pc.y - 4.5f * s, pc.x + 7 * s, pc.y + 4.5f * s);
            m_brush->SetColor(D2D1::ColorF(0.18f, 0.16f, 0.14f, 1.0f));
            dc->FillRectangle(box, m_brush.Get());
            m_brush->SetColor(D2D1::ColorF(1.0f, 0.1f, 0.05f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(pc.x + 3.5f * s, pc.y), 2.2f * s, 2.2f * s), m_brush.Get());
        }

        for (const Debris& d : m_debris)
        {
            DrawDebris(dc, d, shake);
        }

        for (const Dust& d : m_dust)
        {
            const float t = d.age / d.life;
            const float fadeIn = std::min(1.0f, d.age / 0.25f);
            const float a = d.alpha * fadeIn * std::pow(1.0f - t, 1.5f);
            if (a <= 0.01f)
            {
                continue;
            }
            ID2D1RadialGradientBrush* brush = m_dustBrush[d.shade].Get();
            brush->SetOpacity(a);
            dc->SetTransform(Matrix3x2F::Scale(d.radius, d.radius) * Matrix3x2F::Translation(d.x, d.y) * shake);
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(0, 0), 1.0f, 1.0f), brush);
        }

        for (const Flash& f : m_flashes)
        {
            if (f.age < 0.0f)
            {
                continue;
            }
            const float t = f.age / f.life;
            const float r = f.radius * (0.4f + 0.6f * t);
            m_flashBrush->SetOpacity(1.0f - t);
            dc->SetTransform(Matrix3x2F::Scale(r, r) * Matrix3x2F::Translation(f.x, f.y) * shake);
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(0, 0), 1.0f, 1.0f), m_flashBrush.Get());
        }

        dc->SetTransform(Matrix3x2F::Identity());
        if (fading)
        {
            dc->PopLayer();
        }
    }
}
