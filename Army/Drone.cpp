// Drone.cpp - a drone styled on the MQ-9 Reaper: long thin wings, a bulged
// nose, a V tail and a pusher propeller. It flies fast across the sky, fires
// its one missile at a target early in the pass (anywhere on the screen,
// usually the window everyone is concentrating on) and keeps going off the
// far side.
#include "Army.h"

using namespace dd;
using D2D1::Matrix3x2F;

namespace army
{
    namespace
    {
        D2D1_POINT_2F P(float x, float y) { return D2D1::Point2F(x, y); }

        constexpr float kSize = 1.25f;      // drawing scale on top of the DPI scale
        constexpr float kHalfLength = 30.0f; // unscaled body half length
        constexpr float kBlastRadius = 56.0f; // like an MLRS rocket: 4x a tank shell's damage

        const D2D1_COLOR_F kGrey = D2D1::ColorF(0.60f, 0.62f, 0.64f, 1.0f);
        const D2D1_COLOR_F kGreyDark = D2D1::ColorF(0.38f, 0.40f, 0.42f, 1.0f);
        const D2D1_COLOR_F kGreyLight = D2D1::ColorF(0.74f, 0.76f, 0.78f, 1.0f);
    }

    Drone::Drone(Army& army)
        : Vehicle(army)
    {
        const float sc = army.Scale();
        m_dir = Random().Sign();
        m_half = kHalfLength * kSize * sc;
        m_x = m_dir > 0.0f ? -m_half * 2.0f : army.Width() + m_half * 2.0f;
        // Up in the sky over the monitor it comes in on.
        const D2D1_RECT_F mon = army.MonitorAt(m_dir > 0.0f ? 0.0f : army.Width() - 1.0f);
        const float monW = mon.right - mon.left, monH = mon.bottom - mon.top;
        m_y = mon.top + Random().Uniform(0.08f, 0.2f) * monH;
        m_speed = Random().Uniform(220.0f, 270.0f) * sc;
        // Fires early: 10-25% into the screen.
        const float into = Random().Uniform(0.1f, 0.25f) * monW;
        m_fireX = m_dir > 0.0f ? mon.left + into : mon.right - into;
        m_prop = Random().Uniform(0.0f, 6.0f);
    }

    Matrix3x2F Drone::BodyTransform() const
    {
        const float sc = m_army.Scale() * kSize;
        const float bob = std::sin(m_time * 1.7f) * 3.0f * m_army.Scale();
        const float roll = std::sin(m_time * 1.1f) * 1.5f; // gentle pitch wobble, degrees
        return Matrix3x2F::Scale(m_dir * sc, sc) * Matrix3x2F::Rotation(roll) * Matrix3x2F::Translation(m_x, m_y + bob);
    }

    void Drone::Fire()
    {
        // Prefer something ahead of it, so the missile doesn't have to turn back.
        const D2D1_POINT_2F from = BodyTransform().TransformPoint(P(2.0f, 5.0f));
        D2D1_POINT_2F target{};
        bool found = false;
        for (int tries = 0; tries < 6 && !found; ++tries)
        {
            D2D1_POINT_2F t{};
            if (m_army.PickTarget(from, Reach(), t, true) && (t.x - from.x) * m_dir > 60.0f * m_army.Scale())
            {
                target = t;
                found = true;
            }
        }
        if (!found)
        {
            target = m_army.PickAnyTarget(from);
        }
        // Drops away forward and a little down, then streaks onto the target.
        const float angle = m_dir > 0.0f ? -0.25f : kPi + 0.25f;
        m_army.FireRocket(from, angle, target, kBlastRadius * m_army.Scale());
        m_loaded = false;
    }

    void Drone::Update(float dt)
    {
        m_time += dt;
        m_prop += dt * 60.0f;
        m_x += m_dir * m_speed * dt;
        if (m_loaded && (m_x - m_fireX) * m_dir >= 0.0f)
        {
            Fire();
        }
        const float margin = m_half * 3.0f;
        if ((m_dir > 0.0f && m_x > m_army.Width() + margin) || (m_dir < 0.0f && m_x < -margin))
        {
            m_gone = true;
        }
    }

