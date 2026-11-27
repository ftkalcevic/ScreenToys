// Chase.cpp - the chase game: one bad guy at a time. He's 20% better than the
// team at everything and spots them before they spot him, so in a straight
// race he gets away: they have to corner him (or surround him on a ledge).
// He can duck behind a desktop icon for a moment. A touch catches him (no
// rough stuff), then the police van drives in and takes him away, and a new
// bad guy turns up a little later.
#include "Swat.h"

using namespace dd;
using D2D1::Matrix3x2F;

namespace swat
{
    namespace
    {
        D2D1_POINT_2F P(float x, float y) { return D2D1::Point2F(x, y); }

        bool IsStanding(const Agent& a)
        {
            return a.state == Agent::State::Walk || a.state == Agent::State::Aim || a.state == Agent::State::Land;
        }

        float Sign(float v) { return v < 0.0f ? -1.0f : 1.0f; }

        constexpr float kVanLength = 150.0f; // at 100% scaling
    }

    float Team::StreetAt(float x) const
    {
        float bottom = 0.0f;
        for (const D2D1_RECT_F& w : m_world.WorkAreas())
        {
            if (x >= w.left && x < w.right)
            {
                return w.bottom;
            }
            bottom = std::max(bottom, w.bottom);
        }
        return bottom;
    }

    const Agent* Team::NearestSwat(float x, float y, float* dist) const
    {
        const Agent* best = nullptr;
        float bestD = 1e9f;
        for (size_t i = 0; i < m_agents.size(); ++i)
        {
            if (m_spawnDelay[i] > 0.0f)
            {
                continue;
            }
            const Agent& a = m_agents[i];
            const float d = std::hypot(a.x - x, a.y - y);
            if (d < bestD)
            {
                bestD = d;
                best = &a;
            }
        }
        if (dist)
        {
            *dist = bestD;
        }
        return best;
    }

    float Team::BadGuySpawnX(const D2D1_RECT_F& mon) const
    {
        // A few random spots across the top; take the one furthest from the team.
        const float margin = 60.0f * m_scale;
        float bestX = (mon.left + mon.right) * 0.5f;
        float bestD = -1.0f;
        for (int i = 0; i < 10; ++i)
        {
            const float x = Random().Uniform(mon.left + margin, std::max(mon.left + margin + 1.0f, mon.right - margin));
            float d = 0.0f;
            NearestSwat(x, (mon.top + mon.bottom) * 0.5f, &d);
            if (d > bestD)
            {
                bestD = d;
                bestX = x;
            }
        }
        return bestX;
    }

    void Team::SpawnBadGuy()
    {
        m_bad = Agent{};
        m_bad.bad = true;
        Spawn(m_bad); // drops in on his green rope, away from the team
        m_badActive = true;
    }

    // ------------------------------------------------------------------

    void Team::UpdateBadGuy(float dt)
    {
        if (m_mission != Mission::None)
        {
            return;
        }
        UpdateVan(dt);
        for (Agent& a : m_agents)
        {
            a.chaseHold -= dt;
        }

        if (!m_badActive)
        {
            for (Agent& a : m_agents)
            {
                a.running = false;
            }
            if (!m_van.active)
            {
                m_badDelay -= dt;
                if (m_badDelay <= 0.0f)
                {
                    SpawnBadGuy();
                }
            }
            return;
        }

        Agent& b = m_bad;
        b.hideCooldown -= dt;
        b.chaseHold -= dt;

        if (b.state == Agent::State::Caught || b.state == Agent::State::Escort || b.state == Agent::State::Boarding)
        {
            UpdateCaught(dt);
            return;
        }

        UpdateChase(dt);
        if (m_badActive && b.state != Agent::State::Hide && b.state != Agent::State::Caught)
        {
            UpdateAgent(b, dt);
        }
    }

