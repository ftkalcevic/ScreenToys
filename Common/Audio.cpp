// Audio.cpp - see Audio.h.
#include "Audio.h"

#include <fstream>
#include <cstring>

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

    Sound MakeClank(float base, float seconds, unsigned seed, float volume)
    {
        Sound s;
        const int count = std::max(1, static_cast<int>(seconds * kSampleRate));
        std::vector<float> buf(static_cast<size_t>(count));
        std::mt19937 gen(seed);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        std::uniform_real_distribution<float> jitter(0.97f, 1.03f);

        // Partial ratios of a struck metal bar/plate, with their levels and decay rates.
        const float ratio[5] = { 1.0f, 2.76f, 5.40f, 8.93f, 13.3f };
        const float level[5] = { 1.0f, 0.7f, 0.45f, 0.3f, 0.15f };
        const float decay[5] = { 9.0f, 14.0f, 22.0f, 32.0f, 45.0f };
        float freq[5];
        for (int k = 0; k < 5; ++k)
        {
            freq[k] = base * ratio[k] * jitter(gen);
        }

        float click = 0.0f;
        float peak = 1e-6f;
        for (int i = 0; i < count; ++i)
        {
            const float t = static_cast<float>(i) / kSampleRate;
            float v = 0.0f;
            for (int k = 0; k < 5; ++k)
            {
                v += level[k] * std::exp(-t * decay[k]) * std::sin(2.0f * kPi * freq[k] * t);
            }
            // The impact itself: a few milliseconds of bright noise.
            click += (noise(gen) - click) * 0.6f;
            v += click * 0.8f * std::exp(-t * 300.0f);
            const float attack = t < 0.0008f ? t / 0.0008f : 1.0f;
            v *= attack;
            buf[static_cast<size_t>(i)] = v;
            peak = std::max(peak, std::fabs(v));
        }
        const int fade = std::min(count, kSampleRate / 50);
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

    namespace
    {
        uint32_t ReadU32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }
        uint16_t ReadU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
    }

    bool LoadWav(const std::wstring& path, Sound& out)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return false;
        }
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (data.size() < 12 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0)
        {
            return false;
        }

        uint16_t format = 0, channels = 0, bits = 0;
        uint32_t rate = 0;
        const uint8_t* pcm = nullptr;
        size_t pcmBytes = 0;

        // Walk the chunks looking for "fmt " and "data".
        size_t pos = 12;
        while (pos + 8 <= data.size())
        {
            const uint8_t* chunk = data.data() + pos;
            const uint32_t size = ReadU32(chunk + 4);
            const size_t body = pos + 8;
            const size_t available = std::min<size_t>(size, data.size() - body);
            if (std::memcmp(chunk, "fmt ", 4) == 0 && available >= 16)
            {
                const uint8_t* f = data.data() + body;
                format = ReadU16(f);
                channels = ReadU16(f + 2);
                rate = ReadU32(f + 4);
                bits = ReadU16(f + 14);
                if (format == 0xFFFE && available >= 26) // WAVE_FORMAT_EXTENSIBLE: real format is in the sub-format GUID
                {
                    format = ReadU16(f + 24);
                }
            }
            else if (std::memcmp(chunk, "data", 4) == 0)
            {
                pcm = data.data() + body;
                pcmBytes = available;
            }
            pos = body + size + (size & 1); // chunks are word aligned
        }

        const bool isPcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
        const bool isFloat = format == 3 && bits == 32;
        if (!pcm || channels == 0 || rate == 0 || (!isPcm && !isFloat))
        {
            return false;
        }

        // Decode to mono float, averaging the channels.
        const size_t bytesPerSample = bits / 8;
        const size_t frameBytes = bytesPerSample * channels;
        const size_t frames = pcmBytes / frameBytes;
        if (frames == 0)
        {
            return false;
        }
        std::vector<float> mono(frames);
        for (size_t i = 0; i < frames; ++i)
        {
            float sum = 0.0f;
            for (size_t ch = 0; ch < channels; ++ch)
            {
                const uint8_t* p = pcm + i * frameBytes + ch * bytesPerSample;
                float v = 0.0f;
                if (isFloat)
                {
                    std::memcpy(&v, p, 4);
                }
                else if (bits == 8)
                {
                    v = (static_cast<int>(p[0]) - 128) / 128.0f;
                }
                else if (bits == 16)
                {
                    v = static_cast<int16_t>(ReadU16(p)) / 32768.0f;
                }
                else if (bits == 24)
                {
                    const int32_t s = static_cast<int32_t>((static_cast<uint32_t>(p[0]) << 8) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 24)) >> 8;
                    v = s / 8388608.0f;
                }
                else
                {
                    v = static_cast<int32_t>(ReadU32(p)) / 2147483648.0f;
                }
                sum += v;
            }
            mono[i] = sum / channels;
        }

        // Resample (linear) to our rate.
        const double step = static_cast<double>(rate) / kSampleRate;
        const size_t outCount = std::max<size_t>(1, static_cast<size_t>(frames / step));
        out.samples.resize(outCount);
        for (size_t i = 0; i < outCount; ++i)
        {
            const double src = i * step;
            const size_t i0 = std::min(static_cast<size_t>(src), frames - 1);
            const size_t i1 = std::min(i0 + 1, frames - 1);
            const float t = static_cast<float>(src - static_cast<double>(i0));
            const float v = mono[i0] + (mono[i1] - mono[i0]) * t;
            out.samples[i] = static_cast<int16_t>(Clamp(v, -1.0f, 1.0f) * 32767.0f);
        }
        return true;
    }

    std::wstring SoundsFolder()
    {
        wchar_t path[MAX_PATH] = {};
        const DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
        std::wstring dir(path, len);
        const size_t slash = dir.find_last_of(L"\\/");
        dir = slash == std::wstring::npos ? std::wstring() : dir.substr(0, slash + 1);
        return dir + L"Sounds\\";
    }

    std::vector<Sound> LoadSoundVariants(const std::wstring& name)
    {
        std::vector<Sound> result;
        const std::wstring folder = SoundsFolder();
        for (int i = 1; i <= 9; ++i)
        {
            const std::wstring file = folder + name + (i == 1 ? std::wstring() : std::to_wstring(i)) + L".wav";
            Sound s;
            if (LoadWav(file, s))
            {
                result.push_back(std::move(s));
            }
            else if (i > 1)
            {
                break; // variants must be numbered without gaps
            }
        }
        return result;
    }

    const Sound& PickSound(const std::vector<Sound>& sounds)
    {
        return sounds[static_cast<size_t>(Random().Int(0, static_cast<int>(sounds.size()) - 1))];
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
