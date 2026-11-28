// Vehicle.cpp - pieces every vehicle shares: following the ground (and the
// rubble heap), tracks and road wheels, and a polygon helper for drawing.
#include "Army.h"

using namespace dd;

namespace army
{
    namespace
    {
        D2D1_POINT_2F P(float x, float y) { return D2D1::Point2F(x, y); }
    }

    ComPtr<ID2D1PathGeometry> MakePolygon(ID2D1Factory* factory, const D2D1_POINT_2F* pts, int count)
    {
        ComPtr<ID2D1PathGeometry> geo;
        if (!factory || count < 3 || FAILED(factory->CreatePathGeometry(&geo)))
        {
            return nullptr;
        }
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(geo->Open(&sink)))
        {
            sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLines(pts + 1, static_cast<UINT32>(count - 1));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
        }
        return geo;
    }

    void DrawTracks(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* b, float halfLength, float tread, int wheels)
    {
        constexpr float kTrackTop = -13.0f;
        // Shadow.
        b->SetColor(D2D1::ColorF(0, 0, 0, 0.28f));
        dc->FillEllipse(D2D1::Ellipse(P(0.0f, 0.0f), halfLength + 4.0f, 2.5f), b);
        // Track run.
        b->SetColor(D2D1::ColorF(0.16f, 0.16f, 0.15f, 1.0f));
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(-halfLength, kTrackTop, halfLength, 0.0f), 6.5f, 6.5f), b);
        // Track links moving along the top and bottom runs.
        b->SetColor(D2D1::ColorF(0.30f, 0.30f, 0.28f, 1.0f));
        const float link = 5.0f;
        const float shift = std::fmod(tread, link);
        for (float x = -halfLength + 5.0f - shift; x < halfLength - 5.0f; x += link)
        {
            if (x > -halfLength + 4.0f)
            {
                dc->DrawLine(P(x, kTrackTop + 0.6f), P(x, kTrackTop + 2.2f), b, 1.0f);
            }
        }
        for (float x = halfLength - 5.0f + shift; x > -halfLength + 5.0f; x -= link)
        {
            if (x < halfLength - 4.0f)
            {
                dc->DrawLine(P(x, -2.2f), P(x, -0.6f), b, 1.0f);
            }
        }
        // Road wheels, turning.
        const float wheelR = 4.4f;
        const float spin = tread / wheelR;
        for (int i = 0; i < wheels; ++i)
        {
            const float wx = -halfLength + 9.0f + i * ((2.0f * halfLength - 18.0f) / std::max(1, wheels - 1));
            const D2D1_POINT_2F c = P(wx, kTrackTop * 0.5f);
            b->SetColor(D2D1::ColorF(0.30f, 0.30f, 0.28f, 1.0f));
            dc->FillEllipse(D2D1::Ellipse(c, wheelR, wheelR), b);
            b->SetColor(D2D1::ColorF(0.12f, 0.12f, 0.11f, 1.0f));
            for (int k = 0; k < 3; ++k)
            {
                const float a = spin + k * kPi / 3.0f;
                dc->DrawLine(P(c.x - std::cos(a) * wheelR * 0.8f, c.y - std::sin(a) * wheelR * 0.8f),
                    P(c.x + std::cos(a) * wheelR * 0.8f, c.y + std::sin(a) * wheelR * 0.8f), b, 0.8f);
            }
        }
    }

    void Vehicle::FollowGround(float dt, float halfLength)
    {
        // The far lane sits a little higher up, as if further away.
        m_laneT += Clamp(static_cast<float>(m_lane) - m_laneT, -1.6f * dt, 1.6f * dt);
        const float target = m_army.FloorY(m_x) - m_laneT * 7.0f * m_army.Scale();
        m_y += (target - m_y) * std::min(1.0f, dt * 10.0f);
        // Level on the floor (only a step between monitors tips it a little).
        const float front = m_army.FloorY(m_x + m_dir * halfLength);
        const float back = m_army.FloorY(m_x - m_dir * halfLength);
        const float slope = std::atan2(front - back, 2.0f * halfLength) * 180.0f / kPi * m_dir;
        m_tilt += (Clamp(slope, -12.0f, 12.0f) - m_tilt) * std::min(1.0f, dt * 6.0f);
    }

    void Vehicle::InitLane()
    {
        m_home = m_dir > 0.0f ? 0 : 1;
        m_lane = m_home;
        m_laneT = static_cast<float>(m_lane);
    }

    float Vehicle::KeepDistance(float speed, float dt)
    {
        const float sc = m_army.Scale();
        if (speed > 0.0f)
        {
            // Catching up with someone in this lane: pull out and overtake.
            // After waiting a couple of seconds, oncoming traffic doesn't stop
            // it (they pass through each other, as before there were lanes).
            const bool impatient = m_waiting > 2.0f;
            if (m_army.ClearanceAhead(*this, m_lane) < 70.0f * sc && m_army.LaneClear(*this, 1 - m_lane, impatient))
            {
                m_lane = 1 - m_lane;
            }
            // Past them: back into the home lane.
            else if (m_lane != m_home && m_army.LaneClear(*this, m_home) && m_army.ClearanceAhead(*this, m_home) > 90.0f * sc)
            {
                m_lane = m_home;
            }
        }
        const float gap = m_army.ClearanceAhead(*this, m_lane) - 18.0f * sc;
        const float allowed = Clamp(std::min(speed, gap * 2.0f), 0.0f, speed);
        m_waiting = (allowed < speed * 0.5f) ? m_waiting + dt : 0.0f;
        return allowed;
    }

    bool Vehicle::NearFarEdge(float distance) const
    {
        const float left = m_dir > 0.0f ? m_army.Width() - m_x : m_x;
        return left < distance;
    }
}