    void Team::UpdateChase(float dt)
    {
        const float sc = m_scale;
        Agent& b = m_bad;
        const float seeRange = 330.0f * sc;      // how far away the team spots him
        const float badSees = seeRange * 1.3f;   // he spots them first
        const bool hidden = b.state == Agent::State::Hide;
        const bool badStanding = IsStanding(b);
        const Surface* badSurface = badStanding ? m_world.SurfaceAt(b.hwnd, b.y, b.x) : nullptr;

        // Caught: one of the team touches him.
        for (size_t i = 0; i < m_agents.size(); ++i)
        {
            Agent& a = m_agents[i];
            if (m_spawnDelay[i] <= 0.0f && std::fabs(a.x - b.x) < 10.0f * sc && std::fabs(a.y - b.y) < 22.0f * sc)
            {
                StartCatch(a);
                return;
            }
        }

        // ---- The team ----
        for (size_t i = 0; i < m_agents.size(); ++i)
        {
            Agent& a = m_agents[i];
            if (m_spawnDelay[i] > 0.0f)
            {
                a.running = false;
                continue;
            }
            const float dist = std::hypot(a.x - b.x, a.y - b.y);
            if (hidden || dist > seeRange)
            {
                a.running = false;
                continue;
            }
            a.running = true;
            if (!IsStanding(a))
            {
                continue; // mid-climb, mid-rappel or in the air: carry on
            }
            if (a.state != Agent::State::Walk)
            {
                a.state = Agent::State::Walk; // no kneeling about when he's in sight
                a.stateTime = 0.0f;
            }
            a.seeking = false;
            a.seekIcon = -1;
            const Surface* mine = m_world.SurfaceAt(a.hwnd, a.y, a.x);
            if (!mine)
            {
                continue;
            }
            const float dx = b.x - a.x;
            const float dy = b.y - a.y;
            const bool sameLedge = badStanding && std::fabs(dy) < 6.0f * sc &&
                b.x >= mine->x0 - 2.0f && b.x <= mine->x1 + 2.0f;
            if (sameLedge)
            {
                if (a.chaseHold <= 0.0f && std::fabs(dx) > 2.0f)
                {
                    a.face = Sign(dx);
                }
                continue;
            }
            // Within leaping range of where he's standing? Go for it.
            const bool straightDown = dy > 0.0f && b.x >= mine->x0 - 6.0f * sc && b.x <= mine->x1 + 6.0f * sc;
            if (badSurface && a.cooldown <= 0.0f && std::fabs(dx) <= 340.0f * sc &&
                dy >= -165.0f * sc && dy <= 430.0f * sc && !straightDown)
            {
                LeapTo(a, b.x, b.y);
                a.cooldown = 1.0f;
                continue;
            }
            if (a.chaseHold > 0.0f)
            {
                continue;
            }
            if (straightDown && b.x > mine->x0 && b.x < mine->x1)
            {
                // He's below us: run to the nearer end of the ledge and get down.
                a.face = (b.x - mine->x0 < mine->x1 - b.x) ? -1.0f : 1.0f;
            }
            else if (std::fabs(dx) > 2.0f)
            {
                a.face = Sign(dx);
            }
        }

        // ---- The bad guy ----
        if (hidden)
        {
            b.stateTime += dt;
            const Surface* s = IconSurface(b.hideIcon);
            if (!s || b.stateTime > b.duration)
            {
                // Time's up: he has to keep moving.
                b.hideCooldown = Random().Uniform(6.0f, 9.0f);
                if (s)
                {
                    SetStanding(b, *s, (s->x0 + s->x1) * 0.5f);
                    b.state = Agent::State::Land;
                    b.running = true;
                }
                else
                {
                    StartFall(b, 0.0f, 0.0f);
                }
            }
            return;
        }

        float nearest = 0.0f;
        const Agent* closest = NearestSwat(b.x, b.y, &nearest);
        const bool threatened = closest && nearest < badSees;
        auto startHide = [&](const Surface& s)
        {
            const auto& icons = m_liveIcons.Icons();
            if (s.icon < 0 || s.icon >= static_cast<int>(icons.size()))
            {
                return false;
            }
            const D2D1_RECT_F& r = icons[static_cast<size_t>(s.icon)].image;
            b.state = Agent::State::Hide;
            b.stateTime = 0.0f;
            b.duration = Random().Uniform(1.8f, 3.2f); // only for a moment
            b.hideIcon = s.icon;
            b.x = (r.left + r.right) * 0.5f;
            b.y = r.bottom - 2.0f * sc;
            b.running = false;
            b.hasRope = false;
            b.seeking = false;
            b.seekIcon = -1;
            return true;
        };

        if (!threatened)
        {
            if (b.chaseHold <= 0.0f)
            {
                b.running = false;
            }
            // Now and then he ducks behind an icon anyway.
            if (badSurface && badSurface->icon >= 0 && b.hideCooldown <= 0.0f && Random().Chance(0.04f * dt))
            {
                startHide(*badSurface);
            }
            return;
        }

        b.running = true;
        if (!badStanding || !badSurface)
        {
            return;
        }
        if (b.state != Agent::State::Walk)
        {
            b.state = Agent::State::Walk;
            b.stateTime = 0.0f;
        }
        b.seeking = false;
        b.seekIcon = -1;

        // Duck behind the icon he's on, if they aren't right on top of him.
        if (badSurface->icon >= 0 && b.hideCooldown <= 0.0f && nearest > 90.0f * sc && Random().Chance(1.0f * dt) &&
            startHide(*badSurface))
        {
            return;
        }

        // Run away from the team, weighting the closest agents most. Note when
        // they're on his ledge on both sides: he's boxed in.
        float push = 0.0f;
        bool left = false, right = false;
        for (size_t i = 0; i < m_agents.size(); ++i)
        {
            const Agent& a = m_agents[i];
            if (m_spawnDelay[i] > 0.0f)
            {
                continue;
            }
            const float d = std::hypot(a.x - b.x, a.y - b.y);
            if (d > badSees)
            {
                continue;
            }
            push += Sign(b.x - a.x) / std::max(d, 20.0f * sc);
            if (std::fabs(a.y - b.y) < 6.0f * sc && a.x >= badSurface->x0 - 2.0f && a.x <= badSurface->x1 + 2.0f)
            {
                (a.x < b.x ? left : right) = true;
            }
        }
        const bool trapped = left && right;
        if ((trapped || nearest < 70.0f * sc) && b.cooldown <= 0.0f && FleeJump(b, *badSurface))
        {
            return;
        }
        if (b.chaseHold <= 0.0f && push != 0.0f)
        {
            b.face = push > 0.0f ? 1.0f : -1.0f;
        }
    }

