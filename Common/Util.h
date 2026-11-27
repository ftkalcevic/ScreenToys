// Util.h - small helpers shared by the Dancing Desktop programs.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <stdexcept>
#include <string>
#include <algorithm>
#include <cmath>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace dd
{
    constexpr float kPi = 3.14159265358979f;

    inline void ThrowIfFailed(HRESULT hr, const char* what)
    {
        if (FAILED(hr))
        {
            char buf[256];
            sprintf_s(buf, "%s failed (hr=0x%08X)", what, static_cast<unsigned>(hr));
            throw std::runtime_error(buf);
        }
    }

    // Simple random helper.
    class Rng
    {
    public:
        Rng() : m_gen(std::random_device{}()) {}
        float Uniform(float lo, float hi)
        {
            std::uniform_real_distribution<float> d(lo, hi);
            return d(m_gen);
        }
        int Int(int lo, int hi) // inclusive
        {
            std::uniform_int_distribution<int> d(lo, hi);
            return d(m_gen);
        }
        bool Chance(float p) { return Uniform(0.0f, 1.0f) < p; }
        float Sign() { return Chance(0.5f) ? 1.0f : -1.0f; }
    private:
        std::mt19937 m_gen;
    };

    inline Rng& Random()
    {
        static Rng rng;
        return rng;
    }

    // High resolution timer returning seconds.
    class Timer
    {
    public:
        Timer()
        {
            QueryPerformanceFrequency(&m_freq);
            QueryPerformanceCounter(&m_last);
            m_start = m_last;
        }
        // Seconds since the previous call to Tick (clamped to avoid huge steps).
        float Tick()
        {
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            float dt = static_cast<float>(now.QuadPart - m_last.QuadPart) / static_cast<float>(m_freq.QuadPart);
            m_last = now;
            return std::min(dt, 0.05f);
        }
        float Total() const
        {
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            return static_cast<float>(now.QuadPart - m_start.QuadPart) / static_cast<float>(m_freq.QuadPart);
        }
    private:
        LARGE_INTEGER m_freq{}, m_last{}, m_start{};
    };

    template <typename T>
    inline T Clamp(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

    inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }

    inline void ShowError(const char* msg)
    {
        MessageBoxA(nullptr, msg, "Dancing Desktop", MB_OK | MB_ICONERROR);
    }
}
