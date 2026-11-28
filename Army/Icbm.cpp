// Icbm.cpp - the ICBM launcher: a long 8-axle wheeled transporter-erector-
// launcher (styled on the MZKT-79221) carrying one missile in plain view.
// Loaded, it crawls to a firing spot, lowers its jacks and raises the missile
// upright; after a short countdown the missile is pushed out by gas, lights
// its motor and climbs off the top of the screen. Its warhead comes back down
// anywhere on the screen (Army::FireMissile). Empty, the launcher lowers the
// cradle, lifts its jacks and races off.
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
        constexpr float kHalfLength = 72.0f;
        constexpr float kWheelR = 7.5f;
        const float kAxles[] = { -62.0f, -47.0f, -32.0f, -17.0f, 9.0f, 24.0f, 39.0f, 56.0f };
        constexpr float kHingeX = -66.0f;   // the cradle pivots at the back
        constexpr float kHingeY = -25.0f;
        constexpr float kCradleLength = 104.0f;
        constexpr float kCabFront = kHalfLength;
        constexpr float kCabBack = 47.0f;
        constexpr float kUpright = kPi * 0.5f;

        // 8 times the rocket's blast area: radius 56 * sqrt(8).
        constexpr float kBlastRadius = 158.0f;

        const D2D1_COLOR_F kGreen = D2D1::ColorF(0.30f, 0.36f, 0.22f, 1.0f);
        const D2D1_COLOR_F kGreenDark = D2D1::ColorF(0.19f, 0.23f, 0.13f, 1.0f);
        const D2D1_COLOR_F kGreenLight = D2D1::ColorF(0.42f, 0.48f, 0.30f, 1.0f);
        const D2D1_COLOR_F kGlass = D2D1::ColorF(0.45f, 0.58f, 0.62f, 1.0f);
        const D2D1_COLOR_F kTyre = D2D1::ColorF(0.12f, 0.12f, 0.11f, 1.0f);
        const D2D1_COLOR_F kSteel = D2D1::ColorF(0.55f, 0.56f, 0.52f, 1.0f);
    }

    // ------------------------------------------------------------------
    // The missile itself (also drawn in flight by Army)
    // ------------------------------------------------------------------

    void DrawMissile(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, ID2D1Factory* factory)
    {
        constexpr float L = kMissileLength;
        constexpr float R = kMissileRadius;
        constexpr float noseStart = L - 18.0f;
        // Nozzle.
        const D2D1_POINT_2F nozzle[] = { P(0.5f, -R * 0.7f), P(-4.0f, -R * 0.85f), P(-4.0f, R * 0.85f), P(0.5f, R * 0.7f) };
        if (auto geo = MakePolygon(factory, nozzle, 4))
        {
            b->SetColor(D2D1::ColorF(0.22f, 0.22f, 0.21f, 1.0f));
            dc->FillGeometry(geo.Get(), b);
        }
        // Body: three stages.
        b->SetColor(kGreen);
        dc->FillRectangle(D2D1::RectF(0.0f, -R, noseStart, R), b);
        b->SetColor(kGreenLight);
        dc->FillRectangle(D2D1::RectF(0.0f, -R, noseStart, -R * 0.45f), b); // light catching the top
        // Nose cone.
        const D2D1_POINT_2F nose[] = { P(noseStart, -R), P(noseStart + 9.0f, -R * 0.75f), P(L - 3.0f, -R * 0.32f),
            P(L, 0.0f), P(L - 3.0f, R * 0.32f), P(noseStart + 9.0f, R * 0.75f), P(noseStart, R) };
        if (auto geo = MakePolygon(factory, nose, 7))
        {
            b->SetColor(D2D1::ColorF(0.62f, 0.64f, 0.58f, 1.0f));
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kGreenDark);
            dc->DrawGeometry(geo.Get(), b, 0.7f);
        }
        // Stage joints and outline.
        b->SetColor(kGreenDark);
        for (float x : { 38.0f, 66.0f, noseStart })
        {
            dc->FillRectangle(D2D1::RectF(x - 0.8f, -R, x + 0.8f, R), b);
        }
        dc->DrawRectangle(D2D1::RectF(0.0f, -R, noseStart, R), b, 0.7f);
        // A white stripe and a couple of markings.
        b->SetColor(D2D1::ColorF(0.85f, 0.85f, 0.80f, 1.0f));
        dc->FillRectangle(D2D1::RectF(noseStart - 6.0f, -R, noseStart - 3.5f, R), b);
        dc->FillRectangle(D2D1::RectF(18.0f, -1.0f, 30.0f, 1.0f), b);
    }

    // ------------------------------------------------------------------
    // The launcher
    // ------------------------------------------------------------------

    Icbm::Icbm(Army& army)
        : Vehicle(army)
    {
        const float sc = army.Scale();
        m_dir = Random().Sign();
        m_half = kHalfLength * sc;
        InitLane();
        m_x = m_dir > 0.0f ? -kHalfLength * 1.5f * sc : army.Width() + kHalfLength * 1.5f * sc;
        m_y = army.FloorY(m_x) - m_laneT * 7.0f * sc;
        m_speed = Random().Uniform(22.0f, 28.0f) * sc; // loaded: a slow crawl
        m_v = m_speed;
        // Firing spot: just onto the screen (5-20% of the way in); it turns
        // round and goes back the way it came after firing.
        // Measured on the monitor it comes in on. Each picks its own spot,
        // clear of any other launcher's (spreading further in if it must).
        const D2D1_RECT_F mon = army.MonitorAt(m_dir > 0.0f ? 0.0f : army.Width() - 1.0f);
        const float monW = mon.right - mon.left;
        const float spacing = kHalfLength * 2.0f * sc + 40.0f * sc;
        float bestGap = -1.0f;
        for (int tries = 0; tries < 24; ++tries)
        {
            const float hi = tries < 12 ? 0.2f : 0.45f; // widen the range if it's crowded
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

    Matrix3x2F Icbm::HullTransform() const
    {
        const float sc = m_army.Scale();
        return Matrix3x2F::Scale(m_dir * sc, sc) * Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(m_x, m_y);
    }

    Matrix3x2F Icbm::ErectorTransform() const
    {
        // Cradle space: x along the missile from the hinge, y down when lying flat.
        const float sc = m_army.Scale();
        const D2D1_POINT_2F hinge = HullTransform().TransformPoint(P(kHingeX, kHingeY));
        return Matrix3x2F::Rotation(-m_elevation * 180.0f / kPi) * Matrix3x2F::Scale(m_dir * sc, sc) *
            Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(hinge.x, hinge.y);
    }

    void Icbm::Update(float dt)
    {
        const float sc = m_army.Scale();
        m_stateTime += dt;

        switch (m_state)
        {
        case State::Drive:
        {
            // Ease to a stop at the firing spot.
            const float left = (m_stopX - m_x) * m_dir;
            m_v = std::min(m_speed, std::max(3.0f * sc, left * 0.6f));
            if (left <= 0.5f * sc)
            {
                m_v = 0.0f;
                m_state = State::Deploy;
                m_stateTime = 0.0f;
            }
            break;
        }

        case State::Deploy: // jacks down
            m_jacks = std::min(1.0f, m_jacks + dt / 1.2f);
            if (m_jacks >= 1.0f && m_stateTime > 1.5f)
            {
                m_state = State::Erect;
                m_stateTime = 0.0f;
            }
            break;

        case State::Erect:
        {
            // Slow at the start and end, like a big hydraulic ram.
            const float t = Clamp(m_stateTime / 5.0f, 0.0f, 1.0f);
            m_elevation = kUpright * t * t * (3.0f - 2.0f * t);
            if (t >= 1.0f)
            {
                m_state = State::Countdown;
                m_stateTime = 0.0f;
            }
            break;
        }

        case State::Countdown:
            if (m_stateTime > 1.5f)
            {
                const D2D1_POINT_2F tail = ErectorTransform().TransformPoint(P(0.0f, -kMissileRadius - 1.0f));
                m_army.FireMissile(tail, m_army.PickAnyTarget(tail), kBlastRadius * sc);
                m_loaded = false;
                m_state = State::Launched;
                m_stateTime = 0.0f;
            }
            break;

        case State::Launched:
            if (m_stateTime > 2.0f)
            {
                m_state = State::Stow;
                m_stateTime = 0.0f;
            }
            break;

        case State::Stow:
        {
            const float t = Clamp(m_stateTime / 3.5f, 0.0f, 1.0f);
            m_elevation = kUpright * (1.0f - t * t * (3.0f - 2.0f * t));
            if (t >= 1.0f)
            {
                m_state = State::Retract;
                m_stateTime = 0.0f;
            }
            break;
        }

        case State::Retract:
            m_jacks = std::max(0.0f, m_jacks - dt / 1.0f);
            if (m_jacks <= 0.0f && m_stateTime > 1.3f)
            {
                // Turn round and head back off the side it came in from.
                m_dir = -m_dir;
                m_home = m_dir > 0.0f ? 0 : 1; // its lane for this direction (it eases across)
                m_lane = m_home;
                m_tilt = -m_tilt;
                m_state = State::Leave;
                m_stateTime = 0.0f;
            }
            break;

        case State::Leave:
            // Empty and light: away fast.
            m_v = std::min(m_speed * 4.5f, m_v + 45.0f * sc * dt);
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

    void Icbm::DrawWheel(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float x) const
    {
        const D2D1_POINT_2F c = P(x, -kWheelR);
        b->SetColor(kTyre);
        dc->FillEllipse(D2D1::Ellipse(c, kWheelR, kWheelR), b);
        b->SetColor(kGreenDark);
        dc->FillEllipse(D2D1::Ellipse(c, kWheelR * 0.5f, kWheelR * 0.5f), b);
        // Hub bolts, turning.
        b->SetColor(kSteel);
        const float spin = m_tread / m_army.Scale() / kWheelR;
        for (int k = 0; k < 4; ++k)
        {
            const float a = spin + k * kPi * 0.5f;
            dc->FillEllipse(D2D1::Ellipse(P(c.x + std::cos(a) * 2.2f, c.y + std::sin(a) * 2.2f), 0.7f, 0.7f), b);
        }
        // Tread blocks around the rim.
        b->SetColor(D2D1::ColorF(0.24f, 0.24f, 0.22f, 1.0f));
        for (int k = 0; k < 8; ++k)
        {
            const float a = spin + k * kPi / 4.0f;
            dc->DrawLine(P(c.x + std::cos(a) * (kWheelR - 1.6f), c.y + std::sin(a) * (kWheelR - 1.6f)),
                P(c.x + std::cos(a) * kWheelR, c.y + std::sin(a) * kWheelR), b, 1.0f);
        }
    }

    void Icbm::Draw(ID2D1DeviceContext* dc)
    {
        ID2D1SolidColorBrush* b = m_army.Brush();
        ID2D1Factory* factory = m_army.Factory();
        const float sc = m_army.Scale();
        const Matrix3x2F hull = HullTransform();

        dc->SetTransform(hull);
        // Shadow.
        b->SetColor(D2D1::ColorF(0, 0, 0, 0.28f));
        dc->FillEllipse(D2D1::Ellipse(P(0.0f, 0.0f), kHalfLength + 5.0f, 2.5f), b);

        // Chassis frame and the fenders over the wheels.
        b->SetColor(kGreenDark);
        dc->FillRectangle(D2D1::RectF(-kHalfLength, -18.0f, kHalfLength - 2.0f, -11.0f), b);
        for (float x : kAxles)
        {
            DrawWheel(dc, b, x);
        }
        const D2D1_POINT_2F body[] = { P(-kHalfLength, -15.0f), P(-kHalfLength, -24.0f), P(kCabBack - 1.0f, -24.0f),
            P(kCabBack - 1.0f, -15.0f) };
        if (auto geo = MakePolygon(factory, body, 4))
        {
            b->SetColor(kGreen);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kGreenDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        // Equipment boxes along the side.
        b->SetColor(kGreenLight);
        for (float x : { -40.0f, -12.0f, 16.0f })
        {
            dc->DrawRectangle(D2D1::RectF(x, -22.5f, x + 18.0f, -16.5f), b, 0.7f);
        }

        // Cab at the front: tall and boxy, with a sloped windscreen.
        const D2D1_POINT_2F cab[] = { P(kCabBack, -12.0f), P(kCabBack, -40.0f), P(kCabFront - 7.0f, -40.0f),
            P(kCabFront, -31.0f), P(kCabFront, -12.0f) };
        if (auto geo = MakePolygon(factory, cab, 5))
        {
            b->SetColor(kGreen);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kGreenDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        b->SetColor(kGlass);
        dc->FillRectangle(D2D1::RectF(kCabBack + 3.0f, -37.0f, kCabBack + 12.0f, -30.0f), b);
        const D2D1_POINT_2F windscreen[] = { P(kCabFront - 6.5f, -38.0f), P(kCabFront - 1.5f, -31.5f), P(kCabFront - 6.5f, -31.5f) };
        if (auto geo = MakePolygon(factory, windscreen, 3))
        {
            dc->FillGeometry(geo.Get(), b);
        }
        b->SetColor(kGreenDark);
        for (float y : { -26.0f, -23.0f, -20.0f })
        {
            dc->DrawLine(P(kCabFront - 5.0f, y), P(kCabFront - 0.8f, y), b, 0.7f); // grille
        }
        dc->DrawLine(P(kCabBack + 14.5f, -39.0f), P(kCabBack + 14.5f, -13.0f), b, 0.7f); // door

        // Jacks at the back, lowered to the ground while it fires.
        for (float x : { -kHalfLength + 3.0f, -24.0f })
        {
            const float foot = Lerp(-14.0f, 0.0f, m_jacks);
            b->SetColor(kSteel);
            dc->FillRectangle(D2D1::RectF(x - 1.2f, -18.0f, x + 1.2f, foot), b);
            b->SetColor(kGreenDark);
            dc->FillRectangle(D2D1::RectF(x - 3.5f, foot - 1.5f, x + 3.5f, foot), b);
        }

        // Erector: the ram, the cradle, and the missile on it.
        const Matrix3x2F erector = ErectorTransform();
        if (m_elevation > 0.02f)
        {
            const D2D1_POINT_2F base = hull.TransformPoint(P(-30.0f, -22.0f));
            const D2D1_POINT_2F top = erector.TransformPoint(P(38.0f, 2.0f));
            dc->SetTransform(Matrix3x2F::Identity());
            b->SetColor(kSteel);
            dc->DrawLine(base, top, b, 2.2f * sc, m_army.Round());
            b->SetColor(kGreenDark);
            dc->DrawLine(base, D2D1::Point2F(Lerp(base.x, top.x, 0.55f), Lerp(base.y, top.y, 0.55f)), b, 3.6f * sc, m_army.Round());
        }
        dc->SetTransform(erector);
        b->SetColor(kGreenDark);
        dc->FillRectangle(D2D1::RectF(-3.0f, -1.0f, kCradleLength, 2.5f), b); // cradle beam
        for (float x : { 10.0f, 50.0f, 90.0f })
        {
            dc->FillRectangle(D2D1::RectF(x - 1.5f, -kMissileRadius * 1.4f, x + 1.5f, 0.0f), b); // clamps
        }
        dc->FillEllipse(D2D1::Ellipse(P(0.0f, 0.5f), 3.0f, 3.0f), b); // hinge
        if (m_loaded)
        {
            dc->SetTransform(Matrix3x2F::Translation(0.0f, -kMissileRadius - 1.0f) * erector);
            DrawMissile(dc, b, factory);
            // Clamp straps over the missile.
            dc->SetTransform(erector);
            b->SetColor(kGreenDark);
            for (float x : { 10.0f, 50.0f, 90.0f })
            {
                dc->FillRectangle(D2D1::RectF(x - 1.2f, -kMissileRadius * 2.0f - 1.0f, x + 1.2f, -kMissileRadius * 2.0f + 0.8f), b);
            }
        }

        dc->SetTransform(Matrix3x2F::Identity());
    }
}