    bool Team::FleeJump(Agent& a, const Surface& standing)
    {
        // Leap to whichever reachable ledge (icon, window top or the floor)
        // ends up furthest from the team, if that's an improvement.
        const float sc = m_scale;
        const float reach = a.perf;
        float now = 0.0f;
        const Agent* closest = NearestSwat(a.x, a.y, &now);
        if (!closest)
        {
            return false;
        }
        const float away = Sign(a.x - closest->x);
        const Surface* best = nullptr;
        float bestX = 0.0f;
        float bestScore = now + 40.0f * sc;
        for (const Surface& s : m_world.Surfaces())
        {
            if (&s == &standing)
            {
                continue;
            }
            const float tx = s.icon >= 0 ? (s.x0 + s.x1) * 0.5f
                : Clamp(a.x + away * 160.0f * sc, s.x0 + 10.0f * sc, std::max(s.x0 + 10.0f * sc, s.x1 - 10.0f * sc));
            const float dx = tx - a.x;
            const float dy = s.y - a.y;
            if (std::fabs(dx) > 360.0f * sc * reach || dy < -170.0f * sc * reach || dy > 450.0f * sc * reach)
            {
                continue;
            }
            if (dy > 0.0f && tx >= standing.x0 - 6.0f * sc && tx <= standing.x1 + 6.0f * sc)
            {
                continue; // straight down would land him back where he is
            }
            if (std::fabs(dx) + std::fabs(dy) < 30.0f * sc)
            {
                continue;
            }
            float score = 0.0f;
            NearestSwat(tx, s.y, &score);
            if (score > bestScore)
            {
                bestScore = score;
                best = &s;
                bestX = tx;
            }
        }
        if (!best)
        {
            return false;
        }
        LeapTo(a, bestX, best->y);
        a.cooldown = 0.5f;
        return true;
    }

    // ------------------------------------------------------------------
    // Caught: hands up, lowered to the street, into the van
    // ------------------------------------------------------------------

