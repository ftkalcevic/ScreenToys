// Audio.h - minimal fire-and-forget sound effects with XAudio2.
//
// Sounds are generated in code (no .wav files needed) as 16-bit mono PCM and
// played on a small pool of XAudio2 voices. If there's no audio device, Init
// fails quietly and Play does nothing, so the programs still run silently.
// COM must be initialised on the calling thread.
#pragma once

#include "Util.h"

#include <xaudio2.h>

namespace dd
{
    constexpr int kSampleRate = 44100;

    struct Sound
    {
        std::vector<int16_t> samples; // mono, kSampleRate

        bool Empty() const { return samples.empty(); }
    };

    // A short tone: sine wave plus a little 3rd harmonic for an electronic edge,
    // with a linear attack and release so it doesn't click.
    Sound MakeTone(float frequency, float seconds, float volume = 0.8f,
        float attack = 0.004f, float release = 0.02f, float harmonic = 0.25f);

    // An explosion: a sharp crack of filtered noise over a deep falling thump.
    // Different seeds give slightly different bangs.
    Sound MakeExplosion(float seconds, unsigned seed, float volume = 0.9f);

    // A collapse rumble: deep brown noise that swells and churns, sprinkled
    // with crunching debris, holding for 'sustain' seconds then dying away.
    Sound MakeRumble(float seconds, float sustain, unsigned seed, float volume = 0.9f);

    // A metallic clank: a handful of inharmonic ringing partials (like struck
    // steel) over a short noise click. 'base' sets the pitch.
    Sound MakeClank(float base, float seconds, unsigned seed, float volume = 0.9f);

    // Loads a .wav file (PCM 8/16/24/32-bit or 32-bit float, any channel count
    // and sample rate) and converts it to the mono 44.1 kHz format used here.
    bool LoadWav(const std::wstring& path, Sound& out);

    // Folder "Sounds" next to the running exe (with a trailing backslash).
    std::wstring SoundsFolder();

    // Loads Sounds\<name>.wav, then <name>2.wav, <name>3.wav ... up to 9 as
    // extra variants. Returns an empty list if there are none.
    std::vector<Sound> LoadSoundVariants(const std::wstring& name);

    // Picks one of a list of sound variants at random (the list must not be empty).
    const Sound& PickSound(const std::vector<Sound>& sounds);

    class Audio
    {
    public:
        Audio() = default;
        ~Audio();
        Audio(const Audio&) = delete;
        Audio& operator=(const Audio&) = delete;

        bool Init();
        bool Ok() const { return m_master != nullptr; }

        // Plays a sound. 'sound' must stay alive until it has finished playing.
        // volume: 0..1+, pitch: playback-rate multiplier (1 = as generated).
        // delay: seconds of silence before it starts (up to 1 s). Use it to
        // space sounds more precisely than the frame rate allows.
        void Play(const Sound& sound, float volume = 1.0f, float pitch = 1.0f, float delay = 0.0f);

    private:
        static constexpr size_t kMaxVoices = 48;
        std::vector<int16_t> m_silence; // one second of zeros, for delayed starts

        ComPtr<IXAudio2> m_engine;
        IXAudio2MasteringVoice* m_master = nullptr;
        std::vector<IXAudio2SourceVoice*> m_voices;
        WAVEFORMATEX m_format{};
    };
}
