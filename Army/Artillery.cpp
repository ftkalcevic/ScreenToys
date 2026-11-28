// Artillery.cpp - mobile artillery styled on the ARCHER 155 mm wheeled gun:
// an armoured cab on an articulated 6x6 dump-truck chassis with a long gun
// on the back that travels lying forward over the cab. It drives a little way
// onto the screen (5-20% in, its own spot), digs its spade in and lobs 5
// shells, one every 10 seconds, anywhere on the screen. Then it stows the gun,
// turns round and drives back off the side it came from.
#include "Army.h"

using namespace dd;
using D2D1::Matrix3x2F;

namespace army
{
    namespace
    {
        D2D1_POINT_2F P(float x, float y) { return D2D1::Point2F(x, y); }

        // Geometry at 100% scaling. Vehicle space: x forward, y up is
        // negative, origin on the ground under the middle.
        constexpr float kHalfLength = 48.0f;
        constexpr float kWheelR = 8.5f;
        const float kAxles[] = { -34.0f, -16.0f, 32.0f };
        constexpr float kTrunnionX = -22.0f; // where the gun pivots
        constexpr float kTrunnionY = -41.0f;
        constexpr float kBarrelLength = 66.0f;
        constexpr float kBlastRadius = 40.0f;    // 2x the tank shell's area: 28 * sqrt 2
        constexpr float kShellSpeed = 430.0f;    // slow, so the shell lobs high
        constexpr float kReloadTime = 10.0f;     // seconds between shots
        constexpr float kMaxElevation = 1.30f;   // about 75 degrees

        const D2D1_COLOR_F kGreen = D2D1::ColorF(0.33f, 0.37f, 0.24f, 1.0f);
        const D2D1_COLOR_F kGreenDark = D2D1::ColorF(0.21f, 0.24f, 0.15f, 1.0f);
        const D2D1_COLOR_F kGreenLight = D2D1::ColorF(0.45f, 0.50f, 0.33f, 1.0f);
        const D2D1_COLOR_F kGlass = D2D1::ColorF(0.40f, 0.52f, 0.56f, 1.0f);
        const D2D1_COLOR_F kTyre = D2D1::ColorF(0.12f, 0.12f, 0.11f, 1.0f);
        const D2D1_COLOR_F kSteel = D2D1::ColorF(0.52f, 0.53f, 0.50f, 1.0f);
    }

    Artillery::Artillery(Army& army)
        : Vehicle(army)
    {
        const float sc = army.Scale();
        m_dir = Random().Sign();
        m_half = kHalfLength * sc;
        InitLane();
        m_x = m_dir > 0.0f ? -kHalfLength * 1.6f * sc : army.Width() + kHalfLength * 1.6f * sc;
        m_y = army.FloorY(m_x) - m_laneT * 7.0f * sc;
        m_speed = Random().Uniform(42.0f, 52.0f) * sc;
        m_v = m_speed;

        // Its own parking spot 5-20% onto the monitor it comes in on, clear of
        // anyone else parked there (spreading further in if it must).
        const D2D1_RECT_F mon = army.MonitorAt(m_dir > 0.0f ? 0.0f : army.Width() - 1.0f);
        const float monW = mon.right - mon.left;
        const float spacing = 190.0f * sc;
        float bestGap = -1.0f;
        for (int tries = 0; tries < 24; ++tries)
        {
            const float hi = tries < 12 ? 0.2f : 0.45f;
            const float into = std::max(Random().Uniform(0.05f, hi) * monW, kHalfLength * 1.3f * sc);
            const float x = m_dir > 0.0f ? mon.left + into : mon.right - into;
            const float gap = army.NearestParkSpot(x, m_dir);
            if (gap > bestGap)
            {
                bestGap = gap;
                m_stopX = x;
            }
            if (gap >= spacing)
            {
                break;
            }
        }
    }

    Matrix3x2F Artillery::HullTransform() const
    {
        const float sc = m_army.Scale();
        return Matrix3x2F::Scale(m_dir * sc, sc) * Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(m_x, m_y);
    }