    void Team::StartCatch(Agent& catcher)
    {
        const float sc = m_scale;
        Agent& b = m_bad;
        b.state = Agent::State::Caught;
        b.stateTime = 0.0f;
        b.running = false;
        b.hasRope = false;
        b.jumping = false;
        b.seeking = false;
        b.seekIcon = -1;
        b.vx = b.vy = 0.0f;
        b.fade = 1.0f;
        b.onStreet = false;
        b.face = catcher.x < b.x ? -1.0f : 1.0f; // turns to face whoever got him

        for (Agent& a : m_agents)
        {
            a.running = false;
        }
        // Whoever caught him escorts him to the van.
        ReleaseEscort();
        m_escort = static_cast<int>(&catcher - m_agents.data());
        catcher.escorting = true;
        catcher.state = Agent::State::Walk;
        catcher.stateTime = 0.0f;
        catcher.phase = 0.0f;
        catcher.hasRope = false;
        catcher.jumping = false;
        catcher.seeking = false;
        catcher.seekIcon = -1;
        catcher.iconTarget = -1;
        catcher.vx = catcher.vy = 0.0f;
        UpdateEscort(0.0f);

        // Call the van to the monitor he's on, from the nearer side.
        D2D1_RECT_F mon = D2D1::RectF(0, 0, static_cast<float>(m_overlay.Width()), static_cast<float>(m_overlay.Height()));
        for (const D2D1_RECT_F& m : m_world.Monitors())
        {
            if (b.x >= m.left && b.x < m.right)
            {
                mon = m;
                break;
            }
        }
        const float len = kVanLength * sc;
        m_van = Van{};
        m_van.active = true;
        m_van.left = mon.left;
        m_van.right = mon.right;
        m_van.y = StreetAt(b.x);
        const bool fromLeft = (b.x - mon.left) < (mon.right - b.x);
        m_van.dir = fromLeft ? 1.0f : -1.0f;
        m_van.x = fromLeft ? mon.left - len - 20.0f * sc : mon.right + len + 20.0f * sc;
        // Stop with the back doors just past him, the van ahead of him.
        float stop = b.x + m_van.dir * 16.0f * sc;
        if (m_van.dir > 0.0f)
        {
            stop = Clamp(stop, mon.left + 4.0f * sc, std::max(mon.left + 4.0f * sc, mon.right - len - 4.0f * sc));
        }
        else
        {
            stop = Clamp(stop, std::min(mon.right - 4.0f * sc, mon.left + len + 4.0f * sc), mon.right - 4.0f * sc);
        }
        m_van.stopX = stop;
        m_van.speed = 360.0f * sc;
    }

    void Team::UpdateCaught(float dt)
    {
        const float sc = m_scale;
        Agent& b = m_bad;
        b.stateTime += dt;
        b.phase += dt * (b.state == Agent::State::Boarding ? 6.5f : 3.0f);
        if (!m_van.active)
        {
            m_badActive = false; // shouldn't happen, but don't leave him stranded
            m_badDelay = 3.0f;
            ReleaseEscort();
            return;
        }
        const float street = StreetAt(b.x);

        switch (b.state)
        {
        case Agent::State::Caught:
            if (!b.onStreet)
            {
                if (b.stateTime > 1.2f)
                {
                    if (b.y >= street - 1.0f)
                    {
                        b.onStreet = true;
                        b.y = street;
                    }
                    else
                    {
                        // Cuffed and lowered down to the street on a rope.
                        b.state = Agent::State::Escort;
                        b.stateTime = 0.0f;
                        b.hasRope = true;
                        b.ropeOnWall = false;
                        b.anchorHwnd = nullptr;
                        b.anchorX = b.x;
                        b.anchorY = b.y - 34.0f * sc;
                    }
                }
            }
            else if (m_van.stage == 1 && m_van.door > 0.95f)
            {
                b.state = Agent::State::Boarding;
                b.stateTime = 0.0f;
            }
            break;

        case Agent::State::Escort:
            b.y += 230.0f * sc * dt;
            b.anchorX = b.x;
            if (b.y >= street)
            {
                b.y = street;
                b.hasRope = false;
                b.onStreet = true;
                b.state = Agent::State::Caught;
                b.stateTime = 1.2f;
            }
            break;

        case Agent::State::Boarding:
        {
            // Walk to the back doors and climb in.
            const float door = m_van.x - m_van.dir * 3.0f * sc;
            const float dx = door - b.x;
            if (std::fabs(dx) > 1.5f * sc && b.fade >= 1.0f)
            {
                b.face = Sign(dx);
                b.x += Sign(dx) * std::min(std::fabs(dx), 60.0f * sc * dt);
            }
            else
            {
                b.face = m_van.dir;
                b.x += m_van.dir * 20.0f * sc * dt;
                b.fade -= dt / 0.6f;
                if (b.fade <= 0.0f)
                {
                    m_badActive = false;
                    ReleaseEscort(); // job done
                    m_van.stage = 2; // shut the doors and drive off
                    m_van.t = 0.0f;
                }
            }
            break;
        }

        default:
            break;
        }
        UpdateEscort(dt);
    }