    void Drone::Draw(ID2D1DeviceContext* dc)
    {
        ID2D1SolidColorBrush* b = m_army.Brush();
        ID2D1Factory* factory = m_army.Factory();
        dc->SetTransform(BodyTransform());

        // Pusher propeller, a blur at the tail.
        b->SetColor(D2D1::ColorF(0.2f, 0.2f, 0.2f, 0.35f));
        dc->FillEllipse(D2D1::Ellipse(P(-28.0f, 0.0f), 1.3f, 7.5f), b);
        b->SetColor(D2D1::ColorF(0.15f, 0.15f, 0.15f, 0.9f));
        const float blade = std::sin(m_prop) * 7.0f;
        dc->DrawLine(P(-28.0f, -blade), P(-28.0f, blade), b, 0.9f);

        // V tail (one fin up, one down below).
        const D2D1_POINT_2F upper[] = { P(-15.0f, -2.0f), P(-25.0f, -12.5f), P(-22.0f, -12.5f), P(-12.0f, -2.5f) };
        const D2D1_POINT_2F lower[] = { P(-17.0f, 1.5f), P(-24.0f, 8.5f), P(-21.5f, 8.5f), P(-13.0f, 2.0f) };
        for (const D2D1_POINT_2F* fin : { upper, lower })
        {
            if (auto geo = MakePolygon(factory, fin, 4))
            {
                b->SetColor(kGreyDark);
                dc->FillGeometry(geo.Get(), b);
            }
        }

        // Fuselage with the bulged satellite-dish nose.
        const D2D1_POINT_2F body[] = { P(-26.0f, -1.2f), P(-10.0f, -2.8f), P(10.0f, -3.2f), P(17.0f, -6.5f),
            P(24.0f, -6.5f), P(29.5f, -2.5f), P(30.0f, 0.5f), P(26.0f, 2.8f), P(10.0f, 3.0f), P(-10.0f, 2.4f),
            P(-26.0f, 1.2f) };
        if (auto geo = MakePolygon(factory, body, 11))
        {
            b->SetColor(kGrey);
            dc->FillGeometry(geo.Get(), b);
            b->SetColor(kGreyDark);
            dc->DrawGeometry(geo.Get(), b, 0.6f);
        }
        b->SetColor(kGreyLight);
        dc->DrawLine(P(-20.0f, -1.2f), P(16.0f, -2.6f), b, 0.7f); // light along the top

        // Camera ball under the nose.
        b->SetColor(kGreyDark);
        dc->FillEllipse(D2D1::Ellipse(P(21.0f, 4.0f), 2.8f, 2.6f), b);
        b->SetColor(D2D1::ColorF(0.1f, 0.12f, 0.16f, 1.0f));
        dc->FillEllipse(D2D1::Ellipse(P(22.3f, 4.3f), 1.1f, 1.1f), b);

        // The wing, seen edge on, with the missile on its pylon.
        b->SetColor(kGreyDark);
        dc->FillEllipse(D2D1::Ellipse(P(1.0f, -0.8f), 10.0f, 1.6f), b);
        if (m_loaded)
        {
            dc->DrawLine(P(2.0f, 0.5f), P(2.0f, 3.6f), b, 1.0f);
            b->SetColor(D2D1::ColorF(0.82f, 0.82f, 0.78f, 1.0f));
            dc->FillRectangle(D2D1::RectF(-4.0f, 3.6f, 7.0f, 5.4f), b);
            dc->FillEllipse(D2D1::Ellipse(P(7.0f, 4.5f), 1.6f, 0.9f), b);
            b->SetColor(kGreyDark);
            dc->DrawLine(P(-4.0f, 3.0f), P(-2.5f, 4.0f), b, 0.7f);
            dc->DrawLine(P(-4.0f, 6.0f), P(-2.5f, 5.0f), b, 0.7f);
        }

        dc->SetTransform(Matrix3x2F::Identity());
    }
}