    Matrix3x2F Artillery::GunTransform() const
    {
        const float sc = m_army.Scale();
        const D2D1_POINT_2F trunnion = HullTransform().TransformPoint(P(kTrunnionX, kTrunnionY));
        return Matrix3x2F::Rotation(-m_elevation * 180.0f / kPi) * Matrix3x2F::Scale(m_dir * sc, sc) *
            Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(trunnion.x, trunnion.y);
    }

    D2D1_POINT_2F Artillery::Muzzle() const
    {
        return GunTransform().TransformPoint(P(kBarrelLength - 7.0f * m_recoil, 0.0f));
    }

    void Artillery::PickNextTarget()
    {
        // Anywhere on the screen (usually the window everyone is working on),
        // preferably in front of it, where the gun points.
        const D2D1_POINT_2F from = HullTransform().TransformPoint(P(kTrunnionX, kTrunnionY));
        for (int tries = 0; tries < 6; ++tries)
        {
            D2D1_POINT_2F t{};
            if (m_army.PickTarget(from, Reach(), t, true) && (t.x - from.x) * m_dir > 120.0f * m_army.Scale())
            {
                m_target = t;
                return;
            }
        }
        m_target = m_army.PickAnyTarget(from);
    }

    void Artillery::Update(float dt)
    {
        const float sc = m_army.Scale();
        m_stateTime += dt;
        m_recoil = std::max(0.0f, m_recoil - dt * 1.2f);
        m_flash = std::max(0.0f, m_flash - dt);

        switch (m_state)
        {
        case State::Drive:
        {
            const float left = (m_stopX - m_x) * m_dir;
            m_v = std::min(m_speed, std::max(3.0f * sc, left * 0.8f));
            if (left <= 0.5f * sc)
            {
                m_v = 0.0f;
                m_state = State::Deploy;
                m_stateTime = 0.0f;
            }
            break;
        }

        case State::Deploy: // spade down
            m_spade = std::min(1.0f, m_spade + dt / 1.2f);
            if (m_spade >= 1.0f && m_stateTime > 1.4f)
            {
                PickNextTarget();
                m_state = State::Aim;
                m_stateTime = 0.0f;
            }
            break;

        case State::Aim:
        {
            // Lay the gun on the angle the shell has to leave at (a high lob).
            // A target behind it gets the gun nearly upright.
            const D2D1_POINT_2F muzzle = Muzzle();
            float want = kMaxElevation;
            if ((m_target.x - m_x) * m_dir > 0.0f)
            {
                const D2D1_POINT_2F v = m_army.LaunchVelocity(muzzle, m_target, kShellSpeed * sc);
                want = Clamp(std::atan2(-v.y, std::fabs(v.x)) + m_tilt * kPi / 180.0f, 0.3f, kMaxElevation);
            }
            const float step = 0.5f * dt;
            m_elevation += Clamp(want - m_elevation, -step, step);
            if (std::fabs(want - m_elevation) < 0.01f || m_stateTime > 6.0f)
            {
                // Fire.
                m_army.FireShell(Muzzle(), m_target, kShellSpeed * sc, kBlastRadius * sc);
                m_army.PlayFire(0.9f, Random().Uniform(0.55f, 0.65f)); // a deep boom
                m_recoil = 1.0f;
                m_flash = 0.1f;
                const D2D1_POINT_2F m = Muzzle();
                const D2D1_POINT_2F a = GunTransform().TransformPoint(P(0.0f, 0.0f));
                const float len = std::max(1.0f, std::hypot(m.x - a.x, m.y - a.y));
                const float dx = (m.x - a.x) / len, dy = (m.y - a.y) / len;
                for (int i = 0; i < 12; ++i)
                {
                    m_army.AddSmoke(m.x, m.y, dx * Random().Uniform(30.0f, 140.0f) * sc + Random().Uniform(-30.0f, 30.0f) * sc,
                        dy * Random().Uniform(30.0f, 140.0f) * sc + Random().Uniform(-30.0f, 20.0f) * sc,
                        Random().Uniform(5.0f, 10.0f) * sc, Random().Uniform(1.5f, 3.0f));
                }
                --m_shots;
                m_state = m_shots > 0 ? State::Reload : State::Stow;
                m_stateTime = 0.0f;
            }
            break;
        }

        case State::Reload:
            if (m_stateTime >= kReloadTime - 2.5f) // the last couple of seconds go on laying the gun
            {
                PickNextTarget();
                m_state = State::Aim;
                m_stateTime = 0.0f;
            }
            break;

        case State::Stow:
            if (m_stateTime > 1.5f)
            {
                m_elevation = std::max(0.0f, m_elevation - 0.45f * dt);
                if (m_elevation <= 0.0f)
                {
                    m_spade = std::max(0.0f, m_spade - dt / 1.0f);
                    if (m_spade <= 0.0f)
                    {
                        // Turn round and head back off the side it came in from.
                        m_dir = -m_dir;
                        m_home = m_dir > 0.0f ? 0 : 1;
                        m_lane = m_home;
                        m_tilt = -m_tilt;
                        m_state = State::Leave;
                        m_stateTime = 0.0f;
                    }
                }
            }
            break;

        case State::Leave:
            m_v = std::min(m_speed * 1.6f, m_v + 40.0f * sc * dt);
            break;
        }

        m_v = KeepDistance(m_v, dt); // don't drive into the one ahead
        m_x += m_dir * m_v * dt;
        m_tread += m_v * dt;
        FollowGround(dt, kHalfLength * sc);

        const float margin = kHalfLength * 2.0f * sc;
        if ((m_dir > 0.0f && m_x > m_army.Width() + margin) || (m_dir < 0.0f && m_x < -margin))
        {
            m_gone = true;
        }
    }