    void Team::UpdateEscort(float dt)
    {
        if (m_escort < 0 || m_escort >= static_cast<int>(m_agents.size()))
        {
            return;
        }
        const float sc = m_scale;
        Agent& e = m_agents[static_cast<size_t>(m_escort)];
        const Agent& b = m_bad;
        e.running = false;
        e.vx = e.vy = 0.0f;
        switch (b.state)
        {
        case Agent::State::Escort:
            // Lowered down beside him on his own rope, a hand on his shoulder.
            e.state = Agent::State::Insert;
            e.x = b.x + b.face * 9.0f * sc;
            e.y = b.y;
            e.face = -b.face;
            e.hasRope = true;
            e.ropeOnWall = false;
            e.anchorHwnd = nullptr;
            e.anchorX = e.x;
            e.anchorY = b.anchorY;
            e.phase += dt * 3.0f;
            break;

        case Agent::State::Boarding:
            e.state = Agent::State::Walk;
            e.hasRope = false;
            e.face = b.face;
            if (b.fade >= 1.0f)
            {
                // Walking him to the back of the van, just behind him.
                const float target = b.x - b.face * 10.0f * sc;
                e.x += (target - e.x) * std::min(1.0f, dt * 8.0f); // step round behind him
                e.y = b.y;
                e.phase = b.phase;
            }
            break;

        default:
            // Hands up: standing in front of him, holding his shoulder.
            e.state = Agent::State::Walk;
            e.hasRope = false;
            e.x = b.x + b.face * 9.0f * sc;
            e.y = b.y;
            e.face = -b.face;
            break;
        }
    }

    void Team::ReleaseEscort()
    {
        if (m_escort < 0 || m_escort >= static_cast<int>(m_agents.size()))
        {
            m_escort = -1;
            return;
        }
        Agent& e = m_agents[static_cast<size_t>(m_escort)];
        m_escort = -1;
        e.escorting = false;
        e.hasRope = false;
        // Back to normal duties from wherever he's standing (usually the street).
        if (const Surface* s = m_world.SurfaceAt(nullptr, e.y, e.x))
        {
            SetStanding(e, *s, e.x);
            e.face = -m_van.dir;
            e.cooldown = 2.0f;
        }
        else
        {
            StartFall(e, 0.0f, 0.0f);
        }
    }

    // ------------------------------------------------------------------
    // The police van
    // ------------------------------------------------------------------

    void Team::UpdateVan(float dt)
    {
        if (!m_van.active)
        {
            return;
        }
        const float sc = m_scale;
        Van& v = m_van;
        v.t += dt;
        switch (v.stage)
        {
        case 0: // driving in, slowing to a stop
        {
            const float dist = (v.stopX - v.x) * v.dir;
            if (dist <= 0.5f)
            {
                v.x = v.stopX;
                v.stage = 1;
                v.t = 0.0f;
                v.speed = 0.0f;
            }
            else
            {
                v.speed = std::min(360.0f * sc, std::max(50.0f * sc, dist * 2.2f));
                v.x += v.dir * std::min(v.speed * dt, dist);
            }
            break;
        }
        case 1: // doors open, waiting for him
            v.door = std::min(1.0f, v.door + dt / 0.5f);
            if (!m_badActive)
            {
                v.stage = 2;
                v.t = 0.0f;
            }
            break;
        case 2: // doors shut
            v.door = std::max(0.0f, v.door - dt / 0.4f);
            if (v.door <= 0.0f && v.t > 0.6f)
            {
                v.stage = 3;
                v.t = 0.0f;
                v.speed = 40.0f * sc;
            }
            break;
        default: // off we go
        {
            v.speed = std::min(520.0f * sc, v.speed + 380.0f * sc * dt);
            v.x += v.dir * v.speed * dt;
            const bool gone = v.dir > 0.0f ? v.x > v.right + 20.0f * sc : v.x < v.left - 20.0f * sc;
            if (gone)
            {
                v.active = false;
                m_badDelay = 4.0f; // the next bad guy isn't far behind
            }
            break;
        }
        }
    }

