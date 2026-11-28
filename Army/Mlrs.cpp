// Mlrs.cpp - the rocket launcher (a tracked multiple rocket launcher): drives
// to a firing spot, raises its launcher pod, fires a burst of 3 rockets half a
// second apart, lowers the pod and moves on. It carries 12 rockets; once
// they're gone it drives off the screen. Reaches 75% of the way up.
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
        constexpr float kHalfLength = 44.0f;
        constexpr float kDeckY = -20.0f;
        constexpr float kPodLength = 46.0f;
        constexpr float kPodHeight = 15.0f;
        constexpr float kPivotRear = -40.0f;  // pod hinge when it points forward
        constexpr float kPivotFront = 8.0f;   // pod hinge when it's swung round to point back
        constexpr float kMaxElevation = 1.05f; // about 60 degrees
        constexpr float kBlastRadius = 56.0f;   // twice the tank shell's radius: 4x the area and damage
        constexpr float kBurstGap = 0.5f;      // seconds between rockets in a burst

        const D2D1_COLOR_F kOlive = D2D1::ColorF(0.34f, 0.38f, 0.20f, 1.0f);
        const D2D1_COLOR_F kOliveDark = D2D1::ColorF(0.22f, 0.25f, 0.13f, 1.0f);
        const D2D1_COLOR_F kOliveLight = D2D1::ColorF(0.45f, 0.50f, 0.28f, 1.0f);
        const D2D1_COLOR_F kGlass = D2D1::ColorF(0.45f, 0.58f, 0.62f, 1.0f);
    }

    Mlrs::Mlrs(Army& army)
        : Vehicle(army)
    {
        const float sc = army.Scale();
        m_dir = Random().Sign();
        m_half = kHalfLength * sc;
        InitLane();
        m_x = m_dir > 0.0f ? -kHalfLength * 2.0f * sc : army.Width() + kHalfLength * 2.0f * sc;
        m_y = army.FloorY(m_x) - m_laneT * 7.0f * sc;
        m_speed = Random().Uniform(50.0f, 65.0f) * sc;
        m_v = m_speed;
        m_podFace = m_dir;
        // Long range: it stops to fire soon after it comes onto the screen
        // (5-15% into the monitor it enters on).
        const D2D1_RECT_F mon = army.MonitorAt(m_dir > 0.0f ? 0.0f : army.Width() - 1.0f);
        const float into = std::max(Random().Uniform(0.05f, 0.15f) * (mon.right - mon.left), kHalfLength * 1.4f * sc);
        m_stopX = m_dir > 0.0f ? mon.left + into : mon.right - into;
    }

    void Mlrs::PickStop()
    {
        // Move on a bit, but stay clear of the far edge while there are rockets left.
        const float sc = m_army.Scale();
        const float w = m_army.Width();
        const float limit = m_dir > 0.0f ? w - 200.0f * sc : 200.0f * sc;
        float stop = m_x + m_dir * Random().Uniform(140.0f, 320.0f) * sc;
        if ((stop - limit) * m_dir > 0.0f)
        {
            stop = ((m_x - limit) * m_dir > 0.0f) ? m_x : limit; // already there: fire from here
        }
        m_stopX = stop;
    }

    Matrix3x2F Mlrs::HullTransform() const
    {
        const float sc = m_army.Scale();
        return Matrix3x2F::Scale(m_dir * sc, sc) * Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(m_x, m_y);
    }

    Matrix3x2F Mlrs::PodTransform() const
    {
        // The pod hinges at the back of the deck when it points forward, or at
        // the front of the deck when it's swung round to point backward.
        const float sc = m_army.Scale();
        const float pivotX = (m_podFace == m_dir) ? kPivotRear : kPivotFront;
        const D2D1_POINT_2F hinge = HullTransform().TransformPoint(P(pivotX, kDeckY - 1.0f));
        const float kick = 0.03f * m_kick * std::sin(m_kick * 30.0f);
        return Matrix3x2F::Rotation(-(m_elevation + kick) * 180.0f / kPi) * Matrix3x2F::Scale(m_podFace * sc, sc) *
            Matrix3x2F::Rotation(m_tilt) * Matrix3x2F::Translation(hinge.x, hinge.y);
    }

    D2D1_POINT_2F Mlrs::LaunchPoint() const
    {
        return PodTransform().TransformPoint(P(kPodLength, -kPodHeight * 0.5f));
    }

    float Mlrs::PodAngle() const
    {
        const Matrix3x2F m = PodTransform();
        const D2D1_POINT_2F a = m.TransformPoint(P(0.0f, 0.0f));
        const D2D1_POINT_2F b = m.TransformPoint(P(1.0f, 0.0f));
        return std::atan2(-(b.y - a.y), b.x - a.x);
    }

    void Mlrs::Update(float dt)
    {
        const float sc = m_army.Scale();
        m_stateTime += dt;
        m_kick = std::max(0.0f, m_kick - dt * 3.0f);

        switch (m_state)
        {
        case State::Drive:
        {
            m_v = std::min(m_speed, m_v + 50.0f * sc * dt);
            const bool reached = (m_x - m_stopX) * m_dir >= 0.0f;
            if (reached)
            {
                if (m_army.PickTarget(LaunchPoint(), Reach(), m_target))
                {
                    m_state = State::Raise;
                    m_stateTime = 0.0f;
                }
                else if (NearFarEdge(220.0f * sc))
                {
                    m_state = State::Leave; // nothing in reach and nearly off: go
                }
                else
                {
                    PickStop(); // nothing to hit from here: move on
                }
            }
            break;
        }

        case State::Raise:
        {
            m_v = std::max(0.0f, m_v - 110.0f * sc * dt);
            if (m_stateTime > 8.0f)
            {
                m_state = State::Lower; // couldn't line up
                m_stateTime = 0.0f;
                break;
            }
            const float face = m_target.x >= m_x ? 1.0f : -1.0f;
            if (face != m_podFace)
            {
                // Swing round: lower first, then turn.
                m_elevation = std::max(0.0f, m_elevation - 0.9f * dt);
                if (m_elevation <= 0.01f)
                {
                    m_podFace = face;
                }
                break;
            }
            const D2D1_POINT_2F from = LaunchPoint();
            const float up = from.y - m_target.y;
            const float want = Clamp(std::atan2(up, std::fabs(m_target.x - from.x)) + 0.45f, 0.5f, kMaxElevation);
            const float step = 0.7f * dt;
            m_elevation += Clamp(want - m_elevation, -step, step);
            if (std::fabs(want - m_elevation) < 0.01f && m_v < 3.0f * sc)
            {
                m_state = State::Fire;
                m_stateTime = 0.0f;
                m_burstLeft = std::min(3, m_rockets);
                m_fireTimer = 0.25f;
            }
            else if (m_stateTime > 6.0f)
            {
                m_state = State::Lower; // couldn't line up
                m_stateTime = 0.0f;
            }
            break;
        }

        case State::Fire:
            m_fireTimer -= dt;
            if (m_fireTimer <= 0.0f)
            {
                if (m_burstLeft > 0)
                {
                    // First rocket at the chosen target, the others at
                    // targets nearby on the same side.
                    D2D1_POINT_2F target = m_target;
                    if (m_burstLeft < std::min(3, m_rockets + (3 - m_burstLeft)))
                    {
                        D2D1_POINT_2F other{};
                        if (m_army.PickTarget(LaunchPoint(), Reach(), other) && (other.x - m_x) * m_podFace > 0.0f)
                        {
                            target = other;
                        }
                        else
                        {
                            target.x += Random().Uniform(-50.0f, 50.0f) * sc;
                            target.y += Random().Uniform(-30.0f, 30.0f) * sc;
                        }
                    }
                    m_army.FireRocket(LaunchPoint(), PodAngle(), target, kBlastRadius * sc);
                    --m_rockets;
                    --m_burstLeft;
                    m_kick = 1.0f;
                    m_fireTimer = kBurstGap;
                }
                else
                {
                    m_state = State::Lower;
                    m_stateTime = 0.0f;
                }
            }
            break;

        case State::Lower:
            m_elevation = std::max(0.0f, m_elevation - 0.8f * dt);
            if (m_elevation <= 0.0f)
            {
                m_stateTime = 0.0f;
                if (m_rockets > 0)
                {
                    PickStop();
                    m_state = State::Drive;
                }
                else
                {
                    m_state = State::Leave; // empty: off we go
                }
            }
            break;

        case State::Leave:
            if (m_podFace != m_dir)
            {
                m_podFace = m_dir; // stow the pod facing forward (it's flat on the deck)
            }
            m_v = std::min(m_speed * 3.0f, m_v + 120.0f * sc * dt); // empty and light: floor it
            break;
        }

        m_v = KeepDistance(m_v, dt); // don't drive into the one ahead
        m_x += m_dir * m_v * dt;
        m_tread += m_v * dt;
        FollowGround(dt, kHalfLength * sc);

        const float margin = kHalfLength * 2.5f * sc;
        if ((m_dir > 0.0f && m_x > m_army.Width() + margin) || (m_dir < 0.0f && m_x < -margin))
        {
            m_gone = true;
        }
    }

    void Mlrs::Draw(ID2D1DeviceContext* dc)
    {
        ID2D1SolidColorBrush* b = m_army.Brush();
        ID2D1Factory* factory = m_army.Factory();
        const float sc = m_army.Scale();

        // ---- Chassis, tracks and cab.
        dc->SetTransform(HullTransform());
        DrawTracks(dc, b, kHalfLength, m_tread / sc, 7);
        const D2D1_POINT_2F hull[] = { P(-kHalfLength + 1.0f, -12.0f), P(-kHalfLength + 2.0f, kDeckY),
            P(16.0f, kDeckY), P(16.0f, -12.0f) };
        if (auto geo = MakePolygon(factory, hull, 4))
        {
            b->SetColor(kOlive);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kOliveDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        const D2D1_POINT_2F cab[] = { P(15.0f, -12.0f), P(15.0f, -32.0f), P(35.0f, -32.0f),
            P(kHalfLength + 1.0f, -22.0f), P(kHalfLength + 1.0f, -12.0f) };
        if (auto geo = MakePolygon(factory, cab, 5))
        {
            b->SetColor(kOlive);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kOliveDark);
            dc->DrawGeometry(geo.Get(), b, 0.9f);
        }
        b->SetColor(kGlass);
        dc->FillRectangle(D2D1::RectF(20.0f, -29.5f, 31.0f, -24.0f), b);
        const D2D1_POINT_2F windscreen[] = { P(35.5f, -30.0f), P(41.5f, -23.5f), P(35.5f, -23.5f) };
        if (auto geo = MakePolygon(factory, windscreen, 3))
        {
            dc->FillGeometry(geo.Get(), b);
        }
        b->SetColor(kOliveDark);
        dc->FillRectangle(D2D1::RectF(-kHalfLength + 2.0f, -13.5f, kHalfLength - 1.0f, -10.5f), b); // skirt
        b->SetColor(kOliveLight);
        dc->DrawLine(P(-kHalfLength + 4.0f, kDeckY + 1.0f), P(14.0f, kDeckY + 1.0f), b, 0.8f);

        // Lifting ram from the deck to the underside of the pod.
        const Matrix3x2F pod = PodTransform();
        const Matrix3x2F hullM = HullTransform();
        if (m_elevation > 0.02f)
        {
            const float baseX = (m_podFace == m_dir) ? -18.0f : -14.0f;
            const D2D1_POINT_2F base = hullM.TransformPoint(P(baseX, kDeckY));
            const D2D1_POINT_2F top = pod.TransformPoint(P(kPodLength * 0.5f, 0.0f));
            dc->SetTransform(Matrix3x2F::Identity());
            b->SetColor(D2D1::ColorF(0.55f, 0.56f, 0.52f, 1.0f));
            dc->DrawLine(base, top, b, 2.0f * sc, m_army.Round());
            b->SetColor(kOliveDark);
            dc->DrawLine(base, D2D1::Point2F(Lerp(base.x, top.x, 0.5f), Lerp(base.y, top.y, 0.5f)), b, 3.0f * sc, m_army.Round());
        }

        // ---- Launcher pod (a box of rocket tubes).
        dc->SetTransform(pod);
        const D2D1_RECT_F box = D2D1::RectF(0.0f, -kPodHeight, kPodLength, 0.0f);
        b->SetColor(kOlive);
        dc->FillRectangle(box, b);
        b->SetColor(kOliveDark);
        dc->DrawRectangle(box, b, 0.9f);
        dc->DrawLine(P(4.0f, -kPodHeight * 0.5f), P(kPodLength - 4.0f, -kPodHeight * 0.5f), b, 0.6f);
        for (float x : { 12.0f, 23.0f, 34.0f })
        {
            dc->DrawLine(P(x, -kPodHeight), P(x, 0.0f), b, 0.6f); // panel lines
        }
        // Tube ends on the front face.
        b->SetColor(D2D1::ColorF(0.10f, 0.10f, 0.09f, 1.0f));
        dc->FillRectangle(D2D1::RectF(kPodLength - 2.0f, -kPodHeight + 1.0f, kPodLength, -1.0f), b);
        b->SetColor(D2D1::ColorF(0.55f, 0.55f, 0.50f, 1.0f));
        for (int i = 0; i < 3; ++i)
        {
            dc->FillEllipse(D2D1::Ellipse(P(kPodLength - 1.0f, -kPodHeight + 3.0f + i * 4.5f), 0.9f, 1.6f), b);
        }

        dc->SetTransform(Matrix3x2F::Identity());
    }
}
