// Audio.cpp - see Audio.h.
#include "Audio.h"

#pragma comment(lib, "xaudio2.lib")

namespace dd
{
    Sound MakeTone(float frequency, float seconds, float volume, float attack, float release, float harmonic)
    {
        Sound s;
        const int count = std::max(1, static_cast<int>(seconds * kSampleRate));
        s.samples.resize(static_cast<size_t>(count));
        const float norm = 1.0f / (1.0f + harmonic);
        for (int i = 0; i < count; ++i)
        {
            const float t = static_cast<float>(i) / kSampleRate;
            float env = 1.0f;
            if (attack > 0.0f && t < attack)
            {
                env = t / attack;
            }
            const float remaining = seconds - t;
            if (release > 0.0f && remaining < release)
            {
                env = std::min(env, remaining / release);
            }
            const float phase = 2.0f * kPi * frequency * t;
            const float v = (std::sin(phase) + harmonic * std::sin(3.0f * phase)) * norm;
            const float sample = Clamp(v * env * volume, -1.0f, 1.0f);
            s.samples[static_cast<size_t>(i)] = static_cast<int16_t>(sample * 32767.0f);
        }
        return s;
    }

    Sound MakeExplosion(float seconds, unsigned seed, float volume)
    {
        Sound s;
        const int count = std::max(1, static_cast<int>(seconds * kSampleRate));
        std::vector<float> buf(static_cast<size_t>(count));
        std::mt19937 gen(seed);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);

