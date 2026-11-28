// Tank.cpp - the tank: drives across the bottom of the screen, stops now and
// then, swings its turret round, elevates the gun and fires a shell at a
// window or a desktop icon within reach (about half way up the screen).
#include "Army.h"

using namespace dd;
using D2D1::Matrix3x2F;

namespace army
{
    namespace
    {
        D2D1_POINT_2F P(float x, float y) { return D2D1::Point2F(x, y); }

        // Tank geometry, at 100% scaling. Local coordinates: x forward, y up
        // is negative, origin on the ground under the middle of the tank.
        constexpr float kHalfLength = 38.0f;
        constexpr float kTrackTop = -13.0f;
        constexpr float kHullTop = -21.0f;
        constexpr float kPivotX = 2.0f;      // turret ring, along the hull
        constexpr float kBarrelLength = 32.0f;
        constexpr float kBarrelRootX = 10.0f; // in turret space
        constexpr float kBarrelRootY = -5.0f;
        constexpr float kMaxElevation = 1.30f; // about 75 degrees
        constexpr float kShellSpeed = 1100.0f;
        constexpr float kBlastRadius = 28.0f;

        const D2D1_COLOR_F kOlive = D2D1::ColorF(0.34f, 0.38f, 0.20f, 1.0f);
        const D2D1_COLOR_F kOliveDark = D2D1::ColorF(0.22f, 0.25f, 0.13f, 1.0f);
        const D2D1_COLOR_F kOliveLight = D2D1::ColorF(0.45f, 0.50f, 0.28f, 1.0f);
    }

    // ------------------------------------------------------------------

    Tank::Tank(Army& army)
        : Vehicle(army)
    {
        const float sc = army.Scale();
        m_dir = Random().Sign();
        m_half = kHalfLength * sc;
        InitLane();
        m_x = m_dir > 0.0f ? -kHalfLength * 2.0f * sc : army.Width() + kHalfLength * 2.0f * sc;
        m_y = army.FloorY(m_x) - m_laneT * 7.0f * sc;
        m_speed = Random().Uniform(50.0f, 70.0f) * sc;
        m_v = m_speed;
        m_turretFace = m_dir;
        m_nextShot = Random().Uniform(1.5f, 3.0f);
    }

    Matrix3x2F Tank::HullTransform() const
    {
        const float sc = m_army.Scale();
        return Matrix3x2F::Scale(m_dir * sc, sc) * Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(m_x, m_y);
    }

    Matrix3x2F Tank::TurretTransform() const
    {
        // The turret sits on the hull's turret ring but can face either way.
        const float sc = m_army.Scale();
        const D2D1_POINT_2F ring = HullTransform().TransformPoint(P(kPivotX, kHullTop));
        return Matrix3x2F::Scale(m_turretFace * sc, sc) * Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(ring.x, ring.y);
    }

    D2D1_POINT_2F Tank::Pivot() const
    {
        return TurretTransform().TransformPoint(P(kBarrelRootX, kBarrelRootY));
    }

    D2D1_POINT_2F Tank::Muzzle() const
    {
        const float len = kBarrelLength - 6.0f * m_recoil;
        return TurretTransform().TransformPoint(P(kBarrelRootX + std::cos(m_elevation) * len,
            kBarrelRootY - std::sin(m_elevation) * len));
    }