    void Team::DrawVan(ID2D1DeviceContext* dc)
    {
        if (!m_van.active)
        {
            return;
        }
        const float sc = m_scale;
        const Van& v = m_van;
        ID2D1SolidColorBrush* b = m_brush.Get();
        ID2D1Factory* factory = nullptr;
        dc->GetFactory(&factory);

        // Local coordinates: u runs from the back bumper (0) to the front, up is -y.
        const float len = kVanLength;
        const float boxLen = 104.0f;
        const float boxH = 54.0f;
        const float cabH = 40.0f;
        const float wheelR = 9.0f;
        const float bottom = -wheelR * 0.9f;
        const Matrix3x2F world = Matrix3x2F::Scale(v.dir * sc, sc) * Matrix3x2F::Translation(v.x, v.y);
        // Only on its own monitor: it drives in from (and off past) the screen
        // edge rather than showing up on the screen next door.
        dc->SetTransform(Matrix3x2F::Identity());
        dc->PushAxisAlignedClip(D2D1::RectF(v.left, 0.0f, v.right, static_cast<float>(m_overlay.Height())),
            D2D1_ANTIALIAS_MODE_ALIASED);
        dc->SetTransform(world);

        const D2D1_COLOR_F navy = D2D1::ColorF(0.10f, 0.16f, 0.34f, 1.0f);
        const D2D1_COLOR_F navyDark = D2D1::ColorF(0.05f, 0.08f, 0.18f, 1.0f);
        const D2D1_COLOR_F glass = D2D1::ColorF(0.55f, 0.75f, 0.90f, 1.0f);

        // Shadow on the road.
        b->SetColor(D2D1::ColorF(0, 0, 0, 0.25f));
        dc->FillEllipse(D2D1::Ellipse(P(len * 0.5f, 0.0f), len * 0.55f, 3.0f), b);

        // Cargo box.
        const D2D1_RECT_F box = D2D1::RectF(0.0f, bottom - boxH, boxLen, bottom);
        b->SetColor(navy);
        dc->FillRoundedRectangle(D2D1::RoundedRect(box, 3.0f, 3.0f), b);
        b->SetColor(D2D1::ColorF(0.95f, 0.80f, 0.15f, 1.0f)); // stripe
        dc->FillRectangle(D2D1::RectF(2.0f, bottom - 12.0f, boxLen - 2.0f, bottom - 8.0f), b);
        b->SetColor(navyDark);
        dc->DrawRoundedRectangle(D2D1::RoundedRect(box, 3.0f, 3.0f), b, 1.2f);

        // Cab.
        ComPtr<ID2D1PathGeometry> cab;
        if (factory && SUCCEEDED(factory->CreatePathGeometry(&cab)))
        {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(cab->Open(&sink)))
            {
                sink->BeginFigure(P(boxLen + 2.0f, bottom), D2D1_FIGURE_BEGIN_FILLED);
                const D2D1_POINT_2F pts[] = {
                    P(boxLen + 2.0f, bottom - cabH), P(len - 14.0f, bottom - cabH),
                    P(len - 2.0f, bottom - cabH * 0.45f), P(len, bottom - cabH * 0.4f), P(len, bottom) };
                sink->AddLines(pts, 5);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
            }
            b->SetColor(navy);
            dc->FillGeometry(cab.Get(), b);
            b->SetColor(navyDark);
            dc->DrawGeometry(cab.Get(), b, 1.2f);
        }
        // Windows, headlight, bumper, door line.
        b->SetColor(glass);
        dc->FillRectangle(D2D1::RectF(boxLen + 7.0f, bottom - cabH + 5.0f, len - 18.0f, bottom - cabH * 0.5f), b);
        ComPtr<ID2D1PathGeometry> windshield;
        if (factory && SUCCEEDED(factory->CreatePathGeometry(&windshield)))
        {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(windshield->Open(&sink)))
            {
                sink->BeginFigure(P(len - 15.0f, bottom - cabH + 5.0f), D2D1_FIGURE_BEGIN_FILLED);
                const D2D1_POINT_2F pts[] = { P(len - 5.0f, bottom - cabH * 0.5f), P(len - 15.0f, bottom - cabH * 0.5f) };
                sink->AddLines(pts, 2);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
            }
            dc->FillGeometry(windshield.Get(), b);
        }
        b->SetColor(navyDark);
        dc->DrawLine(P(len - 20.0f, bottom - cabH * 0.5f), P(len - 20.0f, bottom - 3.0f), b, 1.0f);
        b->SetColor(D2D1::ColorF(1.0f, 0.95f, 0.6f, 1.0f));
        dc->FillRectangle(D2D1::RectF(len - 3.0f, bottom - 14.0f, len + 0.5f, bottom - 9.0f), b);
        b->SetColor(D2D1::ColorF(0.25f, 0.25f, 0.28f, 1.0f));
        dc->FillRectangle(D2D1::RectF(len - 6.0f, bottom - 4.0f, len + 1.5f, bottom), b);
        dc->FillRectangle(D2D1::RectF(-1.5f, bottom - 4.0f, 4.0f, bottom), b);

        // Back doors: the opening, and the door swung out behind the van.
        if (v.door > 0.0f)
        {
            b->SetColor(D2D1::ColorF(0.02f, 0.02f, 0.03f, 1.0f));
            dc->FillRectangle(D2D1::RectF(0.5f, bottom - boxH + 3.0f, 7.0f, bottom - 3.0f), b);
            b->SetColor(D2D1::ColorF(0.16f, 0.23f, 0.44f, 1.0f));
            dc->FillRectangle(D2D1::RectF(-24.0f * v.door, bottom - boxH + 2.0f, 0.0f, bottom - 2.0f), b);
            b->SetColor(navyDark);
            dc->DrawRectangle(D2D1::RectF(-24.0f * v.door, bottom - boxH + 2.0f, 0.0f, bottom - 2.0f), b, 1.0f);
        }

        // Wheels.
        for (float u : { 26.0f, len - 28.0f })
        {
            b->SetColor(D2D1::ColorF(0.06f, 0.06f, 0.06f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(P(u, -wheelR), wheelR, wheelR), b);
            b->SetColor(D2D1::ColorF(0.62f, 0.64f, 0.68f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(P(u, -wheelR), 4.0f, 4.0f), b);
        }

        // Flashing light bar on the cab roof: red and blue taking turns.
        const float time = static_cast<float>(GetTickCount64() % 1000000ULL) / 1000.0f;
        const bool redOn = std::fmod(time * 3.0f, 1.0f) < 0.5f;
        const float barL = boxLen + 9.0f, barR = len - 18.0f, barT = bottom - cabH - 6.0f, barB = bottom - cabH;
        const float mid = (barL + barR) * 0.5f;
        b->SetColor(redOn ? D2D1::ColorF(1.0f, 0.15f, 0.12f, 1.0f) : D2D1::ColorF(0.40f, 0.06f, 0.05f, 1.0f));
        dc->FillRectangle(D2D1::RectF(barL, barT, mid, barB), b);
        b->SetColor(!redOn ? D2D1::ColorF(0.20f, 0.45f, 1.0f, 1.0f) : D2D1::ColorF(0.06f, 0.12f, 0.35f, 1.0f));
        dc->FillRectangle(D2D1::RectF(mid, barT, barR, barB), b);
        const D2D1_POINT_2F glowAt = P(redOn ? (barL + mid) * 0.5f : (mid + barR) * 0.5f, (barT + barB) * 0.5f);
        b->SetColor(redOn ? D2D1::ColorF(1.0f, 0.2f, 0.15f, 0.30f) : D2D1::ColorF(0.25f, 0.5f, 1.0f, 0.30f));
        dc->FillEllipse(D2D1::Ellipse(glowAt, 16.0f, 11.0f), b);
        b->SetColor(redOn ? D2D1::ColorF(1.0f, 0.2f, 0.15f, 0.15f) : D2D1::ColorF(0.25f, 0.5f, 1.0f, 0.15f));
        dc->FillEllipse(D2D1::Ellipse(glowAt, 30.0f, 20.0f), b);

        // "SWAT" on the side, drawn unmirrored whichever way the van faces.
        dc->SetTransform(Matrix3x2F::Identity());
        if (m_vanFont)
        {
            const D2D1_POINT_2F c = world.TransformPoint(P(boxLen * 0.5f, bottom - boxH * 0.56f));
            const float w = boxLen * sc;
            const float h = boxH * 0.6f * sc;
            const D2D1_RECT_F r = D2D1::RectF(c.x - w * 0.5f, c.y - h * 0.5f, c.x + w * 0.5f, c.y + h * 0.5f);
            b->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
            dc->DrawText(L"SWAT", 4, m_vanFont.Get(), r, b);
        }
        dc->PopAxisAlignedClip();
        if (factory)
        {
            factory->Release();
        }
    }
}
