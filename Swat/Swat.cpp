// Swat.cpp - see Swat.h.
#include "Swat.h"

#include <climits>
#include <dwmapi.h>
#include <utility>

using namespace dd;
using D2D1::Matrix3x2F;

namespace swat
{
    // ------------------------------------------------------------------
    // World
    // ------------------------------------------------------------------

    namespace
    {
        using Span = std::pair<float, float>;

        void SubtractSpan(std::vector<Span>& spans, float a, float b)
        {
            std::vector<Span> out;
            out.reserve(spans.size() + 1);
            for (const Span& s : spans)
            {
                if (b <= s.first || a >= s.second)
                {
                    out.push_back(s);
                    continue;
                }
                if (a > s.first)
                {
                    out.push_back({ s.first, a });
                }
                if (b < s.second)
                {
                    out.push_back({ b, s.second });
                }
            }
            spans.swap(out);
        }

        bool Contains(const D2D1_RECT_F& r, float x, float y)
        {
            return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
        }
    }

    void World::Refresh(HWND exclude, POINT origin, float scale,
        const std::vector<WinRect>* frozen, const std::vector<Surface>* extra)
    {
        m_windows.clear();
        m_surfaces.clear();
        m_monitors.clear();
        m_work.clear();
        m_bottom = 0.0f;

        for (const MonitorInfo& m : GetMonitors())
        {
            m_monitors.push_back(ToRectF(m.bounds, origin));
            m_work.push_back(ToRectF(m.work, origin));
            m_bottom = std::max(m_bottom, m_monitors.back().bottom);
        }

        if (frozen)
        {
            m_windows = *frozen;
        }
        else
        {
            EnumOptions opt;
            opt.exclude = exclude;
            opt.minWidth = 60;
            opt.minHeight = 40;
            for (const TopWindow& w : EnumerateTopWindows(opt))
            {
                m_windows.push_back({ w.hwnd, ToRectF(w.frame, origin) });
            }
        }

        // Leave head room: no standing on ledges hard against the top of a monitor.
        const float clearance = 40.0f * scale;
        const float minLength = 24.0f * scale;

        auto addLedge = [&](HWND hwnd, float y, float left, float right, size_t occluders, bool edges, int icon)
        {
            // Icons in the top row sit right under the top of the screen; let
            // the team stand on them anyway.
            const float headRoom = icon >= 0 ? 0.0f : clearance;
            std::vector<Span> spans{ { left, right } };
            // Remove the parts hidden behind windows in front.
            for (size_t j = 0; j < occluders; ++j)
            {
                const D2D1_RECT_F& o = m_windows[j].r;
                if (o.top <= y - 2.0f && o.bottom > y - 2.0f)
                {
                    SubtractSpan(spans, o.left, o.right);
                }
            }
            // Keep only what's on a monitor.
            std::vector<Span> pieces;
            for (const D2D1_RECT_F& m : m_monitors)
            {
                if (y < m.top + headRoom || y > m.bottom)
                {
                    continue;
                }
                for (const Span& s : spans)
                {
                    const float a = std::max(s.first, m.left);
                    const float b = std::min(s.second, m.right);
                    if (b > a)
                    {
                        pieces.push_back({ a, b });
                    }
                }
            }
            std::sort(pieces.begin(), pieces.end());
            // Join pieces that touch (a window spanning two monitors).
            std::vector<Span> merged;
            for (const Span& p : pieces)
            {
                if (!merged.empty() && p.first <= merged.back().second + 0.5f)
                {
                    merged.back().second = std::max(merged.back().second, p.second);
                }
                else
                {
                    merged.push_back(p);
                }
            }
            for (const Span& p : merged)
            {
                if (p.second - p.first < minLength)
                {
                    continue;
                }
                Surface s;
                s.hwnd = hwnd;
                s.y = y;
                s.x0 = p.first;
                s.x1 = p.second;
                s.leftEdge = edges && p.first == left;
                s.rightEdge = edges && p.second == right;
                s.icon = icon;
                m_surfaces.push_back(s);
            }
        };

        for (size_t i = 0; i < m_windows.size(); ++i)
        {
            const WinRect& w = m_windows[i];
            addLedge(w.hwnd, w.r.top, w.r.left, w.r.right, i, true, -1);
        }
        // Floors: the bottom of each monitor's work area (top of the taskbar).
        for (const D2D1_RECT_F& work : m_work)
        {
            addLedge(nullptr, work.bottom, work.left, work.right, m_windows.size(), false, -1);
        }
        // Monitors side by side at the same height: one continuous floor, so the
        // team can walk from screen to screen. (Different heights stay separate;
        // AtLedgeEnd hops, rappels, jumps or climbs between them.)
        for (bool merged = true; merged;)
        {
            merged = false;
            for (size_t i = 0; i < m_surfaces.size() && !merged; ++i)
            {
                Surface& a = m_surfaces[i];
                if (a.hwnd || a.icon >= 0)
                {
                    continue;
                }
                for (size_t j = i + 1; j < m_surfaces.size(); ++j)
                {
                    const Surface& b = m_surfaces[j];
                    if (!b.hwnd && b.icon < 0 && std::fabs(a.y - b.y) < 0.5f &&
                        a.x1 >= b.x0 - 1.0f && b.x1 >= a.x0 - 1.0f)
                    {
                        a.x0 = std::min(a.x0, b.x0);
                        a.x1 = std::max(a.x1, b.x1);
                        m_surfaces.erase(m_surfaces.begin() + static_cast<std::ptrdiff_t>(j));
                        merged = true;
                        break;
                    }
                }
            }
        }

        // Extra ledges (desktop icon tops), hidden wherever a window covers them.
        if (extra)
        {
            for (const Surface& e : *extra)
            {
                addLedge(e.hwnd, e.y, e.x0, e.x1, m_windows.size(), true, e.icon);
            }
        }
    }

    const WinRect* World::Find(HWND hwnd) const
    {
        for (const WinRect& w : m_windows)
        {
            if (w.hwnd == hwnd)
            {
                return &w;
            }
        }
        return nullptr;
    }

    int World::ZIndex(HWND hwnd) const
    {
        if (hwnd)
        {
            for (size_t i = 0; i < m_windows.size(); ++i)
            {
                if (m_windows[i].hwnd == hwnd)
                {
                    return static_cast<int>(i);
                }
            }
        }
        return INT_MAX;
    }

    const Surface* World::SurfaceAt(HWND hwnd, float y, float x) const
    {
        for (const Surface& s : m_surfaces)
        {
            if (s.hwnd == hwnd && std::fabs(s.y - y) < 1.0f && x >= s.x0 - 0.5f && x <= s.x1 + 0.5f)
            {
                return &s;
            }
        }
        return nullptr;
    }

    const Surface* World::HighestBelow(float x, float y) const
    {
        const Surface* best = nullptr;
        for (const Surface& s : m_surfaces)
        {
            if (s.y > y && x >= s.x0 && x <= s.x1 && (!best || s.y < best->y))
            {
                best = &s;
            }
        }
        return best;
    }

    const Surface* World::Crossing(float x, float y0, float y1) const
    {
        const Surface* best = nullptr;
        for (const Surface& s : m_surfaces)
        {
            if (s.y >= y0 - 0.5f && s.y <= y1 && x >= s.x0 && x <= s.x1 && (!best || s.y < best->y))
            {
                best = &s;
            }
        }
        return best;
    }

    const WinRect* World::WallAt(float x, float y, int aboveZ) const
    {
        const size_t limit = std::min(static_cast<size_t>(aboveZ), m_windows.size());
        for (size_t j = 0; j < limit; ++j)
        {
            if (Contains(m_windows[j].r, x, y))
            {
                return &m_windows[j];
            }
        }
        return nullptr;
    }

    // ------------------------------------------------------------------
    // Team: state changes
    // ------------------------------------------------------------------