    void Tank::Update(float dt)
    {
        const float sc = m_army.Scale();
        m_stateTime += dt;
        m_flash = std::max(0.0f, m_flash - dt);
        m_recoil = std::max(0.0f, m_recoil - dt * 2.5f);

        switch (m_state)
        {
        case State::Drive:
            m_v = std::min(m_speed, m_v + 60.0f * sc * dt);
            m_nextShot -= dt;
            if (m_nextShot <= 0.0f && LeavingSoon())
            {
                m_nextShot = 100.0f; // nearly at the far side: just drive off
            }
            if (m_nextShot <= 0.0f)
            {
                if (m_army.PickTarget(Pivot(), Reach(), m_target))
                {
                    m_state = State::Aim;
                    m_stateTime = 0.0f;
                }
                else
                {
                    m_nextShot = 1.0f; // nothing in range: look again shortly
                }
            }
            break;

        case State::Aim:
        {
            m_v = std::max(0.0f, m_v - 120.0f * sc * dt); // roll to a stop
            // Swing the turret round to face the target, then lay the gun on
            // the angle the shell has to leave at to land on it.
            if (m_stateTime > 5.0f)
            {
                m_state = State::Drive; // couldn't line up: carry on
                m_nextShot = 1.0f;
                break;
            }
            const D2D1_POINT_2F pivot = Pivot();
            // Which way to face is decided from the hull's centre, not the gun's
            // pivot: the pivot jumps when the turret turns, and a target nearly
            // overhead used to make the turret swing back and forth for ever.
            const float face = m_target.x >= m_x ? 1.0f : -1.0f;
            if (face != m_turretFace)
            {
                // Lower the gun, then turn.
                m_elevation = std::max(0.0f, m_elevation - 1.5f * dt);
                if (m_elevation <= 0.05f)
                {
                    m_turretFace = face;
                }
                break;
            }
            const D2D1_POINT_2F v = m_army.LaunchVelocity(pivot, m_target, kShellSpeed * sc);
            const float want = Clamp(std::atan2(-v.y, std::fabs(v.x)) + m_tilt * kPi / 180.0f * m_turretFace,
                0.0f, kMaxElevation);
            const float step = 1.2f * dt;
            m_elevation += Clamp(want - m_elevation, -step, step);
            if (std::fabs(want - m_elevation) < 0.01f && m_v < 3.0f * sc)
            {
                Fire();
            }
            break;
        }

        case State::Recoil:
            if (m_stateTime > 0.9f)
            {
                m_state = State::Drive;
                m_stateTime = 0.0f;
                m_nextShot = Random().Uniform(2.5f, 5.0f);
            }
            break;
        }

        m_v = KeepDistance(m_v, dt); // don't drive into the one ahead
        m_x += m_dir * m_v * dt;
        m_tread += m_v * dt;
        FollowGround(dt, kHalfLength * sc);

        // Smoke from the gun drifts up and fades.
        for (Puff& p : m_puffs)
        {
            p.age += dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            p.vx *= std::exp(-1.5f * dt);
            p.vy = p.vy * std::exp(-1.5f * dt) - 8.0f * sc * dt;
            p.r += 14.0f * sc * dt;
        }
        m_puffs.erase(std::remove_if(m_puffs.begin(), m_puffs.end(), [](const Puff& p) { return p.age >= p.life; }), m_puffs.end());

        // Off the far side of the screen: done.
        const float margin = kHalfLength * 2.5f * sc;
        if ((m_dir > 0.0f && m_x > m_army.Width() + margin) || (m_dir < 0.0f && m_x < -margin))
        {
            m_gone = true;
        }
    }

    bool Tank::LeavingSoon() const
    {
        return NearFarEdge(160.0f * m_army.Scale()); // the last stretch before the far edge
    }

    void Tank::Fire()
    {
        const float sc = m_army.Scale();
        const D2D1_POINT_2F muzzle = Muzzle();
        m_army.FireShell(muzzle, m_target, kShellSpeed * sc, kBlastRadius * sc);
        m_army.PlayFire(0.6f, Random().Uniform(1.3f, 1.5f));
        m_recoil = 1.0f;
        m_flash = 0.09f;
        const float ax = std::cos(m_elevation) * m_turretFace;
        const float ay = -std::sin(m_elevation);
        for (int i = 0; i < 6; ++i)
        {
            Puff p;
            p.x = muzzle.x;
            p.y = muzzle.y;
            const float sp = Random().Uniform(20.0f, 90.0f) * sc;
            p.vx = ax * sp + Random().Uniform(-25.0f, 25.0f) * sc;
            p.vy = ay * sp + Random().Uniform(-25.0f, 15.0f) * sc;
            p.r = Random().Uniform(4.0f, 8.0f) * sc;
            p.age = 0.0f;
            p.life = Random().Uniform(0.8f, 1.6f);
            m_puffs.push_back(p);
        }
        m_state = State::Recoil;
        m_stateTime = 0.0f;
    }