    void Artillery::DrawWheel(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float x) const
    {
        const D2D1_POINT_2F c = P(x, -kWheelR);
        b->SetColor(kTyre);
        dc->FillEllipse(D2D1::Ellipse(c, kWheelR, kWheelR), b);
        b->SetColor(kGreenDark);
        dc->FillEllipse(D2D1::Ellipse(c, kWheelR * 0.5f, kWheelR * 0.5f), b);
        const float spin = m_tread / m_army.Scale() / kWheelR;
        b->SetColor(kSteel);
        for (int k = 0; k < 5; ++k)
        {
            const float a = spin + k * 2.0f * kPi / 5.0f;
            dc->FillEllipse(D2D1::Ellipse(P(c.x + std::cos(a) * 2.4f, c.y + std::sin(a) * 2.4f), 0.7f, 0.7f), b);
        }
        // Chunky off-road tread.
        b->SetColor(D2D1::ColorF(0.25f, 0.25f, 0.23f, 1.0f));
        for (int k = 0; k < 10; ++k)
        {
            const float a = spin + k * kPi / 5.0f;
            dc->DrawLine(P(c.x + std::cos(a) * (kWheelR - 2.0f), c.y + std::sin(a) * (kWheelR - 2.0f)),
                P(c.x + std::cos(a) * kWheelR, c.y + std::sin(a) * kWheelR), b, 1.2f);
        }
    }