    Team::Team(Overlay& overlay, int count)
        : m_overlay(overlay)
    {
        m_scale = overlay.DpiScale();
        m_brush = MakeBrush(overlay.Dc(), D2D1::ColorF(D2D1::ColorF::Black));

        // Sound (runs silently if there's no audio device).
        m_audio.Init();
        m_clanks = LoadSoundVariants(L"grapple_clank");
        if (m_clanks.empty())
        {
            // No recordings: fall back to the generated clank.
            const float clankPitch[3] = { 480.0f, 560.0f, 650.0f };
            for (unsigned i = 0; i < 3; ++i)
            {
                m_clanks.push_back(MakeClank(clankPitch[i], 0.4f, 4321u + i * 19u));
            }
        }
        ThrowIfFailed(overlay.Factory()->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                D2D1_LINE_JOIN_ROUND),
            nullptr, 0, &m_round), "CreateStrokeStyle");

        // Lettering for the police van.
        if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf()))))
        {
            m_dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, 17.0f * m_scale, L"", &m_vanFont);
            if (m_vanFont)
            {
                m_vanFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                m_vanFont->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }

        m_world.Refresh(overlay.Hwnd(), overlay.Origin(), m_scale);
        UpdateTrayMenu();
        m_agents.resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            // The team drops in one after another.
            m_spawnDelay.push_back(0.5f + i * 0.7f);
        }
    }

    void Team::Spawn(Agent& a)
    {
        const auto& monitors = m_world.Monitors();
        if (monitors.empty())
        {
            return;
        }
        const D2D1_RECT_F& mon = monitors[static_cast<size_t>(Random().Int(0, static_cast<int>(monitors.size()) - 1))];
        const float margin = 60.0f * m_scale;
        if (a.task >= 0 && a.task < static_cast<int>(m_tasks.size()))
        {
            m_tasks[static_cast<size_t>(a.task)].agent = -1; // someone else will plant it
        }
        const bool bad = a.bad;
        a = Agent{};
        a.x = Random().Uniform(mon.left + margin, std::max(mon.left + margin + 1.0f, mon.right - margin));
        a.y = mon.top;
        a.face = Random().Sign();
        a.speed = Random().Uniform(55.0f, 85.0f) * m_scale;
        a.tint = Random().Uniform(-0.03f, 0.05f);
        a.state = Agent::State::Rappel;
        a.hasRope = true;
        a.ropeOnWall = false; // Dropping in from above (from the "helicopter").
        a.anchorHwnd = nullptr;
        a.anchorX = a.x;
        a.anchorY = mon.top;
        a.cooldown = 2.0f;
        if (bad)
        {
            // The bad guy: 20% better than the best of the team, and he drops
            // in well away from them.
            a.bad = true;
            a.perf = 1.2f;
            a.speed = 85.0f * 1.2f * m_scale;
            a.tint = 0.0f;
            a.x = BadGuySpawnX(mon);
            a.anchorX = a.x;
        }
    }

    void Team::SetStanding(Agent& a, const Surface& s, float x)
    {
        a.seeking = false;
        a.seekIcon = -1;
        a.jumping = false;
        if (s.icon >= 0 && m_show)
        {
            m_icons.Bump(s.icon); // the (drawn) icon wobbles under the landing
        }
        a.hwnd = s.hwnd;
        a.x = Clamp(x, s.x0, s.x1);
        a.y = s.y;
        if (s.hwnd)
        {
            const WinRect* w = m_world.Find(s.hwnd);
            a.relX = w ? a.x - w->r.left : 0.0f;
        }
        else
        {
            a.floorY = s.y;
        }
        a.hasRope = false;
        a.vx = a.vy = 0.0f;
        a.state = Agent::State::Walk;
        a.stateTime = 0.0f;
    }

    void Team::StartFall(Agent& a, float vx, float vy)
    {
        a.seeking = false;
        a.seekIcon = -1;
        a.jumping = false;
        a.state = Agent::State::Fall;
        a.stateTime = 0.0f;
        a.hasRope = false;
        a.hwnd = nullptr;
        a.vx = vx;
        a.vy = vy;
    }

    void Team::SetAnchor(Agent& a, HWND hwnd, float ax, float ay)
    {
        a.anchorHwnd = hwnd;
        a.anchorX = ax;
        a.anchorY = ay;
        if (const WinRect* w = hwnd ? m_world.Find(hwnd) : nullptr)
        {
            a.anchorRelX = ax - w->r.left;
            a.anchorRelY = ay - w->r.top;
        }
        else
        {
            a.anchorHwnd = nullptr;
        }
        a.hasRope = true;
        a.ropeOnWall = true;
    }

    bool Team::ResolveAnchor(Agent& a)
    {
        if (!a.anchorHwnd)
        {
            return true; // Absolute anchor.
        }
        const WinRect* w = m_world.Find(a.anchorHwnd);
        if (!w)
        {
            return false;
        }
        a.anchorX = w->r.left + a.anchorRelX;
        a.anchorY = w->r.top + a.anchorRelY;
        return true;
    }

    void Team::StartRappel(Agent& a, HWND hwnd, float anchorX, float anchorY, float faceToWall)
    {
        a.seeking = false;
        SetAnchor(a, hwnd, anchorX, anchorY);
        a.state = Agent::State::Rappel;
        a.stateTime = 0.0f;
        a.face = faceToWall;
        a.hwnd = nullptr;
        a.push = 0.0f;
        a.phase = 0.0f;
        a.x = anchorX - a.face * 2.0f * m_scale;
    }

    void Team::StartClimb(Agent& a, HWND hwnd, float cornerX, float cornerY, float faceToWall)
    {
        a.seeking = false;
        a.seekIcon = -1;
        SetAnchor(a, hwnd, cornerX, cornerY);
        a.state = Agent::State::Throw;
        a.stateTime = 0.0f;
        a.face = faceToWall;
        a.stepX = faceToWall * 9.0f * m_scale;
        a.x = cornerX - a.face * 4.0f * m_scale;
        a.phase = 0.0f;
        a.throwPhase = 0; // Start by swinging the hook.
        a.throwT = 0.0f;
        a.throwMisses = 0;
        a.ropeLen = 0.0f;
        // Start the hook and rope at the hand. Without this, the first frame of
        // a throw drew the rope to wherever the last hook was (or 0,0): the
        // diagonal line flashing across the screen.
        const D2D1_POINT_2F hand = NearHand(a);
        a.hookX = hand.x;
        a.hookY = hand.y;
        a.hookVX = a.hookVY = 0.0f;
        for (int i = 0; i < Agent::kRopePoints; ++i)
        {
            a.rope[i] = hand;
            a.ropePrev[i] = hand;
        }
    }

    void Team::AtLedgeEnd(Agent& a, const Surface& s, float dir)
    {
        const float sc = m_scale;
        const float xEdge = dir > 0 ? s.x1 : s.x0;
        const bool realEdge = dir > 0 ? s.rightEdge : s.leftEdge;
        const float xOut = xEdge + dir * 10.0f * sc;

        if (a.bad && a.running && FleeJump(a, s))
        {
            return; // on the run: leap to whatever gets him furthest from the team
        }
        if (!a.running && Random().Chance(0.1f))
        {
            a.face = -dir;
            return;
        }

        // On a desktop icon: usually leap to another icon.
        const bool playing = m_mission == Mission::Playing;
        if (s.icon >= 0 && Random().Chance(playing ? 0.9f : 0.7f) && TryJump(a, s.icon, dir, 170.0f * sc))
        {
            return;
        }
        if (playing && s.icon >= 0)
        {
            // Mostly don't step off onto the floor; turn round instead.
            const Surface* below = m_world.HighestBelow(xOut, a.y + 2.0f * sc);
            if ((!below || below->icon < 0) && Random().Chance(0.8f))
            {
                a.face = -dir;
                return;
            }
        }

        // The end of the floor at the edge of a monitor: is there another
        // monitor's floor just beyond (lower, higher, or across a small gap)?
        if (!s.hwnd && s.icon < 0)
        {
            const Surface* next = nullptr;
            float gap = 1e9f;
            for (const Surface& f : m_world.Surfaces())
            {
                if (&f == &s || f.hwnd || f.icon >= 0)
                {
                    continue;
                }
                const float g = dir > 0 ? f.x0 - xEdge : xEdge - f.x1;
                if (g >= -2.0f && g <= 60.0f * sc && g < gap)
                {
                    gap = g;
                    next = &f;
                }
            }
            if (next)
            {
                const float dy = next->y - a.y;
                const float landX = xEdge + dir * std::max(30.0f * sc, gap + 25.0f * sc);
                if (dy > 0.0f)
                {
                    // The next screen's floor is lower: hop, jump or rappel down to it.
                    if (dy < 40.0f * sc && gap < 4.0f)
                    {
                        a.x = xOut;
                        StartFall(a, dir * 70.0f * sc, -120.0f * sc);
                    }
                    else if (gap < 4.0f && Random().Chance(0.5f))
                    {
                        StartRappel(a, nullptr, xEdge, a.y, -dir);
                    }
                    else
                    {
                        LeapTo(a, landX, next->y);
                    }
                }
                else if (-dy <= 160.0f * sc * a.perf)
                {
                    LeapTo(a, landX, next->y); // a step up: jump it
                }
                else if (gap < 4.0f)
                {
                    StartClimb(a, nullptr, xEdge, next->y, dir); // a tall step: hook up the side of the screen
                }
                else
                {
                    a.face = -dir;
                }
                return;
            }
        }

        if (!realEdge)
        {
            // The ledge ends because another window is in the way: a wall.
            const WinRect* wall = m_world.WallAt(xOut, a.y - 4.0f * sc, m_world.ZIndex(a.hwnd));
            if (wall && a.cooldown <= 0.0f)
            {
                const float cornerX = dir > 0 ? wall->r.left : wall->r.right;
                const float top = wall->r.top;
                if (top < a.y - 30.0f * sc &&
                    m_world.SurfaceAt(wall->hwnd, top, cornerX + dir * 9.0f * sc) &&
                    Random().Chance(0.75f))
                {
                    StartClimb(a, wall->hwnd, cornerX, top, dir);
                    return;
                }
            }
            a.face = -dir;
            return;
        }

        // A real corner of the window: sometimes leap off it onto a desktop icon.
        if (s.hwnd && Random().Chance(0.3f) && PlayHop(a, s))
        {
            return;
        }

        // There's a drop.
        const Surface* below = m_world.HighestBelow(xOut, a.y + 2.0f * sc);
        if (!below)
        {
            a.face = -dir;
            return;
        }
        const float drop = below->y - a.y;
        if (drop < 40.0f * sc)
        {
            a.x = xOut;
            StartFall(a, dir * 70.0f * sc, -120.0f * sc); // Just hop down.
            return;
        }
        if (Random().Chance(0.85f))
        {
            StartRappel(a, s.hwnd, xEdge, a.y, -dir);
            return;
        }
        a.face = -dir;
    }

    bool Team::TryClimbFromBelow(Agent& a, float prevX)
    {
        if (prevX == a.x)
        {
            return false;
        }
        const float sc = m_scale;
        for (const Surface& s : m_world.Surfaces())
        {
            // Any window whose top is above us, however high and whether or not it reaches the floor.
            if (!s.hwnd || s.hwnd == a.hwnd || s.y > a.y - 60.0f * sc)
            {
                continue;
            }
            for (int side = 0; side < 2; ++side)
            {
                const bool left = side == 0;
                if (!(left ? s.leftEdge : s.rightEdge))
                {
                    continue;
                }
                const float cx = left ? s.x0 : s.x1;
                const float hang = left ? cx - 5.0f * sc : cx + 5.0f * sc;
                if ((prevX - hang) * (a.x - hang) <= 0.0f)
                {
                    if (Random().Chance(0.6f))
                    {
                        a.x = hang;
                        StartClimb(a, s.hwnd, cx, s.y, left ? 1.0f : -1.0f);
                        return true;
                    }
                    a.cooldown = 1.0f; // Passed on this one; don't re-roll straight away.
                    return false;
                }
            }
        }
        return false;
    }

    bool Team::PickClimbTarget(Agent& a, const Surface& standing)
    {
        // Look for a window corner above us that we can walk to along this
        // ledge, then head for it and hook onto it. The window doesn't have to
        // reach down to our level: the hook goes up to its top corner.
        const float sc = m_scale;
        const Surface* best = nullptr;
        bool bestLeft = true;
        float bestDist = 1e9f;
        for (const Surface& s : m_world.Surfaces())
        {
            if (!s.hwnd || s.hwnd == a.hwnd || s.y > a.y - 60.0f * sc)
            {
                continue;
            }
            for (int side = 0; side < 2; ++side)
            {
                const bool left = side == 0;
                if (!(left ? s.leftEdge : s.rightEdge))
                {
                    continue;
                }
                const float cx = left ? s.x0 : s.x1;
                const float hang = left ? cx - 5.0f * sc : cx + 5.0f * sc;
                if (hang < standing.x0 + 2.0f || hang > standing.x1 - 2.0f)
                {
                    continue; // Can't get there from this ledge.
                }
                // Prefer close corners, with a little randomness.
                const float dist = std::fabs(hang - a.x) * Random().Uniform(0.6f, 1.4f);
                if (dist < bestDist)
                {
                    bestDist = dist;
                    best = &s;
                    bestLeft = left;
                }
            }
        }
        if (!best)
        {
            return false;
        }
        a.seeking = true;
        a.seekHwnd = best->hwnd;
        a.seekLeft = bestLeft;
        a.seekTime = 0.0f;
        const float cx = bestLeft ? best->x0 : best->x1;
        const float hang = bestLeft ? cx - 5.0f * sc : cx + 5.0f * sc;
        a.face = hang >= a.x ? 1.0f : -1.0f;
        return true;
    }

    bool Team::UpdateSeek(Agent& a, float prevX, const Surface& standing)
    {
        if (!a.seeking)
        {
            return false;
        }
        const float sc = m_scale;
        const WinRect* w = m_world.Find(a.seekHwnd);
        if (!w || a.seekTime > 25.0f)
        {
            a.seeking = false;
            return false;
        }
        // Re-check every frame: the target window may have moved or been covered.
        const float cx = a.seekLeft ? w->r.left : w->r.right;
        const float top = w->r.top;
        const float inward = a.seekLeft ? 2.0f * sc : -2.0f * sc;
        const Surface* ledge = m_world.SurfaceAt(a.seekHwnd, top, cx + inward);
        const float hang = a.seekLeft ? cx - 5.0f * sc : cx + 5.0f * sc;
        if (!ledge || !(a.seekLeft ? ledge->leftEdge : ledge->rightEdge) ||
            top > a.y - 40.0f * sc || hang < standing.x0 || hang > standing.x1)
        {
            a.seeking = false;
            return false;
        }
        if ((prevX - hang) * (a.x - hang) <= 0.0f || std::fabs(a.x - hang) < 1.0f)
        {
            a.seeking = false;
            a.x = hang;
            StartClimb(a, a.seekHwnd, cx, top, a.seekLeft ? 1.0f : -1.0f);
            return true;
        }
        a.face = hang > a.x ? 1.0f : -1.0f;
        return false;
    }

    // ------------------------------------------------------------------
    // Team: grappling hook throw
    // ------------------------------------------------------------------

    namespace
    {
        constexpr float kHookGravity = 1100.0f; // px/s^2 at 100% scaling
        constexpr float kWindUpTime = 0.45f;
        constexpr float kPullTime = 0.4f;

        float Dist(D2D1_POINT_2F a, D2D1_POINT_2F b)
        {
            const float dx = b.x - a.x, dy = b.y - a.y;
            return std::sqrt(dx * dx + dy * dy);
        }

        float Smooth(float t) { t = Clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
    }

    void Team::LaunchHook(Agent& a)
    {
        // Ballistic throw: pick a landing spot on top of the window just past
        // the corner, a peak somewhat above the corner (an overthrow), and
        // solve for the launch velocity that gets there under gravity.
        const float sc = m_scale;
        const float g = kHookGravity * sc;
        const D2D1_POINT_2F hand = NearHand(a);

        const bool miss = a.throwMisses < 2 && Random().Chance(0.15f);
        a.hookLandDX = miss
            ? -a.face * Random().Uniform(15.0f, 35.0f) * sc  // falls short, outside the corner
            : a.face * Random().Uniform(15.0f, 45.0f) * sc;  // lands on top, past the corner
        const float targetX = a.anchorX + a.hookLandDX;
        const float targetY = a.anchorY;
        const float apexY = std::min(hand.y, targetY) - Random().Uniform(25.0f, 65.0f) * sc;

        const float vy0 = -std::sqrt(2.0f * g * std::max(1.0f, hand.y - apexY));
        const float tUp = -vy0 / g;
        const float tDown = std::sqrt(2.0f * std::max(1.0f, targetY - apexY) / g);

        a.hookX = hand.x;
        a.hookY = hand.y;
        a.hookVX = (targetX - hand.x) / (tUp + tDown);
        a.hookVY = vy0;
        a.ropeLen = 0.0f;
        for (int i = 0; i < Agent::kRopePoints; ++i)
        {
            a.rope[i] = hand;
            a.ropePrev[i] = hand;
        }
        a.throwPhase = 1;
        a.throwT = 0.0f;
    }

    void Team::StepRope(Agent& a, D2D1_POINT_2F hand, float dt)
    {
        // Verlet rope pinned at the hand and the hook. It only resists being
        // stretched, so slack rope sags, trails behind the hook and loops over
        // when the hook comes back down after the peak.
        constexpr int n = Agent::kRopePoints;
        const float g = kHookGravity * m_scale;
        a.rope[0] = hand;
        a.rope[n - 1] = D2D1::Point2F(a.hookX, a.hookY);
        for (int i = 1; i < n - 1; ++i)
        {
            const D2D1_POINT_2F cur = a.rope[i];
            const float vx = (cur.x - a.ropePrev[i].x) * 0.985f;
            const float vy = (cur.y - a.ropePrev[i].y) * 0.985f;
            a.ropePrev[i] = cur;
            a.rope[i] = D2D1::Point2F(cur.x + vx, cur.y + vy + g * dt * dt);
        }
        const float seg = a.ropeLen / (n - 1);
        for (int iter = 0; iter < 12; ++iter)
        {
            for (int i = 0; i < n - 1; ++i)
            {
                D2D1_POINT_2F& p = a.rope[i];
                D2D1_POINT_2F& q = a.rope[i + 1];
                const float dx = q.x - p.x, dy = q.y - p.y;
                const float len = std::sqrt(dx * dx + dy * dy);
                if (len <= seg || len < 1e-4f)
                {
                    continue;
                }
                const float excess = (len - seg) / len;
                const bool pinP = i == 0;
                const bool pinQ = i + 1 == n - 1;
                const float wp = pinP ? 0.0f : (pinQ ? 1.0f : 0.5f);
                const float wq = pinQ ? 0.0f : (pinP ? 1.0f : 0.5f);
                p.x += dx * excess * wp; p.y += dy * excess * wp;
                q.x -= dx * excess * wq; q.y -= dy * excess * wq;
            }
        }
    }

    void Team::PlayClank(float impactSpeed)
    {
        // Louder for harder hits; each one a slightly different pitch.
        const float speed = impactSpeed / m_scale;
        const float volume = Clamp(speed / 900.0f, 0.08f, 0.7f);
        m_audio.Play(PickSound(m_clanks), volume, Random().Uniform(0.9f, 1.12f));
    }

    void Team::UpdateThrow(Agent& a, float dt)
    {
        const float sc = m_scale;
        const float g = kHookGravity * sc;
        a.throwT += dt;
        const D2D1_POINT_2F hand = NearHand(a);

        switch (a.throwPhase)
        {
        case 0: // Wind-up: swing the hook in a circle beside the hand.
        {
            const float ang = a.throwT * 16.0f;
            const float r = 10.0f * sc;
            a.hookX = hand.x + a.face * std::cos(ang) * r;
            a.hookY = hand.y + std::sin(ang) * r;
            if (a.throwT >= kWindUpTime / a.perf)
            {
                LaunchHook(a);
            }
            break;
        }

        case 1: // In flight.
        {
            a.hookVY += g * dt;
            a.hookX += a.hookVX * dt;
            a.hookY += a.hookVY * dt;
            a.ropeLen = std::max(a.ropeLen, Dist(hand, D2D1::Point2F(a.hookX, a.hookY)) * 1.15f);
            StepRope(a, hand, dt);

            const bool pastCorner = a.face * (a.hookX - a.anchorX) >= -1.0f;
            if (a.hookVY > 0.0f && a.hookY >= a.anchorY && pastCorner)
            {
                // Hit the top of the window: clank, and bounce.
                a.hookY = a.anchorY;
                a.hookBounces = 0;
                a.throwPhase = 4;
                a.throwT = 0.0f;
                const float impact = a.hookVY;
                a.hookVY = -impact * Random().Uniform(0.3f, 0.42f);
                a.hookVX *= 0.5f;
                PlayClank(impact);
            }
            else if (a.hookVY > 0.0f && a.hookY > a.anchorY + 40.0f * sc)
            {
                // Missed: it's dropping past the corner. Reel it in and try again.
                ++a.throwMisses;
                a.throwPhase = 3;
                a.throwT = 0.0f;
            }
            break;
        }

        case 4: // Bouncing on the window top, a little lower each time.
        {
            a.hookVY += g * dt;
            a.hookX += a.hookVX * dt;
            a.hookY += a.hookVY * dt;
            // Don't bounce back off the corner.
            if (a.face * (a.hookX - a.anchorX) < 2.0f * sc)
            {
                a.hookX = a.anchorX + a.face * 2.0f * sc;
                a.hookVX = 0.0f;
            }
            a.ropeLen = std::max(a.ropeLen, Dist(hand, D2D1::Point2F(a.hookX, a.hookY)) * 1.05f);
            StepRope(a, hand, dt);
            if (a.hookVY > 0.0f && a.hookY >= a.anchorY)
            {
                a.hookY = a.anchorY;
                const float impact = a.hookVY;
                ++a.hookBounces;
                if (impact > 90.0f * sc && a.hookBounces < 4)
                {
                    a.hookVY = -impact * Random().Uniform(0.3f, 0.42f);
                    a.hookVX *= 0.5f;
                    PlayClank(impact);
                }
                else
                {
                    // Come to rest; now pull it taut.
                    if (impact > 30.0f * sc)
                    {
                        PlayClank(impact);
                    }
                    a.hookVX = a.hookVY = 0.0f;
                    a.hookCatchX = a.hookX - a.anchorX;
                    a.throwPhase = 2;
                    a.throwT = 0.0f;
                }
            }
            break;
        }

        case 2: // Pull the rope taut: the hook drags back and bites on the corner.
        {
            const float t = Smooth(a.throwT * a.perf / kPullTime);
            a.hookX = a.anchorX + Lerp(a.hookCatchX, a.face * 2.0f * sc, t);
            a.hookY = a.anchorY;
            const float straight = Dist(hand, D2D1::Point2F(a.anchorX, a.anchorY)) +
                std::fabs(a.hookX - a.anchorX);
            a.ropeLen = std::max(straight, Lerp(a.ropeLen, straight, std::min(1.0f, dt * 10.0f)));
            StepRope(a, hand, dt);
            if (a.throwT >= kPullTime / a.perf)
            {
                a.state = Agent::State::Climb;
                a.stateTime = 0.0f;
                a.hwnd = nullptr;
            }
            break;
        }

        case 3: // Reel in a missed throw.
        {
            const float dx = hand.x - a.hookX;
            const float dy = hand.y - a.hookY;
            const float d = std::sqrt(dx * dx + dy * dy);
            const float step = 650.0f * sc * dt;
            if (d <= step + 4.0f * sc)
            {
                a.throwPhase = 0;
                a.throwT = 0.0f;
                a.ropeLen = 0.0f;
                break;
            }
            a.hookX += dx / d * step;
            a.hookY += dy / d * step;
            a.ropeLen = std::max(d * 1.05f, a.ropeLen - step);
            StepRope(a, hand, dt);
            break;
        }
        }
    }

    // ------------------------------------------------------------------
    // Team: per-frame update
    // ------------------------------------------------------------------

    void Team::UpdateStanding(Agent& a, float dt)
    {
        const Surface* s = nullptr;
        if (a.hwnd)
        {
            const WinRect* w = m_world.Find(a.hwnd);
            if (!w)
            {
                StartFall(a, 0.0f, 0.0f); // Window closed or minimised.
                return;
            }
            a.x = w->r.left + a.relX; // Ride along when the window moves.
            a.y = w->r.top;
            s = m_world.SurfaceAt(a.hwnd, a.y, a.x);
        }
        else
        {
            a.y = a.floorY;
            s = m_world.SurfaceAt(nullptr, a.y, a.x);
        }
        if (!s)
        {
            // Something covered our ledge or it slid out from under us.
            StartFall(a, a.state == Agent::State::Walk ? a.face * a.speed * 0.5f : 0.0f, 0.0f);
            return;
        }

        switch (a.state)
        {
        case Agent::State::Land:
            if (a.stateTime > 0.25f)
            {
                a.state = Agent::State::Walk;
                a.stateTime = 0.0f;
            }
            break;

        case Agent::State::Aim:
            if (a.stateTime > a.duration)
            {
                a.state = Agent::State::Walk;
                a.stateTime = 0.0f;
                if (Random().Chance(0.5f))
                {
                    a.face = -a.face;
                }
            }
            break;

        case Agent::State::Walk:
        {
            const float prevX = a.x;
            const float speed = a.speed * (a.running ? 1.7f : 1.0f); // sprinting in a chase
            a.x += a.face * speed * dt;
            a.phase += dt * speed / (9.0f * m_scale);
            const float faceBefore = a.face;
            if (a.face > 0 && a.x >= s->x1)
            {
                a.x = s->x1;
                AtLedgeEnd(a, *s, 1.0f);
                if (a.running && a.face != faceBefore)
                {
                    a.chaseHold = 1.2f; // dead end: let them turn round before steering again
                }
            }
            else if (a.face < 0 && a.x <= s->x0)
            {
                a.x = s->x0;
                AtLedgeEnd(a, *s, -1.0f);
                if (a.running && a.face != faceBefore)
                {
                    a.chaseHold = 1.2f;
                }
            }
            else if (a.running)
            {
                // Chasing or fleeing: no dawdling, but take a window corner on the way.
                if (a.cooldown <= 0.0f)
                {
                    TryClimbFromBelow(a, prevX);
                }
            }
            else if (UpdateIconSeek(a, prevX, *s))
            {
                // Reached the icon and started throwing the hook up to it.
            }
            else if (UpdateSeek(a, prevX, *s))
            {
                // Reached the corner we were heading for and started climbing.
            }
            else if (a.seeking)
            {
                // Still on the way to a corner: no distractions.
            }
            else if (a.seekIcon >= 0)
            {
                // Still on the way to an icon.
            }
            else if (a.cooldown <= 0.0f && TryClimbFromBelow(a, prevX))
            {
                // Started climbing.
            }
            else if (a.cooldown <= 0.0f && Random().Chance(0.3f * dt) && PickClimbTarget(a, *s))
            {
                // Picked a window above to climb; heading for its corner.
            }
            else if (s->icon >= 0 && a.cooldown <= 0.0f && Random().Chance(0.45f * dt) && PlayHop(a, *s))
            {
                // On an icon: hopped (or started climbing) to another icon or a window.
            }
            else if (a.hwnd && a.cooldown <= 0.0f && Random().Chance(0.08f * dt) && PlayHop(a, *s))
            {
                // On a window: jumped down (or across) onto a desktop icon.
            }
            else if (!a.hwnd && s->icon < 0 && !m_show && a.cooldown <= 0.0f && Random().Chance(0.5f * dt) &&
                HeadForIcon(a, *s))
            {
                // On the floor with desktop icons showing: jumped up, or heading for one to climb.
            }
            else if (Random().Chance(0.1f * dt))
            {
                a.state = Agent::State::Aim; // Take a knee and cover the area.
                a.stateTime = 0.0f;
                a.duration = Random().Uniform(1.2f, 3.0f);
            }
            else if (Random().Chance(0.04f * dt))
            {
                a.face = -a.face;
            }
            break;
        }

        default:
            break;
        }

        // Remember where we are relative to the window we're standing on.
        const bool standing = a.state == Agent::State::Walk || a.state == Agent::State::Aim ||
            a.state == Agent::State::Land || a.state == Agent::State::Throw;
        if (standing && a.hwnd)
        {
            if (const WinRect* w = m_world.Find(a.hwnd))
            {
                a.relX = a.x - w->r.left;
            }
        }
    }

    void Team::UpdateAgent(Agent& a, float dt)
    {
        const float sc = m_scale;
        a.stateTime += dt;
        a.cooldown -= dt;
        a.seekTime += dt;

        switch (a.state)
        {
        case Agent::State::Walk:
        case Agent::State::Aim:
        case Agent::State::Land:
            UpdateStanding(a, dt);
            break;

        case Agent::State::Throw:
            if (!ResolveAnchor(a))
            {
                // Target window vanished mid-throw: drop back onto whatever is underfoot.
                StartFall(a, 0.0f, 0.0f);
                break;
            }
            a.x = a.anchorX - a.face * 4.0f * sc;
            UpdateThrow(a, dt);
            break;

        case Agent::State::Climb:
        {
            if (!ResolveAnchor(a))
            {
                StartFall(a, 0.0f, 0.0f);
                break;
            }
            a.x = a.anchorX - a.face * 4.0f * sc;
            // Long ropes are climbed faster so a tall climb doesn't take forever.
            a.y -= std::min(260.0f * sc, 75.0f * sc + 0.25f * (a.y - a.anchorY)) * a.perf * dt;
            a.phase += dt * 7.0f;
            if (a.y <= a.anchorY)
            {
                const float tx = a.anchorX + a.stepX;
                const Surface* s = m_world.SurfaceAt(a.anchorHwnd, a.anchorY, tx);
                if (s)
                {
                    SetStanding(a, *s, tx);
                    a.state = Agent::State::Land;
                    a.cooldown = 3.0f;
                }
                else
                {
                    StartFall(a, 0.0f, 0.0f);
                }
            }
            break;
        }

        case Agent::State::Rappel:
        {
            if (!ResolveAnchor(a))
            {
                StartFall(a, 0.0f, 0.0f);
                break;
            }
            const float prevY = a.y;
            if (a.ropeOnWall)
            {
                // Classic bounding descent: kick off the wall, swing back in.
                a.phase += dt * 4.0f;
                const float kick = std::fabs(std::sin(a.phase));
                a.push = 16.0f * sc * kick;
                a.x = a.anchorX - a.face * (2.0f * sc + a.push);
                a.y += (90.0f + 160.0f * kick) * sc * a.perf * dt;
            }
            else
            {
                a.phase += dt * 3.0f;
                a.x = a.anchorX;
                a.y += 200.0f * sc * a.perf * dt;
            }
            if (const Surface* land = m_world.Crossing(a.x, prevY, a.y))
            {
                const float wallSide = a.ropeOnWall ? -a.face : a.face;
                SetStanding(a, *land, a.x);
                a.state = Agent::State::Land;
                a.face = wallSide; // Walk away from the wall.
                a.cooldown = 2.0f;
            }
            else if (a.y > m_world.Bottom() + 50.0f)
            {
                Spawn(a);
            }
            break;
        }

        case Agent::State::Extract:
        {
            // Winched up out of the top of the screen.
            a.y -= 650.0f * sc * dt;
            a.phase += dt * 3.0f;
            if (a.iconTarget >= 0)
            {
                if (a.y < a.anchorY - 50.0f * sc)
                {
                    // Out of sight: move over the icon and fast-rope onto it.
                    const Surface* s = IconSurface(a.iconTarget);
                    if (!s)
                    {
                        a.iconTarget = -1;
                        Spawn(a);
                        break;
                    }
                    a.face = Random().Sign();
                    a.x = Random().Uniform(s->x0 + 0.3f * (s->x1 - s->x0), s->x1 - 0.3f * (s->x1 - s->x0));
                    a.anchorX = a.x;
                    a.anchorY = MonitorTopAt(a.x) - 10.0f * sc;
                    a.y = a.anchorY - 50.0f * sc;
                    a.targetY = s->y;
                    a.state = Agent::State::Insert;
                    a.stateTime = 0.0f;
                }
                break;
            }
            if (a.task < 0 || a.task >= static_cast<int>(m_tasks.size()))
            {
                StartFall(a, 0.0f, 0.0f);
                break;
            }
            if (a.y < a.anchorY - 50.0f * sc)
            {
                // Out of sight: reposition over the charge point and drop in.
                const PlantTask& t = m_tasks[static_cast<size_t>(a.task)];
                a.face = Random().Sign();
                a.x = t.pt.x - a.face * 8.0f * sc; // hands reach forward to the spot
                a.anchorX = a.x;
                a.anchorY = MonitorTopAt(a.x) - 10.0f * sc;
                a.y = a.anchorY - 50.0f * sc;
                a.targetY = t.pt.y + 24.0f * sc;   // feet below, hands at the charge
                a.planted = false;
                a.state = Agent::State::Insert;
                a.stateTime = 0.0f;
            }
            break;
        }

        case Agent::State::Insert:
            // Fast-rope straight down the front of the window.
            a.y += 520.0f * sc * dt;
            a.phase += dt * 3.0f;
            if (a.iconTarget >= 0)
            {
                if (a.y >= a.targetY)
                {
                    const Surface* s = IconSurface(a.iconTarget);
                    a.iconTarget = -1;
                    if (s)
                    {
                        SetStanding(a, *s, a.x);
                        a.state = Agent::State::Land;
                        a.cooldown = 1.0f;
                    }
                    else
                    {
                        StartFall(a, 0.0f, 0.0f);
                    }
                }
                break;
            }
            if (a.y >= a.targetY)
            {
                a.y = a.targetY;
                a.state = Agent::State::Plant;
                a.stateTime = 0.0f;
            }
            break;

        case Agent::State::Plant:
            a.phase += dt * 10.0f;
            if (!a.planted && a.stateTime > 0.45f)
            {
                a.planted = true;
                if (a.task >= 0 && a.task < static_cast<int>(m_tasks.size()) && m_show)
                {
                    PlantTask& t = m_tasks[static_cast<size_t>(a.task)];
                    m_show->AddCharge(t.building, t.pt);
                    t.done = true;
                }
                a.task = -1;
            }
            if (a.stateTime > 0.75f)
            {
                // Job done: carry on down the rope to whatever is below.
                a.state = Agent::State::Rappel;
                a.stateTime = 0.0f;
            }
            break;

        case Agent::State::Hide:
        case Agent::State::Caught:
        case Agent::State::Escort:
        case Agent::State::Boarding:
            break; // the bad guy's own states: see Chase.cpp

        case Agent::State::Fall:
        {
            const float prevY = a.y;
            a.vy += 1500.0f * sc * dt;
            a.x += a.vx * dt;
            a.y += a.vy * dt;
            a.phase += dt * 8.0f;
            if (a.vy > 0.0f)
            {
                if (const Surface* land = m_world.Crossing(a.x, prevY, a.y))
                {
                    SetStanding(a, *land, a.x);
                    a.state = Agent::State::Land;
                    a.cooldown = 1.5f;
                    break;
                }
            }
            if (a.y > m_world.Bottom() + 100.0f)
            {
                Spawn(a);
            }
            break;
        }
        }
    }

    void Team::Update(float dt)
    {
        if (m_show)
        {
            UpdateMission(dt);
        }
        else
        {
            // The real desktop icons rarely move: re-read their positions now and then.
            m_iconTimer -= dt;
            if (m_iconTimer <= 0.0f)
            {
                m_liveIcons.Load(m_overlay.Dc(), m_overlay.Origin(), m_scale, false);
                m_iconTimer = 3.0f;
                // Report changes: how many icons were read, and how many of
                // them have a top edge the team can stand on (not under a window).
                const int count = static_cast<int>(m_liveIcons.Icons().size());
                int exposed = 0;
                for (const Surface& surface : m_world.Surfaces())
                {
                    exposed += surface.icon >= 0 ? 1 : 0;
                }
                const int key = count * 1000 + exposed;
                if (key != m_lastIconCount)
                {
                    m_lastIconCount = key;
                    wchar_t msg[128];
                    swprintf_s(msg, L"[Swat icons] normal mode: %d desktop icons, %d uncovered\n", count, exposed);
                    OutputDebugStringW(msg);
                }
            }
        }
        RefreshWorld();
        UpdateBadGuy(dt); // the chase game: bad guy, who's chasing whom, the police van
        for (size_t i = 0; i < m_agents.size(); ++i)
        {
            if (m_spawnDelay[i] > 0.0f)
            {
                m_spawnDelay[i] -= dt;
                if (m_spawnDelay[i] <= 0.0f)
                {
                    Spawn(m_agents[i]);
                }
                continue;
            }
            if (!m_agents[i].escorting) // the escort is moved along with the bad guy (Chase.cpp)
            {
                UpdateAgent(m_agents[i], dt);
            }
        }
    }

    // ------------------------------------------------------------------
    // Drawing
    // ------------------------------------------------------------------

    namespace
    {
        // Figure is about 36 units tall with its feet at (0,0); +x is the way
        // it faces, +y is down. Limb angles are measured from straight down,
        // positive swinging forward. Index 0 = far limb, 1 = near limb.
        struct Pose
        {
            float hipY = -16.0f;
            float lean = 0.0f;   // torso lean (radians, forward positive)
            float rot = 0.0f;    // whole-body rotation about the feet (degrees)
            float thigh[2] = { 0, 0 };
            float shin[2] = { 0, 0 };
            float upper[2] = { 0.3f, 0.3f };
            float fore[2] = { 0.3f, 0.3f };
            bool gun = true;
            float gunA = 0.35f;  // gun direction (radians below horizontal)
        };

        D2D1_POINT_2F Pt(float x, float y) { return D2D1::Point2F(x, y); }

        void Limb(D2D1_POINT_2F root, float a1, float a2, float l1, float l2, D2D1_POINT_2F& mid, D2D1_POINT_2F& end)
        {
            mid = Pt(root.x + std::sin(a1) * l1, root.y + std::cos(a1) * l1);
            end = Pt(mid.x + std::sin(a2) * l2, mid.y + std::cos(a2) * l2);
        }

        Pose PoseFor(const Agent& a, float scale)
        {
            Pose p;
            const float ph = a.phase;
            switch (a.state)
            {
            case Agent::State::Walk:
                p.thigh[0] = 0.65f * std::sin(ph);
                p.thigh[1] = -p.thigh[0];
                p.shin[0] = p.thigh[0] - 0.9f * (0.5f + 0.5f * std::cos(ph));
                p.shin[1] = p.thigh[1] - 0.9f * (0.5f + 0.5f * std::cos(ph + kPi));
                p.lean = 0.18f;
                p.hipY = -15.8f - 0.6f * std::fabs(std::sin(ph));
                p.upper[0] = 0.7f; p.fore[0] = 1.9f;
                p.upper[1] = 0.9f; p.fore[1] = 1.7f;
                p.gunA = 0.35f;
                if (a.running)
                {
                    // Sprinting: long strides, leaning in, arms pumping.
                    p.thigh[0] = 1.0f * std::sin(ph);
                    p.thigh[1] = -p.thigh[0];
                    p.shin[0] = p.thigh[0] - 1.3f * (0.5f + 0.5f * std::cos(ph));
                    p.shin[1] = p.thigh[1] - 1.3f * (0.5f + 0.5f * std::cos(ph + kPi));
                    p.lean = 0.38f;
                    p.hipY = -15.0f - 1.2f * std::fabs(std::sin(ph));
                    p.upper[0] = -0.9f * std::sin(ph); p.fore[0] = p.upper[0] + 1.6f;
                    p.upper[1] = 0.9f * std::sin(ph);  p.fore[1] = p.upper[1] + 1.6f;
                    p.gun = false;
                }
                break;

            case Agent::State::Hide:
                // Crouched low behind the icon.
                p.hipY = -8.0f;
                p.thigh[0] = 1.7f; p.shin[0] = -1.3f;
                p.thigh[1] = 1.5f; p.shin[1] = -1.4f;
                p.lean = 0.55f;
                p.upper[0] = 1.0f; p.fore[0] = 2.2f;
                p.upper[1] = 1.2f; p.fore[1] = 2.4f;
                p.gun = false;
                break;

            case Agent::State::Caught:
                // Hands up: it's a fair cop.
                p.thigh[0] = -0.12f; p.shin[0] = -0.12f;
                p.thigh[1] = 0.12f;  p.shin[1] = 0.12f;
                p.upper[0] = 2.6f; p.fore[0] = 3.2f + 0.1f * std::sin(ph * 2.0f);
                p.upper[1] = 2.7f; p.fore[1] = 3.3f + 0.1f * std::cos(ph * 2.0f);
                p.lean = -0.05f;
                p.gun = false;
                break;

            case Agent::State::Escort:
            case Agent::State::Boarding:
                // Hands cuffed behind the back.
                if (a.state == Agent::State::Boarding)
                {
                    p.thigh[0] = 0.45f * std::sin(ph);
                    p.thigh[1] = -p.thigh[0];
                    p.shin[0] = p.thigh[0] - 0.6f * (0.5f + 0.5f * std::cos(ph));
                    p.shin[1] = p.thigh[1] - 0.6f * (0.5f + 0.5f * std::cos(ph + kPi));
                }
                else
                {
                    p.thigh[0] = p.thigh[1] = 0.1f;
                    p.shin[0] = p.shin[1] = -0.05f;
                }
                p.upper[0] = -0.45f; p.fore[0] = 0.35f;
                p.upper[1] = -0.35f; p.fore[1] = 0.45f;
                p.lean = 0.12f;
                p.gun = false;
                break;

            case Agent::State::Aim:
                p.hipY = -10.0f;
                p.thigh[1] = 1.5f;  p.shin[1] = 0.0f;   // front knee up
                p.thigh[0] = 0.15f; p.shin[0] = -1.45f; // back knee down
                p.lean = 0.05f;
                p.upper[0] = 1.15f; p.fore[0] = 1.55f;
                p.upper[1] = 1.35f; p.fore[1] = 1.62f;
                p.gunA = 0.0f;
                break;

            case Agent::State::Land:
                p.hipY = -12.0f;
                p.thigh[1] = 0.9f; p.shin[1] = -0.3f;
                p.thigh[0] = 0.6f; p.shin[0] = -0.5f;
                p.lean = 0.4f;
                p.upper[0] = 0.8f; p.fore[0] = 1.4f;
                p.upper[1] = 0.8f; p.fore[1] = 1.4f;
                p.gunA = 0.5f;
                break;

            case Agent::State::Fall:
                if (a.jumping)
                {
                    // Tucked leap: knees up, arms forward.
                    p.hipY = -14.0f;
                    p.thigh[0] = 1.2f; p.shin[0] = -0.6f;
                    p.thigh[1] = 1.5f; p.shin[1] = -0.3f;
                    p.upper[0] = 1.6f; p.fore[0] = 2.0f;
                    p.upper[1] = 1.8f; p.fore[1] = 2.2f;
                    p.lean = 0.3f;
                    p.gun = false;
                    break;
                }
                p.thigh[0] = -0.5f; p.shin[0] = -0.9f;
                p.thigh[1] = 0.6f;  p.shin[1] = 0.1f;
                p.upper[0] = 2.6f + 0.3f * std::sin(ph); p.fore[0] = 2.8f;
                p.upper[1] = 2.3f + 0.3f * std::cos(ph); p.fore[1] = 2.5f;
                p.gun = false;
                p.rot = 10.0f * std::sin(ph * 0.5f);
                break;

            case Agent::State::Extract:
            case Agent::State::Insert:
                // Hanging straight on the rope, legs together.
                p.thigh[0] = p.thigh[1] = 0.2f;
                p.shin[0] = p.shin[1] = -0.1f;
                p.upper[1] = 3.0f; p.fore[1] = 3.1f;
                p.upper[0] = 2.9f; p.fore[0] = 3.05f;
                p.gun = false;
                break;

            case Agent::State::Plant:
                // One hand on the rope, the other pressing the charge on.
                p.thigh[0] = 0.4f; p.shin[0] = 0.0f;
                p.thigh[1] = 0.1f; p.shin[1] = -0.2f;
                p.upper[0] = 3.0f; p.fore[0] = 3.1f;
                p.upper[1] = 1.45f + 0.08f * std::sin(ph); p.fore[1] = 1.6f;
                p.gun = false;
                break;

            case Agent::State::Rappel:
                if (a.ropeOnWall)
                {
                    // Leaning back off the wall, feet planted on it.
                    const float bend = 1.0f - Clamp(a.push / (16.0f * scale), 0.0f, 1.0f);
                    p.rot = -55.0f;
                    p.thigh[0] = 0.35f + 0.6f * bend; p.shin[0] = 0.1f - 0.8f * bend;
                    p.thigh[1] = 0.15f + 0.6f * bend; p.shin[1] = -0.05f - 0.8f * bend;
                    p.upper[1] = 2.3f; p.fore[1] = 2.5f; // guide hand on the rope
                    p.upper[0] = 0.3f; p.fore[0] = 0.6f; // brake hand at the hip
                }
                else
                {
                    p.thigh[0] = p.thigh[1] = 0.3f;
                    p.shin[0] = p.shin[1] = -0.2f;
                    p.upper[1] = 3.0f; p.fore[1] = 3.1f;
                    p.upper[0] = 0.4f; p.fore[0] = 0.5f;
                }
                p.gun = false;
                break;

            case Agent::State::Throw:
            {
                p.thigh[0] = -0.15f; p.shin[0] = -0.15f;
                p.thigh[1] = 0.15f;  p.shin[1] = 0.1f;
                p.upper[0] = 0.6f; p.fore[0] = 1.6f;
                p.gun = false;
                switch (a.throwPhase)
                {
                case 0: // swinging the hook beside the head
                    p.upper[1] = 2.3f + 0.25f * std::sin(a.throwT * 16.0f);
                    p.fore[1] = p.upper[1] + 0.3f;
                    p.lean = -0.1f;
                    break;
                case 1: // release and follow-through
                {
                    const float t = Clamp(a.throwT / 0.3f, 0.0f, 1.0f);
                    p.upper[1] = Lerp(3.0f, 1.9f, t);
                    p.fore[1] = p.upper[1] + 0.1f;
                    p.lean = Lerp(0.15f, 0.05f, t);
                    break;
                }
                case 4: // watching it land, arm still out from the throw
                    p.upper[1] = 1.9f; p.fore[1] = 2.0f;
                    p.lean = 0.05f;
                    break;
                case 2: // both hands on the rope, leaning back to set the hook
                    p.upper[0] = 2.2f; p.fore[0] = 2.5f;
                    p.upper[1] = 2.4f; p.fore[1] = 2.6f;
                    p.lean = -0.2f;
                    p.thigh[1] = 0.45f; p.shin[1] = 0.1f;
                    break;
                default: // hand over hand, reeling in
                {
                    const float s = std::sin(a.throwT * 14.0f);
                    p.upper[0] = 1.4f + 0.4f * s; p.fore[0] = 1.7f;
                    p.upper[1] = 1.4f - 0.4f * s; p.fore[1] = 1.7f;
                    break;
                }
                }
                break;
            }

            case Agent::State::Climb:
            {
                const float s = std::sin(ph);
                p.lean = 0.1f;
                p.upper[0] = 2.8f + 0.25f * s; p.fore[0] = 3.0f;
                p.upper[1] = 2.8f - 0.25f * s; p.fore[1] = 3.0f;
                p.thigh[0] = 0.6f + 0.4f * s; p.shin[0] = -0.4f;
                p.thigh[1] = 0.6f - 0.4f * s; p.shin[1] = -0.4f;
                p.gun = false;
                break;
            }
            }
            if (a.bad)
            {
                p.gun = false; // the bad guy is unarmed
            }
            if (a.escorting)
            {
                // Escorting: far arm reaching forward, hand on his shoulder.
                p.upper[1] = 1.35f; p.fore[1] = 1.5f;
                p.gun = false;
            }
            return p;
        }
    }

    D2D1_POINT_2F Team::NearHand(const Agent& a) const
    {
        // Same skeleton maths as DrawAgent, for the near hand only.
        const Pose p = PoseFor(a, m_scale);
        const Matrix3x2F m = Matrix3x2F::Rotation(p.rot) * Matrix3x2F::Scale(a.face * m_scale, m_scale) * Matrix3x2F::Translation(a.x, a.y);
        const D2D1_POINT_2F hip = Pt(0.0f, p.hipY);
        const D2D1_POINT_2F shoulder = Pt(hip.x + std::sin(p.lean) * 12.0f, hip.y - std::cos(p.lean) * 12.0f);
        D2D1_POINT_2F elbow, hand;
        Limb(Pt(shoulder.x, shoulder.y + 1.0f), p.upper[1], p.fore[1], 6.0f, 6.0f, elbow, hand);
        return m.TransformPoint(hand);
    }

    void Team::DrawHook(ID2D1DeviceContext* dc, D2D1_POINT_2F eye, float angle)
    {
        // A three-pronged grapple: shaft from the rope eye, prongs curling back.
        const float sc = m_scale;
        const float ux = std::cos(angle), uy = std::sin(angle);
        const float vx = -uy, vy = ux;
        const D2D1_POINT_2F tip = Pt(eye.x + ux * 7.0f * sc, eye.y + uy * 7.0f * sc);
        auto at = [&](float along, float side)
        {
            return Pt(tip.x + (ux * along + vx * side) * sc, tip.y + (uy * along + vy * side) * sc);
        };
        m_brush->SetColor(D2D1::ColorF(0.42f, 0.43f, 0.46f, 1.0f));
        dc->DrawLine(eye, tip, m_brush.Get(), 1.6f * sc, m_round.Get());
        dc->DrawLine(tip, at(-1.0f, 3.5f), m_brush.Get(), 1.4f * sc, m_round.Get());
        dc->DrawLine(at(-1.0f, 3.5f), at(-3.5f, 4.0f), m_brush.Get(), 1.4f * sc, m_round.Get());
        dc->DrawLine(tip, at(-1.0f, -3.5f), m_brush.Get(), 1.4f * sc, m_round.Get());
        dc->DrawLine(at(-1.0f, -3.5f), at(-3.5f, -4.0f), m_brush.Get(), 1.4f * sc, m_round.Get());
        dc->DrawLine(tip, at(1.5f, 0.0f), m_brush.Get(), 1.4f * sc, m_round.Get());
        dc->DrawEllipse(D2D1::Ellipse(eye, 1.2f * sc, 1.2f * sc), m_brush.Get(), 0.9f * sc);
    }

    void Team::DrawAgent(ID2D1DeviceContext* dc, const Agent& a)
    {
        const float sc = m_scale;
        const Pose p = PoseFor(a, sc);
        const Matrix3x2F m = Matrix3x2F::Rotation(p.rot) * Matrix3x2F::Scale(a.face * sc, sc) * Matrix3x2F::Translation(a.x, a.y);

        // Skeleton (local coordinates).
        const D2D1_POINT_2F hip = Pt(0.0f, p.hipY);
        const D2D1_POINT_2F shoulder = Pt(hip.x + std::sin(p.lean) * 12.0f, hip.y - std::cos(p.lean) * 12.0f);
        const D2D1_POINT_2F head = Pt(shoulder.x + std::sin(p.lean) * 5.5f, shoulder.y - std::cos(p.lean) * 5.5f);
        D2D1_POINT_2F knee[2], foot[2], elbow[2], hand[2];
        for (int i = 0; i < 2; ++i)
        {
            Limb(hip, p.thigh[i], p.shin[i], 8.0f, 8.0f, knee[i], foot[i]);
            Limb(Pt(shoulder.x, shoulder.y + 1.0f), p.upper[i], p.fore[i], 6.0f, 6.0f, elbow[i], hand[i]);
        }

        // Hiding behind an icon: only a faint outline shows through. Climbing
        // into the van: fading out.
        const float opacity = (a.state == Agent::State::Hide ? 0.22f : 1.0f) * a.fade;
        m_brush->SetOpacity(opacity);
        const D2D1_COLOR_F ropeColor = a.bad ? D2D1::ColorF(0.30f, 0.85f, 0.25f, 1.0f)  // the bad guy's green rope
                                             : D2D1::ColorF(0.78f, 0.68f, 0.48f, 1.0f);

        // Rope first, in screen space, so the agent is drawn over it.
        dc->SetTransform(Matrix3x2F::Identity());
        if (a.hasRope)
        {
            // While planting, the near hand is on the charge and the far hand holds the rope.
            const D2D1_POINT_2F nearHand = m.TransformPoint(a.state == Agent::State::Plant || a.escorting ? hand[0] : hand[1]);
            const D2D1_POINT_2F anchor = Pt(a.anchorX, a.anchorY);
            m_brush->SetColor(ropeColor);
            if (a.state == Agent::State::Throw)
            {
                D2D1_POINT_2F hook = Pt(a.hookX, a.hookY);
                if (a.throwPhase == 0)
                {
                    // Work the swinging hook out from the hand we're drawing now.
                    const float ang = a.throwT * 16.0f;
                    hook = Pt(nearHand.x + a.face * std::cos(ang) * 10.0f * sc, nearHand.y + std::sin(ang) * 10.0f * sc);
                }
                float hookAngle = 0.0f;
                if (a.throwPhase == 0)
                {
                    // Short length of rope while swinging.
                    dc->DrawLine(nearHand, hook, m_brush.Get(), 1.3f * sc, m_round.Get());
                    hookAngle = std::atan2(hook.y - nearHand.y, hook.x - nearHand.x);
                }
                else
                {
                    // The simulated rope; in the pull phase it straightens out
                    // over the corner of the window.
                    constexpr int n = Agent::kRopePoints;
                    D2D1_POINT_2F pts[n];
                    for (int i = 0; i < n; ++i)
                    {
                        pts[i] = a.rope[i];
                    }
                    pts[0] = nearHand;
                    pts[n - 1] = hook;
                    if (a.throwPhase == 2)
                    {
                        const float blend = Clamp(a.throwT / 0.25f, 0.0f, 1.0f);
                        const float l1 = Dist(nearHand, anchor);
                        const float l2 = std::fabs(hook.x - anchor.x);
                        const float total = std::max(1.0f, l1 + l2);
                        for (int i = 1; i < n - 1; ++i)
                        {
                            const float s = total * i / (n - 1);
                            const D2D1_POINT_2F taut = s <= l1
                                ? Pt(Lerp(nearHand.x, anchor.x, s / std::max(1.0f, l1)), Lerp(nearHand.y, anchor.y, s / std::max(1.0f, l1)))
                                : Pt(Lerp(anchor.x, hook.x, (s - l1) / std::max(1.0f, l2)), anchor.y);
                            pts[i] = Pt(Lerp(pts[i].x, taut.x, blend), Lerp(pts[i].y, taut.y, blend));
                        }
                    }
                    for (int i = 0; i < n - 1; ++i)
                    {
                        dc->DrawLine(pts[i], pts[i + 1], m_brush.Get(), 1.3f * sc, m_round.Get());
                    }
                    if (a.throwPhase == 1 || a.throwPhase == 3)
                    {
                        // Point along the direction of travel, with a little tumble.
                        hookAngle = std::atan2(a.hookVY, a.hookVX) + 0.4f * std::sin(a.throwT * 12.0f);
                        if (a.throwPhase == 3)
                        {
                            hookAngle = std::atan2(hook.y - pts[n - 2].y, hook.x - pts[n - 2].x);
                        }
                    }
                    else
                    {
                        hookAngle = a.face > 0 ? 0.0f : kPi; // lying on the ledge, prongs biting in
                    }
                }
                DrawHook(dc, hook, hookAngle);
            }
            else
            {
                dc->DrawLine(anchor, nearHand, m_brush.Get(), 1.3f * sc, m_round.Get());
                // Tail of rope hanging below.
                const D2D1_POINT_2F tailStart = a.state == Agent::State::Rappel ? m.TransformPoint(hand[0]) : nearHand;
                dc->DrawLine(tailStart, Pt(tailStart.x + 2 * sc, tailStart.y + 24 * sc), m_brush.Get(), 1.2f * sc, m_round.Get());
                if (a.ropeOnWall)
                {
                    // Hook set on top of the window, pointing in over the ledge.
                    // Climbing or rappelling, the agent faces the wall, so "inward" is a.face.
                    DrawHook(dc, Pt(anchor.x, anchor.y - 1.0f * sc), a.face > 0 ? 0.0f : kPi);
                }
            }
        }

        dc->SetTransform(m);
        const float t = a.tint;
        // The team: navy uniform. The bad guy: purple hoodie over jeans.
        const D2D1_COLOR_F uniform = a.bad ? D2D1::ColorF(0.48f, 0.16f, 0.55f, 1.0f) : D2D1::ColorF(0.13f + t, 0.16f + t, 0.24f + t, 1.0f);
        const D2D1_COLOR_F uniformDark = a.bad ? D2D1::ColorF(0.34f, 0.10f, 0.40f, 1.0f) : D2D1::ColorF(0.08f + t, 0.10f + t, 0.15f + t, 1.0f);
        const D2D1_COLOR_F jeans = a.bad ? D2D1::ColorF(0.18f, 0.26f, 0.48f, 1.0f) : uniform;
        const D2D1_COLOR_F jeansDark = a.bad ? D2D1::ColorF(0.12f, 0.18f, 0.35f, 1.0f) : uniformDark;
        const D2D1_COLOR_F vest = D2D1::ColorF(0.05f, 0.05f, 0.06f, 1.0f);
        const D2D1_COLOR_F black = D2D1::ColorF(0.02f, 0.02f, 0.02f, 1.0f);
        const D2D1_COLOR_F skin = D2D1::ColorF(0.87f, 0.68f, 0.53f, 1.0f);
        ID2D1SolidColorBrush* b = m_brush.Get();
        ID2D1StrokeStyle* r = m_round.Get();

        auto drawLeg = [&](int i, const D2D1_COLOR_F& color)
        {
            b->SetColor(color);
            dc->DrawLine(hip, knee[i], b, 3.8f, r);
            dc->DrawLine(knee[i], foot[i], b, 3.4f, r);
            b->SetColor(black);
            dc->DrawLine(foot[i], Pt(foot[i].x + 2.2f, foot[i].y), b, 3.0f, r); // boot
        };
        auto drawArm = [&](int i, const D2D1_COLOR_F& color)
        {
            b->SetColor(color);
            dc->DrawLine(Pt(shoulder.x, shoulder.y + 1.0f), elbow[i], b, 3.0f, r);
            dc->DrawLine(elbow[i], hand[i], b, 2.7f, r);
            b->SetColor(black);
            dc->FillEllipse(D2D1::Ellipse(hand[i], 1.4f, 1.4f), b); // glove
        };

        drawLeg(0, jeansDark);
        drawArm(0, uniformDark);

        if (a.bad)
        {
            // Hoodie, swag bag over the shoulder, red beanie and a black eye mask.
            b->SetColor(D2D1::ColorF(0.55f, 0.40f, 0.22f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(Pt(shoulder.x - 4.5f, Lerp(hip.y, shoulder.y, 0.55f)), 4.2f, 5.0f), b);
            b->SetColor(D2D1::ColorF(0.30f, 0.20f, 0.10f, 1.0f));
            dc->DrawLine(Pt(shoulder.x - 4.5f, Lerp(hip.y, shoulder.y, 0.55f) - 4.5f), Pt(shoulder.x + 1.0f, shoulder.y + 1.0f), b, 0.9f, r);
            b->SetColor(uniform);
            dc->DrawLine(hip, shoulder, b, 7.0f, r);
            b->SetColor(skin);
            dc->FillEllipse(D2D1::Ellipse(head, 3.2f, 3.2f), b);
            b->SetColor(D2D1::ColorF(0.85f, 0.12f, 0.12f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(Pt(head.x - 0.4f, head.y - 1.6f), 3.6f, 2.6f), b);
            dc->FillEllipse(D2D1::Ellipse(Pt(head.x - 1.2f, head.y - 4.2f), 1.1f, 1.1f), b); // bobble
            b->SetColor(black);
            dc->DrawLine(Pt(head.x - 2.5f, head.y + 0.3f), Pt(head.x + 3.2f, head.y + 0.3f), b, 1.3f, r);
            drawLeg(1, jeans);
            drawArm(1, uniform);
            dc->SetTransform(Matrix3x2F::Identity());
            m_brush->SetOpacity(1.0f);
            return;
        }

        // Torso with tactical vest.
        b->SetColor(uniform);
        dc->DrawLine(hip, shoulder, b, 7.0f, r);
        b->SetColor(vest);
        dc->DrawLine(Pt(Lerp(hip.x, shoulder.x, 0.3f), Lerp(hip.y, shoulder.y, 0.3f)),
            Pt(Lerp(hip.x, shoulder.x, 0.95f), Lerp(hip.y, shoulder.y, 0.95f)), b, 7.8f, r);
        b->SetColor(D2D1::ColorF(0.85f, 0.75f, 0.2f, 1.0f)); // little hi-vis patch on the back
        dc->DrawLine(Pt(Lerp(hip.x, shoulder.x, 0.6f) - 3.0f, Lerp(hip.y, shoulder.y, 0.6f)),
            Pt(Lerp(hip.x, shoulder.x, 0.8f) - 3.0f, Lerp(hip.y, shoulder.y, 0.8f)), b, 1.2f, r);

        // Head, helmet, goggles.
        b->SetColor(skin);
        dc->FillEllipse(D2D1::Ellipse(head, 3.2f, 3.2f), b);
        b->SetColor(black);
        dc->FillEllipse(D2D1::Ellipse(Pt(head.x - 0.5f, head.y - 1.3f), 3.9f, 3.0f), b);
        dc->DrawLine(Pt(head.x + 1.2f, head.y - 0.2f), Pt(head.x + 3.1f, head.y - 0.2f), b, 1.4f, r);

        drawLeg(1, uniform);
        drawArm(1, uniform);

        if (p.gun)
        {
            const D2D1_POINT_2F h = hand[1];
            const float cx = std::cos(p.gunA);
            const float cy = std::sin(p.gunA);
            b->SetColor(black);
            dc->DrawLine(Pt(h.x - cx * 3.0f, h.y - cy * 3.0f), Pt(h.x + cx * 9.0f, h.y + cy * 9.0f), b, 2.4f, r);
            dc->DrawLine(Pt(h.x + cx * 2.0f, h.y + cy * 2.0f), Pt(h.x + cx * 2.0f - cy * 3.0f, h.y + cy * 2.0f + cx * 3.0f), b, 1.6f, r);
        }
        dc->SetTransform(Matrix3x2F::Identity());
        m_brush->SetOpacity(1.0f);
    }

    bool Team::Render()
    {
        ID2D1DeviceContext* dc = m_overlay.BeginDraw();
        if (m_show)
        {
            m_show->Draw(dc); // the frozen desktop being demolished
            dc->SetTransform(Matrix3x2F::Identity());
        }
        DrawVan(dc);
        if (m_badActive)
        {
            DrawAgent(dc, m_bad);
        }
        for (size_t i = 0; i < m_agents.size(); ++i)
        {
            if (m_spawnDelay[i] <= 0.0f)
            {
                DrawAgent(dc, m_agents[i]);
            }
        }
        return m_overlay.EndDraw();
    }

    // ------------------------------------------------------------------
    // Demolition mission
    // ------------------------------------------------------------------

    void Team::UpdateTrayMenu()
    {
        std::vector<TrayMenuItem> items;
        items.push_back({ kCmdDemolish, L"Demolish the windows!", m_mission == Mission::None });
        items.push_back({ kCmdRestore, L"Restore desktop", m_mission == Mission::Planting || m_mission == Mission::Playing });
        m_overlay.SetTrayMenu(items);
    }

    void Team::OnCommand(UINT command)
    {
        if (command == kCmdDemolish)
        {
            StartMission();
        }
        else if (command == kCmdRestore)
        {
            RestoreDesktop();
        }
    }

    float Team::MonitorTopAt(float x) const
    {
        for (const D2D1_RECT_F& m : m_world.Monitors())
        {
            if (x >= m.left && x < m.right)
            {
                return m.top;
            }
        }
        return 0.0f;
    }

    void Team::StartMission()
    {
        if (m_mission != Mission::None)
        {
            return;
        }

        // Draw an empty frame so the team isn't in the screen grab, and give
        // the compositor a moment to put it on screen.
        m_overlay.BeginDraw();
        m_overlay.EndDraw();
        DwmFlush();
        DwmFlush();

        demo::DesktopSnapshot snapshot = demo::TakeSnapshot();
        m_icons.Load(m_overlay.Dc(), m_overlay.Origin(), m_scale);

        demo::ShowOptions options;
        options.rubbleToFloor = true;       // all rubble ends up at the bottom of the screen
        options.manual = true;              // we plant the charges and arm each window
        options.wallpaperBackground = true; // we draw the desktop icons ourselves
        m_show = std::make_unique<demo::DemolitionShow>(m_overlay, snapshot, options);
        m_show->SetUnderlay([this](ID2D1DeviceContext* dc) { m_icons.Draw(dc); });

        // While the frozen scene covers the screen, clicks shouldn't land on
        // windows you can't see.
        m_overlay.SetClickThrough(false);

        // The chase is off while the team is busy: the bad guy slips away.
        m_badActive = false;
        m_van.active = false;
        m_badDelay = 6.0f;
        ReleaseEscort();
        for (Agent& a : m_agents)
        {
            a.running = false;
        }

        m_mission = Mission::Planting;
        m_target = -1;
        m_tasks.clear();
        m_armDelay = 0.0f;
        UpdateTrayMenu();
    }

    void Team::RestoreDesktop()
    {
        if (!m_show || m_mission == Mission::Ending)
        {
            return;
        }
        // Call off any planting still going on.
        for (Agent& a : m_agents)
        {
            a.task = -1;
            a.iconTarget = -1;
            if (a.state == Agent::State::Extract || a.state == Agent::State::Insert || a.state == Agent::State::Plant)
            {
                a.state = Agent::State::Rappel; // slide on down
                a.stateTime = 0.0f;
                a.hasRope = true;
                a.ropeOnWall = false;
                a.anchorHwnd = nullptr;
            }
        }
        m_tasks.clear();
        m_show->BeginFadeOut();
        m_mission = Mission::Ending;
        UpdateTrayMenu();
    }

    bool Team::IsFree(size_t index) const
    {
        if (m_spawnDelay[index] > 0.0f)
        {
            return false;
        }
        const Agent& a = m_agents[index];
        return a.task < 0 &&
            (a.state == Agent::State::Walk || a.state == Agent::State::Aim || a.state == Agent::State::Land);
    }

    void Team::StartExtract(Agent& a)
    {
        a.state = Agent::State::Extract;
        a.stateTime = 0.0f;
        a.seeking = false;
        a.jumping = false;
        a.hwnd = nullptr;
        a.hasRope = true;
        a.ropeOnWall = false;
        a.anchorHwnd = nullptr;
        a.anchorX = a.x;
        a.anchorY = MonitorTopAt(a.x) - 10.0f * m_scale;
    }

    void Team::AssignTasks()
    {
        for (size_t t = 0; t < m_tasks.size(); ++t)
        {
            PlantTask& task = m_tasks[t];
            if (task.done || task.agent >= 0)
            {
                continue;
            }
            // Nearest free agent.
            int best = -1;
            float bestDist = 1e9f;
            for (size_t i = 0; i < m_agents.size(); ++i)
            {
                if (!IsFree(i))
                {
                    continue;
                }
                const float d = std::fabs(m_agents[i].x - task.pt.x);
                if (d < bestDist)
                {
                    bestDist = d;
                    best = static_cast<int>(i);
                }
            }
            if (best < 0)
            {
                return; // everyone's busy
            }
            task.agent = best;
            Agent& a = m_agents[static_cast<size_t>(best)];
            a.task = static_cast<int>(t);
            StartExtract(a);
        }
    }

    void Team::UpdateMission(float dt)
    {
        m_show->Update(dt);
        m_icons.Update(dt);

        switch (m_mission)
        {
        case Mission::Planting:
        {
            // Move on to the next window once the current one has blown.
            const bool currentDone = m_target < 0 ||
                (!m_show->IsStanding(m_target));
            if (currentDone)
            {
                int next = -1;
                for (int i = m_target + 1; i < m_show->BuildingCount(); ++i)
                {
                    if (m_show->IsStanding(i))
                    {
                        next = i;
                        break;
                    }
                }
                if (next < 0)
                {
                    // Nothing left standing: wait for the dust to settle, then play.
                    if (m_show->Settled())
                    {
                        m_mission = Mission::Playing;
                        m_playTime = 0.0f;
                        UpdateTrayMenu();
                    }
                    break;
                }
                m_target = next;
                m_tasks.clear();
                m_armDelay = 0.0f;
                for (const D2D1_POINT_2F& p : m_show->SuggestCharges(next, 6))
                {
                    PlantTask t;
                    t.building = next;
                    t.pt = p;
                    m_tasks.push_back(t);
                }
            }

            if (!m_show->IsArmed(m_target) && m_show->IsStanding(m_target))
            {
                bool allPlanted = true;
                for (const PlantTask& t : m_tasks)
                {
                    allPlanted = allPlanted && t.done;
                }
                if (allPlanted)
                {
                    // Give the last agent a moment to slide clear, then arm it.
                    m_armDelay += dt;
                    if (m_armDelay > 0.6f)
                    {
                        m_show->Arm(m_target);
                        m_tasks.clear();
                    }
                }
                else
                {
                    AssignTasks();
                }
            }
            break;
        }

        case Mission::Playing:
        {
            m_playTime += dt;
            bool anyIcon = false;
            for (const Surface& s : m_world.Surfaces())
            {
                anyIcon = anyIcon || s.icon >= 0;
            }
            if (!anyIcon)
            {
                // No desktop icons to play on (couldn't read them, or "Show
                // desktop icons" is off): don't leave the team wandering along
                // the taskbar. Pack up and bring the desktop back.
                if (m_playTime > 2.0f)
                {
                    RestoreDesktop();
                }
                break;
            }
            for (size_t i = 0; i < m_agents.size(); ++i)
            {
                Agent& a = m_agents[i];
                if (m_spawnDelay[i] > 0.0f || a.iconTarget >= 0)
                {
                    continue;
                }
                const bool standing = a.state == Agent::State::Walk || a.state == Agent::State::Aim ||
                    (a.state == Agent::State::Land && a.stateTime > 0.2f);
                if (!standing)
                {
                    continue;
                }
                const Surface* s = m_world.SurfaceAt(a.hwnd, a.y, a.x);
                if (!s || s->icon < 0)
                {
                    GoToIcon(a); // on the floor (top of the taskbar): back up onto an icon
                }
            }
            break;
        }

        case Mission::Ending:
            if (m_show->Done())
            {
                m_show.reset();
                m_icons.Clear();
                m_iconTimer = 0.0f; // re-read the real icons straight away
                m_iconSurfaces.clear();
                m_frozen.clear();
                m_mission = Mission::None;
                m_overlay.SetClickThrough(true);
                UpdateTrayMenu();
            }
            break;

        case Mission::None:
            break;
        }
    }

    void Team::RefreshWorld()
    {
        auto iconSurfaces = [this](const DesktopIcons& source)
        {
            m_iconSurfaces.clear();
            const auto& icons = source.Icons();
            for (size_t i = 0; i < icons.size(); ++i)
            {
                Surface s;
                s.y = icons[i].image.top;
                s.x0 = icons[i].image.left;
                s.x1 = icons[i].image.right;
                s.icon = static_cast<int>(i);
                m_iconSurfaces.push_back(s);
            }
        };
        if (!m_show)
        {
            // Normal mode: live windows, plus the tops of the real desktop
            // icons wherever no window covers them.
            iconSurfaces(m_liveIcons);
            m_world.Refresh(m_overlay.Hwnd(), m_overlay.Origin(), m_scale, nullptr, &m_iconSurfaces);
            return;
        }
        // The frozen scene: windows still standing, plus the desktop icons.
        m_frozen.clear();
        for (int i = 0; i < m_show->BuildingCount(); ++i)
        {
            if (m_show->IsStanding(i))
            {
                m_frozen.push_back({ m_show->BuildingHwnd(i), m_show->BuildingRect(i) });
            }
        }
        iconSurfaces(m_icons);
        m_world.Refresh(m_overlay.Hwnd(), m_overlay.Origin(), m_scale, &m_frozen, &m_iconSurfaces);
    }

    const Surface* Team::IconSurface(int icon) const
    {
        for (const Surface& s : m_world.Surfaces())
        {
            if (s.icon == icon)
            {
                return &s;
            }
        }
        return nullptr;
    }

    bool Team::HeadForIcon(Agent& a, const Surface& standing)
    {
        // Close enough to jump straight up onto one?
        if (TryJump(a, -1, 0.0f, 260.0f * m_scale))
        {
            return true;
        }
        // Otherwise walk under one of the exposed icons we can get to along this
        // floor, then hook onto its top corner and climb up.
        const float sc = m_scale;
        std::vector<const Surface*> reachable;
        for (const Surface& s : m_world.Surfaces())
        {
            if (s.icon < 0 || s.y > a.y - 40.0f * sc)
            {
                continue;
            }
            if ((s.x0 - 5.0f * sc >= standing.x0 + 2.0f && s.x0 - 5.0f * sc <= standing.x1 - 2.0f) ||
                (s.x1 + 5.0f * sc >= standing.x0 + 2.0f && s.x1 + 5.0f * sc <= standing.x1 - 2.0f))
            {
                reachable.push_back(&s);
            }
        }
        if (reachable.empty())
        {
            return false;
        }
        // Any of them: long ropes are climbed faster.
        const Surface* best = reachable[static_cast<size_t>(Random().Int(0, static_cast<int>(reachable.size()) - 1))];
        a.seekIcon = best->icon;
        a.seekTime = 0.0f;
        return true;
    }

    bool Team::UpdateIconSeek(Agent& a, float prevX, const Surface& standing)
    {
        if (a.seekIcon < 0)
        {
            return false;
        }
        const float sc = m_scale;
        const Surface* s = IconSurface(a.seekIcon);
        if (!s || a.seekTime > 20.0f || s->y > a.y - 40.0f * sc)
        {
            a.seekIcon = -1; // covered by a window, gone, or taking too long
            return false;
        }
        // Hang below whichever side of the icon is nearer (and on this floor).
        const float leftHang = s->x0 - 5.0f * sc;
        const float rightHang = s->x1 + 5.0f * sc;
        const bool leftOk = leftHang >= standing.x0 && leftHang <= standing.x1;
        const bool rightOk = rightHang >= standing.x0 && rightHang <= standing.x1;
        if (!leftOk && !rightOk)
        {
            a.seekIcon = -1;
            return false;
        }
        const bool useLeft = leftOk && (!rightOk || std::fabs(a.x - leftHang) <= std::fabs(a.x - rightHang));
        const float hang = useLeft ? leftHang : rightHang;
        if ((prevX - hang) * (a.x - hang) <= 0.0f || std::fabs(a.x - hang) < 1.0f)
        {
            const float cornerX = useLeft ? s->x0 : s->x1;
            const float top = s->y;
            a.x = hang;
            StartClimb(a, nullptr, cornerX, top, useLeft ? 1.0f : -1.0f); // absolute anchor on the icon's top corner
            return true;
        }
        a.face = hang > a.x ? 1.0f : -1.0f;
        return false;
    }

    void Team::GoToIcon(Agent& a)
    {
        // Close enough to jump up onto one?
        if (TryJump(a, -1, 0.0f, 260.0f * m_scale))
        {
            return;
        }
        // Otherwise the helicopter winches them up and drops them onto one.
        std::vector<int> icons;
        for (const Surface& s : m_world.Surfaces())
        {
            if (s.icon >= 0)
            {
                icons.push_back(s.icon);
            }
        }
        if (icons.empty())
        {
            return;
        }
        a.iconTarget = icons[static_cast<size_t>(Random().Int(0, static_cast<int>(icons.size()) - 1))];
        StartExtract(a);
    }

    bool Team::TryJump(Agent& a, int fromIcon, float dir, float maxRise)
    {
        // Leap to another icon ahead: not too far, not too high.
        const float sc = m_scale;
        std::vector<const Surface*> options;
        for (const Surface& s : m_world.Surfaces())
        {
            if (s.icon < 0 || s.icon == fromIcon)
            {
                continue;
            }
            const float dx = (s.x0 + s.x1) * 0.5f - a.x;
            const float dy = s.y - a.y;
            const bool wrongWay = dir != 0.0f && dx * dir < -10.0f * sc; // straight up/down the column is fine
            if (wrongWay || std::fabs(dx) > 320.0f * sc * a.perf || dy < -maxRise * a.perf || dy > 350.0f * sc * a.perf)
            {
                continue;
            }
            options.push_back(&s);
        }
        if (options.empty())
        {
            return false;
        }
        const Surface& target = *options[static_cast<size_t>(Random().Int(0, static_cast<int>(options.size()) - 1))];
        LeapTo(a, (target.x0 + target.x1) * 0.5f, target.y);
        return true;
    }

    void Team::LeapTo(Agent& a, float tx, float ty)
    {
        const float sc = m_scale;
        const float g = 1500.0f * sc; // same gravity as falling
        const float apex = std::min(a.y, ty) - Random().Uniform(30.0f, 60.0f) * sc;
        const float vy0 = -std::sqrt(2.0f * g * std::max(1.0f, a.y - apex));
        const float tUp = -vy0 / g;
        const float tDown = std::sqrt(2.0f * std::max(1.0f, ty - apex) / g);
        const float vx = (tx - a.x) / (tUp + tDown);
        if (std::fabs(vx) > 1.0f)
        {
            a.face = vx >= 0.0f ? 1.0f : -1.0f;
        }
        StartFall(a, vx, vy0);
        a.jumping = true;
    }

    bool Team::PlayHop(Agent& a, const Surface& standing)
    {
        const float sc = m_scale;
        const bool onIcon = standing.icon >= 0;
        struct Option { const Surface* s; float tx; bool climb; };
        std::vector<Option> options;
        for (const Surface& s : m_world.Surfaces())
        {
            float tx = 0.0f;
            if (s.icon >= 0)
            {
                if (s.icon == standing.icon)
                {
                    continue;
                }
                tx = (s.x0 + s.x1) * 0.5f;
            }
            else if (s.hwnd && onIcon)
            {
                // Onto a window: somewhere along its visible top, near where we are.
                if (s.x1 - s.x0 < 30.0f * sc)
                {
                    continue;
                }
                tx = Clamp(a.x + Random().Uniform(-120.0f, 120.0f) * sc, s.x0 + 12.0f * sc, s.x1 - 12.0f * sc);
            }
            else
            {
                continue; // window to window stays with ropes and hooks; never jump to the floor
            }
            const float dx = tx - a.x;
            const float dy = s.y - a.y;
            const float reach = a.perf;
            if (std::fabs(dx) > 360.0f * sc * reach)
            {
                continue;
            }
            if (dy > 0.0f && tx >= standing.x0 - 6.0f * sc && tx <= standing.x1 + 6.0f * sc)
            {
                continue; // straight down: we'd just land back where we started (rappel instead)
            }
            if (dy >= -170.0f * sc * reach && dy <= 450.0f * sc * reach && std::fabs(dx) + std::fabs(dy) > 25.0f * sc)
            {
                options.push_back({ &s, tx, false });
            }
            else if (onIcon && s.icon >= 0 && dy < -170.0f * sc * reach && dy > -700.0f * sc &&
                tx >= standing.x0 + 6.0f * sc && tx <= standing.x1 - 6.0f * sc)
            {
                // Too high to jump, straight up the column: hook over its top and climb.
                options.push_back({ &s, tx, true });
            }
        }
        if (options.empty())
        {
            return false;
        }
        const Option& o = options[static_cast<size_t>(Random().Int(0, static_cast<int>(options.size()) - 1))];
        if (o.climb)
        {
            StartClimb(a, nullptr, o.tx, o.s->y, Random().Sign()); // absolute anchor on the icon's top
        }
        else
        {
            LeapTo(a, o.tx, o.s->y);
        }
        return true;
    }
}
