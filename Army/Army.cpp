// Army.cpp - see Army.h. The battlefield: the frozen desktop (shared
// demolition engine), the desktop icons, shells in flight, and the vehicles.
#include "Army.h"

using namespace dd;
using D2D1::Matrix3x2F;

namespace army
{
    namespace
    {
        constexpr float kShellGravity = 600.0f; // px/s^2 at 100% scaling: a flattish arc
        constexpr float kIconGravity = 1500.0f;
        constexpr int kConvoy = 3;      // vehicles on the road at once, normally
        constexpr int kMaxVehicles = 7; // with extra ones sent in from the tray
        constexpr float kFocusShare = 0.75f; // shots that go at the shared focus window
    }

    Army::Army(Overlay& overlay, const demo::DesktopSnapshot& snapshot)
        : m_overlay(overlay)
    {
        ID2D1DeviceContext* dc = overlay.Dc();
        m_scale = overlay.DpiScale();
        m_width = static_cast<float>(overlay.Width());
        m_height = static_cast<float>(overlay.Height());
        for (const MonitorInfo& m : GetMonitors())
        {
            m_monitors.push_back(ToRectF(m.bounds, overlay.Origin()));
        }

        // The desktop icons, drawn by us so they can be knocked off.
        m_icons.Load(dc, overlay.Origin(), m_scale);

        demo::ShowOptions options;
        options.rubbleToFloor = true;       // all rubble ends up at the bottom of the screen
        options.manual = true;              // nothing collapses unless it's shot to pieces
        options.wallpaperBackground = true; // wallpaper behind everything; we draw the icons
        m_show = std::make_unique<demo::DemolitionShow>(overlay, snapshot, options);
        m_show->SetUnderlay([this](ID2D1DeviceContext* target) { m_icons.Draw(target); });

        m_brush = MakeBrush(dc, D2D1::ColorF(D2D1::ColorF::Black));
        ThrowIfFailed(overlay.Factory()->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                D2D1_LINE_JOIN_ROUND),
            nullptr, 0, &m_round), "CreateStrokeStyle");

        m_audio.Init();
        m_fire = LoadSoundVariants(L"tank_fire");
        if (m_fire.empty())
        {
            for (unsigned i = 0; i < 3; ++i)
            {
                m_fire.push_back(MakeExplosion(0.7f, 777u + i * 31u));
            }
        }

        m_launch = LoadSoundVariants(L"rocket_launch");
        if (m_launch.empty())
        {
            // A short roar, played pitched up into a hissing whoosh.
            for (unsigned i = 0; i < 3; ++i)
            {
                m_launch.push_back(MakeRumble(1.3f, 0.15f, 9100u + i * 17u));
            }
        }

        m_icbmLaunch = LoadSoundVariants(L"icbm_launch");
        if (m_icbmLaunch.empty())
        {
            // A long, heavy roar.
            for (unsigned i = 0; i < 2; ++i)
            {
                m_icbmLaunch.push_back(MakeRumble(4.5f, 0.6f, 5150u + i * 7u));
            }
        }
        m_icbmImpact = LoadSoundVariants(L"icbm_impact");
        if (m_icbmImpact.empty())
        {
            // A deep, long rolling boom (played well down in pitch).
            for (unsigned i = 0; i < 2; ++i)
            {
                m_icbmImpact.push_back(MakeRumble(5.0f, 0.45f, 6170u + i * 11u));
            }
        }

        overlay.SetTrayMenu({ { kCmdTank, L"Send in another tank", true },
                              { kCmdRockets, L"Send in a rocket launcher", true },
                              { kCmdIcbm, L"Send in an ICBM launcher", true },
                              { kCmdDrone, L"Send in a drone", true },
                              { kCmdArtillery, L"Send in artillery", true } });
    }

    ID2D1Factory* Army::Factory() const
    {
        return m_overlay.Factory();
    }

    float Army::GroundY(float x) const
    {
        return m_show->GroundY(Clamp(x, 0.0f, m_width - 1.0f));
    }

    float Army::FloorY(float x) const
    {
        return m_show->FloorY(Clamp(x, 0.0f, m_width - 1.0f));
    }

    D2D1_RECT_F Army::MonitorAt(float x) const
    {
        for (const D2D1_RECT_F& m : m_monitors)
        {
            if (x >= m.left && x < m.right)
            {
                return m;
            }
        }
        return m_monitors.empty() ? D2D1::RectF(0, 0, m_width, m_height) : m_monitors.front();
    }

    void Army::PlayFire(float volume, float pitch)
    {
        m_audio.Play(PickSound(m_fire), volume, pitch);
    }

    void Army::OnCommand(UINT command)
    {
        if (command >= kCmdTank && command <= kCmdArtillery && !m_exiting &&
            static_cast<int>(m_vehicles.size()) < kMaxVehicles)
        {
            SpawnVehicle(static_cast<int>(command - kCmdTank)); // tank, rockets, ICBM, drone, artillery
        }
    }

    void Army::BeginExit()
    {
        if (!m_exiting)
        {
            m_exiting = true;
            m_show->BeginFadeOut();
        }
    }

    void Army::SpawnVehicle(int kind)
    {
        // Mostly tanks and rocket launchers, some drones, and now and then an
        // ICBM launcher (only one of those on the road at a time when it's
        // picked at random).
        if (kind < 0)
        {
            const float roll = Random().Uniform(0.0f, 1.0f);
            kind = roll < 0.08f ? 2 : roll < 0.20f ? 4 : roll < 0.34f ? 3 : roll < 0.62f ? 1 : 0;
            for (const auto& v : m_vehicles)
            {
                if ((kind == 2 && dynamic_cast<const Icbm*>(v.get())) || (kind == 4 && dynamic_cast<const Artillery*>(v.get())))
                {
                    kind = 0; // one of those at a time is plenty
                }
            }
        }
        if (kind == 4)
        {
            m_vehicles.push_back(std::make_unique<Artillery>(*this));
        }
        else if (kind == 3)
        {
            m_vehicles.push_back(std::make_unique<Drone>(*this));
        }
        else if (kind == 2)
        {
            m_vehicles.push_back(std::make_unique<Icbm>(*this));
        }
        else if (kind == 1)
        {
            m_vehicles.push_back(std::make_unique<Mlrs>(*this));
        }
        else
        {
            m_vehicles.push_back(std::make_unique<Tank>(*this));
        }

        // Several sent in at once: line them up one behind another off the
        // screen instead of all on the same spot.
        Vehicle& v = *m_vehicles.back();
        for (int pass = 0; pass < 12; ++pass)
        {
            bool moved = false;
            for (size_t i = 0; i + 1 < m_vehicles.size(); ++i)
            {
                const Vehicle& o = *m_vehicles[i];
                if (o.Dir() != v.Dir() || o.Lane() != v.Lane() || o.Airborne() != v.Airborne())
                {
                    continue;
                }
                const float span = o.HalfLength() + v.HalfLength() + 30.0f * m_scale;
                const float ahead = (o.X() - v.X()) * v.Dir(); // > 0: o is in front
                if (ahead > -span && ahead < span)
                {
                    v.ShiftBack(span + ahead);
                    moved = true;
                }
            }
            if (!moved)
            {
                break;
            }
        }
    }

    // ------------------------------------------------------------------
    // Targets and shells
    // ------------------------------------------------------------------

    int Army::IconAt(float x, float y) const
    {
        const auto& icons = m_icons.Icons();
        for (size_t i = 0; i < icons.size(); ++i)
        {
            const swat::DesktopIcon& icon = icons[i];
            if (icon.gone)
            {
                continue;
            }
            const D2D1_RECT_F& r = icon.image;
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom && m_show->HitTest(x, y) < 0)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    float Army::NearestParkSpot(float x, float dir) const
    {
        float best = 1.0e9f;
        for (const auto& v : m_vehicles)
        {
            float spot = 0.0f;
            if (v->Dir() == dir && v->ParkSpot(spot))
            {
                best = std::min(best, std::fabs(spot - x));
            }
        }
        return best;
    }

    bool Army::LaneClear(const Vehicle& v, int lane, bool ignoreOncoming) const
    {
        const float sc = m_scale;
        for (const auto& o : m_vehicles)
        {
            if (o.get() == &v || o->Lane() != lane || o->Gone() || o->Airborne() || (ignoreOncoming && o->Dir() != v.Dir()))
            {
                continue;
            }
            // Someone alongside, just behind, or close ahead in that lane.
            const float ahead = (o->X() - v.X()) * v.Dir();
            const float span = o->HalfLength() + v.HalfLength();
            const float aheadRoom = (o->Dir() == v.Dir()) ? 60.0f * sc : 260.0f * sc; // oncoming: more room
            if (ahead > -(span + 30.0f * sc) && ahead < span + aheadRoom)
            {
                return false;
            }
        }
        return true;
    }

    float Army::ClearanceAhead(const Vehicle& v, int lane) const
    {
        float best = 1.0e6f;
        for (const auto& o : m_vehicles)
        {
            if (o.get() == &v || o->Dir() != v.Dir() || o->Lane() != lane || o->Gone() || o->Airborne())
            {
                continue;
            }
            const float ahead = (o->X() - v.X()) * v.Dir();
            if (ahead > 0.0f)
            {
                best = std::min(best, ahead - o->HalfLength() - v.HalfLength());
            }
        }
        return best;
    }

    int Army::PickFocus(D2D1_POINT_2F from, float reach) const
    {
        // A window that's showing within reach: sample the reachable band and
        // pick one of the windows seen there, the more visible, the likelier.
        const float sc = m_scale;
        std::vector<int> seen;
        for (const D2D1_RECT_F& mon : m_monitors)
        {
            for (int k = 0; k < 40; ++k)
            {
                const float x = Random().Uniform(mon.left, mon.right);
                if (std::fabs(x - from.x) > 1600.0f * sc && reach < 1.0f)
                {
                    continue;
                }
                const float ground = GroundY(x);
                const float top = std::max(mon.top, ground - std::min(reach, 0.5f) * (mon.bottom - mon.top));
                if (ground - 10.0f * sc <= top)
                {
                    continue;
                }
                const int i = m_show->HitTest(x, Random().Uniform(top, ground - 10.0f * sc));
                if (i >= 0 && m_show->IsStanding(i))
                {
                    seen.push_back(i);
                }
            }
        }
        return seen.empty() ? -1 : seen[static_cast<size_t>(Random().Int(0, static_cast<int>(seen.size()) - 1))];
    }

    bool Army::PickTarget(D2D1_POINT_2F from, float reach, D2D1_POINT_2F& target, bool anywhere) const
    {
        const float sc = m_scale;
        const D2D1_RECT_F mon = MonitorAt(from.x);
        float ground = GroundY(from.x);
        // The vehicle can't reach higher than this.
        float top = std::max(mon.top, ground - reach * (mon.bottom - mon.top));
        const float maxRange = anywhere ? 1.0e6f : 1600.0f * sc;

        // Coordinated fire: most shots, from every vehicle, go at one window
        // until it comes down. (The band reachable by tanks is where the
        // focus is chosen, so everyone can join in.)
        if (Random().Chance(kFocusShare) && m_show->BuildingCount() > 0)
        {
            if (m_focus < 0 || m_focus >= m_show->BuildingCount() || !m_show->IsStanding(m_focus))
            {
                m_focus = PickFocus(from, reach);
            }
            if (m_focus >= 0)
            {
                const D2D1_RECT_F r = m_show->BuildingRect(m_focus);
                for (int tries = 0; tries < 40; ++tries)
                {
                    const float x = Random().Uniform(std::max(r.left, 0.0f), std::min(r.right, m_width));
                    const float g = GroundY(x);
                    const D2D1_RECT_F m = MonitorAt(x);
                    const float t = anywhere ? m.top : std::max(m.top, GroundY(from.x) - reach * (mon.bottom - mon.top));
                    const float y0 = std::max(r.top, t);
                    const float y1 = std::min(r.bottom, g - 10.0f * sc);
                    if (y1 <= y0 || std::fabs(x - from.x) > maxRange)
                    {
                        continue;
                    }
                    const D2D1_POINT_2F p = D2D1::Point2F(x, Random().Uniform(y0, y1));
                    if (std::fabs(p.x - from.x) < 70.0f * sc && p.y > from.y - 90.0f * sc)
                    {
                        continue; // too close to fire at
                    }
                    if (m_show->HitTest(p.x, p.y) == m_focus) // a part of it that's still there and showing
                    {
                        target = p;
                        return true;
                    }
                }
                // Can't hit it from here: fall through to a random target.
            }
        }
        const auto& icons = m_icons.Icons();

        std::vector<D2D1_POINT_2F> candidates;
        for (int tries = 0; tries < 60 && candidates.size() < 12; ++tries)
        {
            D2D1_POINT_2F p{};
            if (Random().Chance(0.65f) && m_show->BuildingCount() > 0)
            {
                // Somewhere on a window still standing.
                const int i = Random().Int(0, m_show->BuildingCount() - 1);
                if (!m_show->IsStanding(i))
                {
                    continue;
                }
                const D2D1_RECT_F r = m_show->BuildingRect(i);
                if (anywhere)
                {
                    const float mid = Clamp((r.left + r.right) * 0.5f, 0.0f, m_width - 1.0f);
                    ground = GroundY(mid);
                    top = MonitorAt(mid).top;
                }
                const float y0 = std::max(r.top, top);
                const float y1 = std::min(r.bottom, ground - 10.0f * sc);
                const float x0 = std::max(r.left, 0.0f);
                const float x1 = std::min(r.right, m_width);
                if (y1 <= y0 || x1 <= x0)
                {
                    continue;
                }
                p = D2D1::Point2F(Random().Uniform(x0, x1), Random().Uniform(y0, y1));
            }
            else if (!icons.empty())
            {
                // A desktop icon.
                const swat::DesktopIcon& icon = icons[static_cast<size_t>(Random().Int(0, static_cast<int>(icons.size()) - 1))];
                if (icon.gone)
                {
                    continue;
                }
                p = D2D1::Point2F((icon.image.left + icon.image.right) * 0.5f, (icon.image.top + icon.image.bottom) * 0.5f);
                if (anywhere)
                {
                    ground = GroundY(p.x);
                    top = MonitorAt(p.x).top;
                }
            }
            else
            {
                continue;
            }
            if (p.y < top || p.y > ground - 6.0f * sc || std::fabs(p.x - from.x) > maxRange)
            {
                continue;
            }
            if (std::fabs(p.x - from.x) < 70.0f * sc && p.y > from.y - 90.0f * sc)
            {
                continue; // too close to fire at
            }
            // Only aim at what's actually showing there (the front window, or
            // an icon that isn't covered).
            if (m_show->HitTest(p.x, p.y) >= 0 || IconAt(p.x, p.y) >= 0)
            {
                candidates.push_back(p);
            }
        }
        if (candidates.empty())
        {
            return false;
        }
        target = candidates[static_cast<size_t>(Random().Int(0, static_cast<int>(candidates.size()) - 1))];
        return true;
    }

    D2D1_POINT_2F Army::PickAnyTarget(D2D1_POINT_2F from) const
    {
        D2D1_POINT_2F target{};
        if (PickTarget(from, 1.0f, target, true))
        {
            return target;
        }
        // Nothing showing anywhere: a random spot on a random monitor.
        const float sc = m_scale;
        const D2D1_RECT_F mon = m_monitors.empty() ? D2D1::RectF(0, 0, m_width, m_height)
            : m_monitors[static_cast<size_t>(Random().Int(0, static_cast<int>(m_monitors.size()) - 1))];
        const float x = Random().Uniform(mon.left + 0.2f * (mon.right - mon.left), mon.right - 0.2f * (mon.right - mon.left));
        const float ground = GroundY(x);
        const float y = Random().Uniform(mon.top + 80.0f * sc, std::max(mon.top + 90.0f * sc, ground - 160.0f * sc));
        return D2D1::Point2F(x, y);
    }

    D2D1_POINT_2F Army::LaunchVelocity(D2D1_POINT_2F from, D2D1_POINT_2F to, float speed) const
    {
        const float g = kShellGravity * m_scale;
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float flight = std::max(0.15f, std::sqrt(dx * dx + dy * dy) / std::max(1.0f, speed));
        return D2D1::Point2F(dx / flight, dy / flight - 0.5f * g * flight);
    }

    void Army::FireShell(D2D1_POINT_2F from, D2D1_POINT_2F to, float speed, float blastRadius)
    {
        Shell s;
        s.pos = from;
        s.target = to;
        s.vel = LaunchVelocity(from, to, speed);
        const float dx = to.x - from.x, dy = to.y - from.y;
        s.flight = std::max(0.15f, std::sqrt(dx * dx + dy * dy) / std::max(1.0f, speed));
        s.radius = blastRadius;
        m_shells.push_back(s);
    }

    void Army::FireRocket(D2D1_POINT_2F from, float angle, D2D1_POINT_2F to, float blastRadius)
    {
        const float sc = m_scale;
        Rocket r;
        r.p0 = from;
        r.p2 = to;
        // Up along the pod first, then curving over onto the target.
        const float dist = std::hypot(to.x - from.x, to.y - from.y);
        const float lead = Clamp(dist * 0.5f, 120.0f * sc, 500.0f * sc);
        r.p1 = D2D1::Point2F(from.x + std::cos(angle) * lead, from.y - std::sin(angle) * lead);
        const float pathLength = lead + std::hypot(to.x - r.p1.x, to.y - r.p1.y);
        r.flight = std::max(0.6f, pathLength / (750.0f * sc));
        r.pos = from;
        r.dir = D2D1::Point2F(std::cos(angle), -std::sin(angle));
        r.radius = blastRadius;
        m_rockets.push_back(r);
        m_audio.Play(PickSound(m_launch), 0.45f, Random().Uniform(1.8f, 2.2f));

        // A cloud of launch smoke.
        for (int i = 0; i < 8; ++i)
        {
            Smoke p;
            p.x = from.x;
            p.y = from.y;
            p.vx = -r.dir.x * Random().Uniform(20.0f, 90.0f) * sc + Random().Uniform(-40.0f, 40.0f) * sc;
            p.vy = -r.dir.y * Random().Uniform(20.0f, 90.0f) * sc + Random().Uniform(-30.0f, 20.0f) * sc;
            p.r = Random().Uniform(5.0f, 10.0f) * sc;
            p.life = Random().Uniform(1.2f, 2.2f);
            m_smoke.push_back(p);
        }
    }

    void Army::UpdateRockets(float dt)
    {
        const float sc = m_scale;
        for (size_t i = 0; i < m_rockets.size();)
        {
            Rocket& r = m_rockets[i];
            r.t += dt;
            // Accelerating along the curve.
            const float u = std::pow(Clamp(r.t / r.flight, 0.0f, 1.0f), 1.5f);
            const float a = 1.0f - u;
            const D2D1_POINT_2F prev = r.pos;
            r.pos = D2D1::Point2F(a * a * r.p0.x + 2.0f * a * u * r.p1.x + u * u * r.p2.x,
                a * a * r.p0.y + 2.0f * a * u * r.p1.y + u * u * r.p2.y);
            const float dx = r.pos.x - prev.x, dy = r.pos.y - prev.y;
            const float len = std::hypot(dx, dy);
            if (len > 0.01f)
            {
                r.dir = D2D1::Point2F(dx / len, dy / len);
            }
            // Smoke trail.
            r.smokeTimer -= dt;
            while (r.smokeTimer <= 0.0f)
            {
                r.smokeTimer += 0.018f;
                Smoke p;
                p.x = r.pos.x - r.dir.x * 6.0f * sc;
                p.y = r.pos.y - r.dir.y * 6.0f * sc;
                p.vx = Random().Uniform(-8.0f, 8.0f) * sc;
                p.vy = Random().Uniform(-10.0f, 4.0f) * sc;
                p.r = Random().Uniform(2.5f, 4.0f) * sc;
                p.life = Random().Uniform(1.0f, 1.8f);
                m_smoke.push_back(p);
            }
            if (r.t >= r.flight)
            {
                const Rocket done = r;
                m_rockets[i] = m_rockets.back();
                m_rockets.pop_back();
                Impact(done.p2.x, done.p2.y, done.radius);
                continue;
            }
            ++i;
        }

        for (Smoke& p : m_smoke)
        {
            p.age += dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            p.vx *= std::exp(-1.2f * dt);
            p.vy = p.vy * std::exp(-1.2f * dt) - 6.0f * sc * dt;
            p.r += 9.0f * sc * dt;
        }
        m_smoke.erase(std::remove_if(m_smoke.begin(), m_smoke.end(), [](const Smoke& p) { return p.age >= p.life; }), m_smoke.end());
    }

    void Army::DrawRockets(ID2D1DeviceContext* dc)
    {
        const float sc = m_scale;
        dc->SetTransform(Matrix3x2F::Identity());
        for (const Smoke& p : m_smoke)
        {
            const float t = p.age / p.life;
            m_brush->SetColor(D2D1::ColorF(0.82f, 0.80f, 0.76f, 0.5f * (1.0f - t) * std::min(1.0f, p.age * 8.0f + 0.3f)));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x, p.y), p.r, p.r), m_brush.Get());
        }
        for (const Rocket& r : m_rockets)
        {
            const float angle = std::atan2(r.dir.y, r.dir.x) * 180.0f / kPi;
            dc->SetTransform(Matrix3x2F::Rotation(angle) * Matrix3x2F::Scale(sc, sc) *
                Matrix3x2F::Translation(r.pos.x, r.pos.y));
            // Exhaust flame, flickering.
            const float flame = Random().Uniform(7.0f, 11.0f);
            m_brush->SetColor(D2D1::ColorF(1.0f, 0.55f, 0.1f, 0.75f));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(-6.0f - flame * 0.5f, 0.0f), flame * 0.5f, 2.2f), m_brush.Get());
            m_brush->SetColor(D2D1::ColorF(1.0f, 0.95f, 0.7f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(-6.5f, 0.0f), 2.0f, 1.3f), m_brush.Get());
            // Body, nose and fins.
            m_brush->SetColor(D2D1::ColorF(0.85f, 0.85f, 0.80f, 1.0f));
            dc->FillRectangle(D2D1::RectF(-6.0f, -1.3f, 4.0f, 1.3f), m_brush.Get());
            m_brush->SetColor(D2D1::ColorF(0.35f, 0.38f, 0.22f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(4.5f, 0.0f), 2.2f, 1.3f), m_brush.Get());
            dc->DrawLine(D2D1::Point2F(-6.0f, -2.6f), D2D1::Point2F(-3.5f, -1.2f), m_brush.Get(), 1.0f);
            dc->DrawLine(D2D1::Point2F(-6.0f, 2.6f), D2D1::Point2F(-3.5f, 1.2f), m_brush.Get(), 1.0f);
        }
        dc->SetTransform(Matrix3x2F::Identity());
    }

    // ------------------------------------------------------------------
    // The ICBM
    // ------------------------------------------------------------------

    void Army::AddSmoke(float x, float y, float vx, float vy, float r, float life)
    {
        Smoke p;
        p.x = x;
        p.y = y;
        p.vx = vx;
        p.vy = vy;
        p.r = r;
        p.life = life;
        m_smoke.push_back(p);
    }

    void Army::FireMissile(D2D1_POINT_2F from, D2D1_POINT_2F to, float blastRadius)
    {
        const float sc = m_scale;
        Missile m;
        m.pos = from;
        m.target = to;
        m.radius = blastRadius;
        m.vy = -120.0f * sc; // pushed out by gas first, motor lights a moment later
        m_missiles.push_back(m);
        m_audio.Play(PickSound(m_fire), 0.55f, 0.5f); // the thump of the gas charge

        // A white cloud of gas billowing out sideways at the base.
        for (int i = 0; i < 16; ++i)
        {
            const float side = Random().Sign();
            AddSmoke(from.x + Random().Uniform(-8.0f, 8.0f) * sc, from.y + Random().Uniform(-6.0f, 10.0f) * sc,
                side * Random().Uniform(30.0f, 140.0f) * sc, Random().Uniform(-30.0f, 5.0f) * sc,
                Random().Uniform(6.0f, 12.0f) * sc, Random().Uniform(1.5f, 2.8f));
        }
    }

    void Army::UpdateMissiles(float dt)
    {
        const float sc = m_scale;
        for (size_t i = 0; i < m_missiles.size();)
        {
            Missile& m = m_missiles[i];
            m.t += dt;
            bool done = false;
            switch (m.phase)
            {
            case Missile::Phase::Eject:
                m.vy += 90.0f * sc * dt; // slowing as the push runs out
                m.pos.y += m.vy * dt;
                if (m.t >= 0.45f)
                {
                    // Ignition.
                    m.phase = Missile::Phase::Boost;
                    m.t = 0.0f;
                    m_audio.Play(PickSound(m_icbmLaunch), 0.85f, Random().Uniform(0.9f, 1.0f));
                    for (int k = 0; k < 20; ++k)
                    {
                        AddSmoke(m.pos.x + Random().Uniform(-10.0f, 10.0f) * sc, m.pos.y + Random().Uniform(0.0f, 30.0f) * sc,
                            Random().Uniform(-120.0f, 120.0f) * sc, Random().Uniform(-20.0f, 40.0f) * sc,
                            Random().Uniform(8.0f, 16.0f) * sc, Random().Uniform(2.0f, 3.5f));
                    }
                }
                break;

            case Missile::Phase::Boost:
                m.vy -= 380.0f * sc * dt;
                m.pos.y += m.vy * dt;
                m.smokeTimer -= dt;
                while (m.smokeTimer <= 0.0f)
                {
                    m.smokeTimer += 0.012f;
                    AddSmoke(m.pos.x + Random().Uniform(-3.0f, 3.0f) * sc, m.pos.y + Random().Uniform(4.0f, 14.0f) * sc,
                        Random().Uniform(-25.0f, 25.0f) * sc, Random().Uniform(10.0f, 50.0f) * sc,
                        Random().Uniform(5.0f, 9.0f) * sc, Random().Uniform(2.5f, 4.0f));
                }
                if (m.pos.y + kMissileLength * sc < MonitorAt(m.pos.x).top - 40.0f * sc)
                {
                    m.phase = Missile::Phase::Away; // off the top of the screen
                    m.t = 0.0f;
                }
                break;

            case Missile::Phase::Away:
                if (m.t >= 2.2f)
                {
                    // The warhead comes back in, steeply, from above the target.
                    const float side = Random().Sign();
                    m.start = D2D1::Point2F(Clamp(m.target.x + side * Random().Uniform(120.0f, 260.0f) * sc, 0.0f, m_width),
                        MonitorAt(m.target.x).top - 40.0f * sc);
                    m.pos = m.start;
                    m.phase = Missile::Phase::Reentry;
                    m.t = 0.0f;
                }
                break;

            case Missile::Phase::Reentry:
            {
                constexpr float kFall = 0.85f;
                const float u = Clamp(m.t / kFall, 0.0f, 1.0f);
                m.pos = D2D1::Point2F(Lerp(m.start.x, m.target.x, u), Lerp(m.start.y, m.target.y, u));
                m.smokeTimer -= dt;
                while (m.smokeTimer <= 0.0f)
                {
                    m.smokeTimer += 0.02f;
                    AddSmoke(m.pos.x, m.pos.y, Random().Uniform(-6.0f, 6.0f) * sc, Random().Uniform(-6.0f, 6.0f) * sc,
                        Random().Uniform(2.0f, 3.5f) * sc, Random().Uniform(0.8f, 1.4f));
                }
                if (m.t >= kFall)
                {
                    done = true;
                }
                break;
            }
            }

            if (done)
            {
                const Missile hit = m;
                m_missiles[i] = m_missiles.back();
                m_missiles.pop_back();
                Impact(hit.target.x, hit.target.y, hit.radius);
                Boom b;
                b.x = hit.target.x;
                b.y = hit.target.y;
                b.r = hit.radius;
                m_booms.push_back(b);
                m_audio.Play(PickSound(m_icbmImpact), 1.0f, Random().Uniform(0.5f, 0.6f));
                // A column of smoke rising over the blast.
                for (int k = 0; k < 36; ++k)
                {
                    const float a = Random().Uniform(0.0f, 2.0f * kPi);
                    const float d = Random().Uniform(0.0f, 0.6f) * hit.radius;
                    AddSmoke(hit.target.x + std::cos(a) * d, hit.target.y + std::sin(a) * d * 0.6f,
                        Random().Uniform(-40.0f, 40.0f) * sc, -Random().Uniform(20.0f, 90.0f) * sc,
                        Random().Uniform(14.0f, 30.0f) * sc, Random().Uniform(3.0f, 5.5f));
                }
                continue;
            }
            ++i;
        }

        for (Boom& b : m_booms)
        {
            b.age += dt;
        }
        m_booms.erase(std::remove_if(m_booms.begin(), m_booms.end(), [](const Boom& b) { return b.age >= 2.0f; }), m_booms.end());
    }

    void Army::DrawMissiles(ID2D1DeviceContext* dc)
    {
        const float sc = m_scale;
        ID2D1SolidColorBrush* b = m_brush.Get();
        for (const Missile& m : m_missiles)
        {
            if (m.phase == Missile::Phase::Eject || m.phase == Missile::Phase::Boost)
            {
                // Upright: missile space x runs up the screen from the tail.
                dc->SetTransform(Matrix3x2F::Rotation(-90.0f) * Matrix3x2F::Scale(sc, sc) * Matrix3x2F::Translation(m.pos.x, m.pos.y));
                if (m.phase == Missile::Phase::Boost)
                {
                    const float grow = std::min(1.0f, m.t * 4.0f);
                    const float flicker = Random().Uniform(0.0f, 6.0f);
                    b->SetColor(D2D1::ColorF(1.0f, 0.5f, 0.1f, 0.8f));
                    dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(-(14.0f + flicker) * grow, 0.0f), (16.0f + flicker) * grow, 5.5f), b);
                    b->SetColor(D2D1::ColorF(1.0f, 0.95f, 0.7f, 1.0f));
                    dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(-6.0f * grow, 0.0f), 7.0f * grow, 3.2f), b);
                }
                DrawMissile(dc, b, m_overlay.Factory());
            }
            else if (m.phase == Missile::Phase::Reentry)
            {
                // A white-hot warhead with a glowing streak behind it.
                dc->SetTransform(Matrix3x2F::Identity());
                const float dx = m.target.x - m.start.x, dy = m.target.y - m.start.y;
                const float len = std::max(1.0f, std::hypot(dx, dy));
                const D2D1_POINT_2F back = D2D1::Point2F(m.pos.x - dx / len * 80.0f * sc, m.pos.y - dy / len * 80.0f * sc);
                const D2D1_POINT_2F mid = D2D1::Point2F((back.x + m.pos.x) * 0.5f, (back.y + m.pos.y) * 0.5f);
                b->SetColor(D2D1::ColorF(1.0f, 0.55f, 0.15f, 0.35f));
                dc->DrawLine(back, m.pos, b, 7.0f * sc, m_round.Get());
                b->SetColor(D2D1::ColorF(1.0f, 0.9f, 0.6f, 0.9f));
                dc->DrawLine(mid, m.pos, b, 3.0f * sc, m_round.Get());
                b->SetColor(D2D1::ColorF(1.0f, 1.0f, 0.95f, 1.0f));
                dc->FillEllipse(D2D1::Ellipse(m.pos, 3.5f * sc, 3.5f * sc), b);
            }
        }

        dc->SetTransform(Matrix3x2F::Identity());
        for (const Boom& boom : m_booms)
        {
            const D2D1_POINT_2F c = D2D1::Point2F(boom.x, boom.y);
            const float a = boom.age;
            // Fireball, cooling from yellow to dark red.
            const float fire = 1.0f - a / 2.0f;
            const float fr = boom.r * (0.55f + 0.4f * std::min(1.0f, a * 2.0f));
            b->SetColor(D2D1::ColorF(Lerp(0.55f, 1.0f, fire), Lerp(0.1f, 0.75f, fire * fire), 0.1f, 0.7f * fire));
            dc->FillEllipse(D2D1::Ellipse(c, fr, fr * 0.85f), b);
            // Shock ring racing outwards.
            if (a < 0.9f)
            {
                const float k = 1.0f - a / 0.9f;
                const float rr = boom.r * (0.4f + a * 3.0f);
                b->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.6f * k));
                dc->DrawEllipse(D2D1::Ellipse(c, rr, rr), b, 6.0f * sc * k + 0.5f);
            }
            // Blinding flash.
            if (a < 0.4f)
            {
                const float k = 1.0f - a / 0.4f;
                const float r = boom.r * 1.4f * (0.6f + a);
                b->SetColor(D2D1::ColorF(1.0f, 1.0f, 0.92f, 0.85f * k));
                dc->FillEllipse(D2D1::Ellipse(c, r, r), b);
            }
        }
    }

    void Army::Impact(float x, float y, float radius)
    {
        if (radius < 120.0f * m_scale)
        {
            // The front window there takes the hit (a hole and falling chunks);
            // otherwise it's a blast on the open desktop.
            m_show->Blast(x, y, radius, m_show->HitTest(x, y));
        }
        else
        {
            // A warhead: every window in the blast area takes it. A window
            // that's entirely inside comes down; the rest get a huge hole.
            const int front = m_show->HitTest(x, y);
            m_show->Blast(x, y, radius, front);
            for (int i = 0; i < m_show->BuildingCount(); ++i)
            {
                if (i == front || !m_show->IsStanding(i))
                {
                    continue;
                }
                const D2D1_RECT_F r = m_show->BuildingRect(i);
                const float nx = Clamp(x, r.left, r.right), ny = Clamp(y, r.top, r.bottom);
                if (std::hypot(nx - x, ny - y) > radius)
                {
                    continue; // out of reach
                }
                const float farthest = std::max(std::hypot(r.left - x, r.top - y), std::max(std::hypot(r.right - x, r.top - y),
                    std::max(std::hypot(r.left - x, r.bottom - y), std::hypot(r.right - x, r.bottom - y))));
                if (farthest < radius * 1.05f)
                {
                    m_show->Collapse(i);
                }
                else
                {
                    m_show->Blast(x, y, radius, i);
                }
            }
            if (front >= 0 && m_show->IsStanding(front))
            {
                const D2D1_RECT_F r = m_show->BuildingRect(front);
                const float farthest = std::max(std::hypot(r.left - x, r.top - y), std::max(std::hypot(r.right - x, r.top - y),
                    std::max(std::hypot(r.left - x, r.bottom - y), std::hypot(r.right - x, r.bottom - y))));
                if (farthest < radius * 1.05f)
                {
                    m_show->Collapse(front);
                }
            }
        }

        // Icons caught in the blast, and not hidden behind a window, are knocked down.
        const auto& icons = m_icons.Icons();
        for (size_t i = 0; i < icons.size(); ++i)
        {
            const swat::DesktopIcon& icon = icons[i];
            if (icon.gone)
            {
                continue;
            }
            const float cx = (icon.image.left + icon.image.right) * 0.5f;
            const float cy = (icon.image.top + icon.image.bottom) * 0.5f;
            const float reach = radius * 1.2f + (icon.image.right - icon.image.left) * 0.5f;
            if (std::hypot(cx - x, cy - y) < reach && m_show->HitTest(cx, cy) < 0)
            {
                KnockIcon(static_cast<int>(i), x);
            }
        }
    }

    void Army::KnockIcon(int index, float fromX)
    {
        const swat::DesktopIcon& icon = m_icons.Icons()[static_cast<size_t>(index)];
        const float sc = m_scale;
        FallingIcon f;
        f.bitmap = icon.bitmap;
        f.w = icon.image.right - icon.image.left;
        f.h = icon.image.bottom - icon.image.top;
        f.x = icon.image.left + f.w * 0.5f;
        f.y = icon.image.top + f.h * 0.5f;
        const float away = f.x >= fromX ? 1.0f : -1.0f;
        f.vx = away * Random().Uniform(60.0f, 220.0f) * sc;
        f.vy = -Random().Uniform(150.0f, 380.0f) * sc;
        f.spin = Random().Uniform(-420.0f, 420.0f);
        m_icons.SetGone(index);
        if (f.bitmap)
        {
            m_fallen.push_back(f);
        }
    }

    void Army::UpdateIcons(float dt)
    {
        const float sc = m_scale;
        for (FallingIcon& f : m_fallen)
        {
            if (f.landed)
            {
                f.y = GroundY(f.x) - f.h * 0.5f; // rides up as the rubble heap grows
                continue;
            }
            f.vy += kIconGravity * sc * dt;
            f.x += f.vx * dt;
            f.y += f.vy * dt;
            f.angle += f.spin * dt;
            f.x = Clamp(f.x, f.w * 0.5f, m_width - f.w * 0.5f);
            const float ground = GroundY(f.x);
            if (f.y + f.h * 0.5f >= ground && f.vy > 0.0f)
            {
                f.y = ground - f.h * 0.5f;
                if (f.bounces < 1 && f.vy > 260.0f * sc)
                {
                    f.vy *= -0.3f;
                    f.vx *= 0.5f;
                    f.spin *= 0.5f;
                    ++f.bounces;
                }
                else
                {
                    // Comes to rest lying on one side or another.
                    f.landed = true;
                    f.angle = std::round(f.angle / 90.0f) * 90.0f + Random().Uniform(-8.0f, 8.0f);
                    f.vx = f.vy = f.spin = 0.0f;
                }
            }
        }
    }

    // ------------------------------------------------------------------
    // Frame
    // ------------------------------------------------------------------

    void Army::Update(float dt)
    {
        m_show->Update(dt);
        m_icons.Update(dt);

        if (!m_exiting)
        {
            for (auto& v : m_vehicles)
            {
                v->Update(dt);
            }
            // A vehicle that has driven off the far side disappears, and a new
            // one takes its place shortly after (from a random side).
            for (size_t i = 0; i < m_vehicles.size();)
            {
                if (m_vehicles[i]->Gone())
                {
                    m_vehicles.erase(m_vehicles.begin() + static_cast<std::ptrdiff_t>(i));
                    m_nextVehicle = std::min(m_nextVehicle, Random().Uniform(0.6f, 1.5f));
                    continue;
                }
                ++i;
            }
            // Keep a convoy of a few on the road, arriving a few seconds apart.
            m_nextVehicle -= dt;
            if (m_nextVehicle <= 0.0f)
            {
                if (static_cast<int>(m_vehicles.size()) < kConvoy)
                {
                    SpawnVehicle();
                    m_nextVehicle = Random().Uniform(3.0f, 6.0f);
                }
                else
                {
                    m_nextVehicle = 0.5f;
                }
            }
        }

        for (size_t i = 0; i < m_shells.size();)
        {
            Shell& s = m_shells[i];
            s.t += dt;
            s.vel.y += kShellGravity * m_scale * dt;
            s.pos.x += s.vel.x * dt;
            s.pos.y += s.vel.y * dt;
            if (s.t >= s.flight)
            {
                const Shell done = s;
                m_shells[i] = m_shells.back();
                m_shells.pop_back();
                Impact(done.target.x, done.target.y, done.radius);
                continue;
            }
            ++i;
        }

        UpdateRockets(dt);
        UpdateMissiles(dt);
        UpdateIcons(dt);
    }

    void Army::DrawIcons(ID2D1DeviceContext* dc)
    {
        for (const FallingIcon& f : m_fallen)
        {
            dc->SetTransform(Matrix3x2F::Rotation(f.angle) * Matrix3x2F::Translation(f.x, f.y));
            const D2D1_RECT_F r = D2D1::RectF(-f.w * 0.5f, -f.h * 0.5f, f.w * 0.5f, f.h * 0.5f);
            dc->DrawBitmap(f.bitmap.Get(), &r, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, nullptr);
        }
        dc->SetTransform(Matrix3x2F::Identity());
    }

    void Army::DrawShells(ID2D1DeviceContext* dc)
    {
        const float sc = m_scale;
        dc->SetTransform(Matrix3x2F::Identity());
        for (const Shell& s : m_shells)
        {
            // A bright tracer with a short tail.
            const float len = std::max(1.0f, std::hypot(s.vel.x, s.vel.y));
            const D2D1_POINT_2F tail = D2D1::Point2F(s.pos.x - s.vel.x / len * 16.0f * sc, s.pos.y - s.vel.y / len * 16.0f * sc);
            m_brush->SetColor(D2D1::ColorF(1.0f, 0.75f, 0.25f, 0.45f));
            dc->DrawLine(tail, s.pos, m_brush.Get(), 4.0f * sc, m_round.Get());
            m_brush->SetColor(D2D1::ColorF(1.0f, 0.97f, 0.8f, 1.0f));
            dc->DrawLine(D2D1::Point2F((tail.x + s.pos.x) * 0.5f, (tail.y + s.pos.y) * 0.5f), s.pos, m_brush.Get(), 2.0f * sc, m_round.Get());
        }
    }

    bool Army::Render()
    {
        ID2D1DeviceContext* dc = m_overlay.BeginDraw();
        m_show->Draw(dc); // the frozen desktop, holes, rubble, smoke and flashes
        dc->SetTransform(Matrix3x2F::Identity());

        const float fade = m_show->Fade();
        if (fade < 1.0f)
        {
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr,
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), fade), nullptr);
        }
        DrawIcons(dc);
        // Far lane first, so the near lane passes in front of it.
        std::vector<Vehicle*> order;
        for (auto& v : m_vehicles)
        {
            order.push_back(v.get());
        }
        std::stable_sort(order.begin(), order.end(), [](const Vehicle* a, const Vehicle* b) { return a->LaneDepth() > b->LaneDepth(); });
        for (Vehicle* v : order)
        {
            v->Draw(dc);
            dc->SetTransform(Matrix3x2F::Identity());
        }
        DrawShells(dc);
        DrawRockets(dc);
        DrawMissiles(dc);
        if (fade < 1.0f)
        {
            dc->PopLayer();
        }
        return m_overlay.EndDraw();
    }
}