    void Tank::Draw(ID2D1DeviceContext* dc)
    {
        ID2D1SolidColorBrush* b = m_army.Brush();
        ID2D1StrokeStyle* round = m_army.Round();
        ID2D1Factory* factory = m_army.Factory();
        const float sc = m_army.Scale();

        // ---- Hull and tracks.
        dc->SetTransform(HullTransform());
        DrawTracks(dc, b, kHalfLength, m_tread / sc, 6);
        // Hull with a sloped glacis at the front and side skirt.
        const D2D1_POINT_2F hull[] = { P(-kHalfLength + 1.0f, kTrackTop + 1.0f), P(-kHalfLength + 4.0f, kHullTop),
            P(kHalfLength - 10.0f, kHullTop), P(kHalfLength + 1.0f, kTrackTop - 1.0f), P(kHalfLength - 2.0f, kTrackTop + 1.0f) };
        if (auto geo = MakePolygon(factory, hull, 5))
        {
            b->SetColor(kOlive);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kOliveDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        b->SetColor(kOliveDark);
        dc->FillRectangle(D2D1::RectF(-kHalfLength + 2.0f, kTrackTop - 1.5f, kHalfLength - 3.0f, kTrackTop + 1.5f), b);
        b->SetColor(kOliveLight);
        dc->DrawLine(P(-kHalfLength + 5.0f, kHullTop + 1.0f), P(kHalfLength - 11.0f, kHullTop + 1.0f), b, 0.8f);

        // ---- Turret and gun.
        dc->SetTransform(TurretTransform());
        const float len = kBarrelLength - 6.0f * m_recoil;
        const D2D1_POINT_2F root = P(kBarrelRootX, kBarrelRootY);
        const D2D1_POINT_2F tip = P(kBarrelRootX + std::cos(m_elevation) * len, kBarrelRootY - std::sin(m_elevation) * len);
        b->SetColor(kOliveDark);
        dc->DrawLine(root, tip, b, 3.4f, round);
        b->SetColor(kOlive);
        dc->DrawLine(root, tip, b, 2.2f, round);
        // Muzzle brake.
        b->SetColor(kOliveDark);
        const D2D1_POINT_2F brake = P(tip.x - std::cos(m_elevation) * 3.0f, tip.y + std::sin(m_elevation) * 3.0f);
        dc->DrawLine(brake, tip, b, 4.2f, round);
        // Turret body.
        const D2D1_POINT_2F turret[] = { P(-15.0f, 0.0f), P(-12.0f, -9.0f), P(7.0f, -10.0f), P(14.0f, -4.0f), P(13.0f, 0.0f) };
        if (auto geo = MakePolygon(factory, turret, 5))
        {
            b->SetColor(kOlive);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kOliveDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        // Commander's hatch and a white star.
        b->SetColor(kOliveDark);
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(-8.0f, -12.5f, -1.0f, -9.5f), 1.2f, 1.2f), b);
        const D2D1_POINT_2F starC = P(-3.0f, -4.6f);
        D2D1_POINT_2F star[10];
        for (int i = 0; i < 10; ++i)
        {
            const float a = -kPi / 2.0f + i * kPi / 5.0f;
            const float r = (i % 2 == 0) ? 3.0f : 1.25f;
            star[i] = P(starC.x + std::cos(a) * r, starC.y + std::sin(a) * r);
        }
        if (auto geo = MakePolygon(factory, star, 10))
        {
            b->SetColor(D2D1::ColorF(0.92f, 0.92f, 0.88f, 1.0f));
            dc->FillGeometry(geo.Get(), b);
        }

        // ---- Muzzle flash and gun smoke (screen space).
        dc->SetTransform(Matrix3x2F::Identity());
        if (m_flash > 0.0f)
        {
            const D2D1_POINT_2F m = Muzzle();
            const float k = m_flash / 0.09f;
            b->SetColor(D2D1::ColorF(1.0f, 0.85f, 0.35f, 0.55f * k));
            dc->FillEllipse(D2D1::Ellipse(m, 16.0f * sc * k + 4.0f * sc, 11.0f * sc * k + 3.0f * sc), b);
            b->SetColor(D2D1::ColorF(1.0f, 0.98f, 0.85f, 0.95f * k));
            dc->FillEllipse(D2D1::Ellipse(m, 6.0f * sc, 6.0f * sc), b);
        }
        for (const Puff& p : m_puffs)
        {
            const float t = p.age / p.life;
            b->SetColor(D2D1::ColorF(0.55f, 0.53f, 0.50f, 0.45f * (1.0f - t)));
            dc->FillEllipse(D2D1::Ellipse(P(p.x, p.y), p.r, p.r), b);
        }
    }
}