        float lp = 0.0f;       // low-passed noise
        float lp2 = 0.0f;      // second pole for a duller rumble
        float thumpPhase = 0.0f;
        float peak = 1e-6f;
        for (int i = 0; i < count; ++i)
        {
            const float t = static_cast<float>(i) / kSampleRate;
            // Noise starts bright (the crack) and darkens into a rumble.
            const float bright = 0.05f + 0.6f * std::exp(-t * 25.0f);
            lp += (noise(gen) - lp) * bright;
            lp2 += (lp - lp2) * 0.3f;
            const float attack = t < 0.002f ? t / 0.002f : 1.0f;
            const float noiseEnv = attack * (0.75f * std::exp(-t * 9.0f) + 0.25f * std::exp(-t * 2.5f));

            // Thump: a sine sweeping down from ~110 Hz to ~35 Hz.
            const float freq = 35.0f + 75.0f * std::exp(-t * 12.0f);
            thumpPhase += 2.0f * kPi * freq / kSampleRate;
            const float thumpEnv = attack * std::exp(-t * 7.0f);

            const float v = (lp + 0.8f * lp2) * noiseEnv * 1.6f + std::sin(thumpPhase) * thumpEnv * 0.9f;
            buf[static_cast<size_t>(i)] = v;
            peak = std::max(peak, std::fabs(v));
        }
        // Fade the tail and normalise.
        const int fade = std::min(count, kSampleRate / 20);
        s.samples.resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            float v = buf[static_cast<size_t>(i)] / peak * volume;
            if (i >= count - fade)
            {
                v *= static_cast<float>(count - i) / fade;
            }
            s.samples[static_cast<size_t>(i)] = static_cast<int16_t>(Clamp(v, -1.0f, 1.0f) * 32767.0f);
        }
        return s;
    }

    Sound MakeRumble(float seconds, float sustain, unsigned seed, float volume)
    {
        Sound s;
        const int count = std::max(1, static_cast<int>(seconds * kSampleRate));
        std::vector<float> buf(static_cast<size_t>(count));
        std::mt19937 gen(seed);
        std::uniform_real_distribution<float> uni(0.0f, 1.0f);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);

        float brown = 0.0f;  // leaky-integrated white noise: deep rumble
        float low = 0.0f;    // extra smoothing for the sub-bass body
        float crack = 0.0f;  // debris crunches
        float crackLp = 0.0f;
        float peak = 1e-6f;
        const float twoPi = 2.0f * kPi;
        for (int i = 0; i < count; ++i)
        {
            const float t = static_cast<float>(i) / kSampleRate;

            float env = t < 0.12f ? t / 0.12f : 1.0f;
            if (t > sustain)
            {
                env *= std::exp(-(t - sustain) * 1.6f);
            }

            brown = brown * 0.998f + noise(gen) * 0.04f;
            low += (brown - low) * 0.02f;

            // Random crunches, denser while the building is coming down.
            const float rate = 40.0f * env; // per second
            if (uni(gen) < rate / kSampleRate)
            {
                crack += noise(gen) * (0.5f + uni(gen));
            }
            crack *= 0.9985f;
            crackLp += (crack * noise(gen) - crackLp) * 0.15f;

            // Slow churning so it doesn't sound like steady hiss.
            const float churn = 0.7f + 0.3f * std::sin(twoPi * 2.3f * t + 1.5f * std::sin(twoPi * 0.6f * t));

            const float v = (brown * 0.9f + low * 2.5f) * churn * env + crackLp * 0.6f * env;
            buf[static_cast<size_t>(i)] = v;
            peak = std::max(peak, std::fabs(v));
        }
        const int fade = std::min(count, kSampleRate / 10);
        s.samples.resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
        {
            float v = buf[static_cast<size_t>(i)] / peak * volume;
            if (i >= count - fade)
            {
                v *= static_cast<float>(count - i) / fade;
            }
            s.samples[static_cast<size_t>(i)] = static_cast<int16_t>(Clamp(v, -1.0f, 1.0f) * 32767.0f);
        }
        return s;
    }

    Audio::~Audio()
    {
        for (IXAudio2SourceVoice* v : m_voices)
        {
            v->DestroyVoice();
        }
        m_voices.clear();
        if (m_master)
        {
            m_master->DestroyVoice();
            m_master = nullptr;
        }
        m_engine.Reset();
    }

    bool Audio::Init()
    {
        if (FAILED(XAudio2Create(&m_engine, 0, XAUDIO2_DEFAULT_PROCESSOR)))
        {
            m_engine.Reset();
            return false;
        }
        if (FAILED(m_engine->CreateMasteringVoice(&m_master)))
        {
            m_master = nullptr;
            m_engine.Reset();
            return false;
        }
        m_format.wFormatTag = WAVE_FORMAT_PCM;
        m_format.nChannels = 1;
        m_format.nSamplesPerSec = kSampleRate;
        m_format.wBitsPerSample = 16;
        m_format.nBlockAlign = static_cast<WORD>(m_format.nChannels * m_format.wBitsPerSample / 8);
        m_format.nAvgBytesPerSec = m_format.nSamplesPerSec * m_format.nBlockAlign;
        m_format.cbSize = 0;
        m_silence.assign(static_cast<size_t>(kSampleRate), 0);
        return true;
    }

    void Audio::Play(const Sound& sound, float volume, float pitch, float delay)
    {
        if (!m_master || sound.Empty())
        {
            return;
        }

        // Reuse an idle voice, or make a new one if the pool isn't full.
        IXAudio2SourceVoice* voice = nullptr;
        for (IXAudio2SourceVoice* v : m_voices)
        {
            XAUDIO2_VOICE_STATE state{};
            v->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (state.BuffersQueued == 0)
            {
                voice = v;
                break;
            }
        }
        if (!voice)
        {
            if (m_voices.size() >= kMaxVoices)
            {
                return; // Too much going on; drop this one.
            }
            // Max frequency ratio 4 so pitch can be shifted up to 4x.
            if (FAILED(m_engine->CreateSourceVoice(&voice, &m_format, 0, 4.0f)))
            {
                return;
            }
            m_voices.push_back(voice);
        }

        XAUDIO2_BUFFER buffer{};
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        buffer.AudioBytes = static_cast<UINT32>(sound.samples.size() * sizeof(int16_t));
        buffer.pAudioData = reinterpret_cast<const BYTE*>(sound.samples.data());

        pitch = Clamp(pitch, 0.25f, 4.0f);
        voice->SetVolume(volume);
        voice->SetFrequencyRatio(pitch);
        if (delay > 0.0f)
        {
            // Queue silence ahead of the sound. The pitch speeds up playback,
            // so scale the silence to keep the delay in real seconds.
            const size_t silent = std::min(m_silence.size(),
                static_cast<size_t>(std::min(delay, 1.0f) * kSampleRate * pitch));
            if (silent > 0)
            {
                XAUDIO2_BUFFER gap{};
                gap.AudioBytes = static_cast<UINT32>(silent * sizeof(int16_t));
                gap.pAudioData = reinterpret_cast<const BYTE*>(m_silence.data());
                voice->SubmitSourceBuffer(&gap);
            }
        }
        if (SUCCEEDED(voice->SubmitSourceBuffer(&buffer)))
        {
            voice->Start(0);
        }
    }
}