    void Artillery::Draw(ID2D1DeviceContext* dc)
    {
        ID2D1SolidColorBrush* b = m_army.Brush();
        ID2D1Factory* factory = m_army.Factory();
        const float sc = m_army.Scale();
        const Matrix3x2F hull = HullTransform();

        dc->SetTransform(hull);
        b->SetColor(D2D1::ColorF(0, 0, 0, 0.28f));
        dc->FillEllipse(D2D1::Ellipse(P(0.0f, 0.0f), kHalfLength + 4.0f, 2.5f), b);

        // Spade at the back, dug into the ground while firing.
        {
            const float down = Lerp(-12.0f, 0.0f, m_spade);
            b->SetColor(kSteel);
            dc->DrawLine(P(-kHalfLength + 4.0f, -16.0f), P(-kHalfLength - 2.0f, down - 1.0f), b, 1.6f);
            b->SetColor(kGreenDark);
            const D2D1_POINT_2F blade[] = { P(-kHalfLength - 6.0f, down - 4.0f), P(-kHalfLength + 1.0f, down - 4.0f),
                P(-kHalfLength - 1.0f, down), P(-kHalfLength - 5.0f, down) };
            if (auto geo = MakePolygon(factory, blade, 4))
            {
                dc->FillGeometry(geo.Get(), b);
            }
        }

        // Chassis frame and wheels.
        b->SetColor(kGreenDark);
        dc->FillRectangle(D2D1::RectF(-kHalfLength + 2.0f, -17.0f, kHalfLength - 4.0f, -11.0f), b);
        for (float x : kAxles)
        {
            DrawWheel(dc, b, x);
        }

        // Rear body: the armoured gun module.
        const D2D1_POINT_2F body[] = { P(-kHalfLength + 2.0f, -15.0f), P(-kHalfLength + 2.0f, -28.0f),
            P(-kHalfLength + 9.0f, -35.0f), P(6.0f, -35.0f), P(9.0f, -15.0f) };
        if (auto geo = MakePolygon(factory, body, 5))
        {
            b->SetColor(kGreen);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kGreenDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        b->SetColor(kGreenLight);
        dc->DrawLine(P(-kHalfLength + 6.0f, -25.0f), P(4.0f, -25.0f), b, 0.7f);
        b->SetColor(kGreenDark);
        dc->DrawRectangle(D2D1::RectF(-30.0f, -31.0f, -14.0f, -19.0f), b, 0.7f); // ammunition hatch
        // Articulation joint.
        dc->FillRectangle(D2D1::RectF(9.0f, -22.0f, 15.0f, -14.0f), b);

        // Armoured cab at the front.
        const D2D1_POINT_2F cab[] = { P(14.0f, -13.0f), P(14.0f, -37.0f), P(36.0f, -37.0f), P(kHalfLength, -27.0f),
            P(kHalfLength, -13.0f) };
        if (auto geo = MakePolygon(factory, cab, 5))
        {
            b->SetColor(kGreen);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kGreenDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        b->SetColor(kGlass);
        dc->FillRectangle(D2D1::RectF(18.0f, -33.0f, 28.0f, -29.0f), b); // small armoured windows
        const D2D1_POINT_2F windscreen[] = { P(37.0f, -35.5f), P(kHalfLength - 2.5f, -28.0f), P(37.0f, -28.0f) };
        if (auto geo = MakePolygon(factory, windscreen, 3))
        {
            dc->FillGeometry(geo.Get(), b);
        }
        // Travel lock on the cab roof that the barrel rests in.
        b->SetColor(kGreenDark);
        dc->FillRectangle(D2D1::RectF(29.0f, -42.0f, 31.5f, -37.0f), b);

        // Gun cradle on the gun module.
        const D2D1_POINT_2F mount[] = { P(kTrunnionX - 12.0f, -35.0f), P(kTrunnionX - 8.0f, -44.0f),
            P(kTrunnionX + 8.0f, -44.0f), P(kTrunnionX + 12.0f, -35.0f) };
        if (auto geo = MakePolygon(factory, mount, 4))
        {
            b->SetColor(kGreen);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kGreenDark);
            dc->DrawGeometry(geo.Get(), b, 0.8f);
        }

        // The barrel (sliding back when it fires), with the muzzle brake.
        dc->SetTransform(GunTransform());
        const float back = 7.0f * m_recoil;
        b->SetColor(kGreen);
        dc->FillRectangle(D2D1::RectF(-10.0f - back, -2.6f, 12.0f - back, 2.6f), b); // recoil sleeve
        b->SetColor(kGreenDark);
        dc->FillRectangle(D2D1::RectF(12.0f - back, -1.5f, kBarrelLength - 4.0f - back, 1.5f), b);
        dc->FillRectangle(D2D1::RectF(kBarrelLength - 4.0f - back, -2.4f, kBarrelLength - back, 2.4f), b);
        dc->FillEllipse(D2D1::Ellipse(P(0.0f, 0.0f), 3.2f, 3.2f), b); // trunnion
        if (m_flash > 0.0f)
        {
            const float k = m_flash / 0.1f;
            b->SetColor(D2D1::ColorF(1.0f, 0.75f, 0.25f, 0.9f * k));
            dc->FillEllipse(D2D1::Ellipse(P(kBarrelLength - back + 9.0f, 0.0f), 11.0f, 5.0f), b);
            b->SetColor(D2D1::ColorF(1.0f, 0.97f, 0.8f, k));
            dc->FillEllipse(D2D1::Ellipse(P(kBarrelLength - back + 4.0f, 0.0f), 5.0f, 2.6f), b);
        }

        (void)sc;
        dc->SetTransform(Matrix3x2F::Identity());
    }
}
