// Forge Engine - audio manager.
// Software mixer (fixed voice pool, per-voice volume/pitch/pan) feeding an
// output backend: OpenSL ES on Android, a silent null backend elsewhere.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "SoundIds.h"

namespace forge {

class Platform;

struct SoundBuffer {
    std::vector<int16_t> samples;  // mono
    int sampleRate = 22050;
};

class AudioBackend {
public:
    virtual ~AudioBackend() = default;
    virtual bool start(int sampleRate) = 0;
    virtual void stop() = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
};

class AudioEngine {
public:
    static constexpr int kOutputRate = 44100;
    static constexpr int kMaxVoices = 24;

    AudioEngine();
    ~AudioEngine();

    // Loads every SoundId from assets/sounds/<name>.wav and starts the backend.
    bool init(Platform& platform);
    void shutdown();

    void play(SoundId id, float volume = 1.0f, float pitch = 1.0f, float pan = 0.0f);
    // Distance-attenuated, panned playback. right = listener right vector (x,z).
    void play3D(SoundId id, float sx, float sy, float sz, float lx, float ly, float lz,
                float rightX, float rightZ, float volume = 1.0f, float pitch = 1.0f);

    void setMasterVolume(float v) { master_.store(v); }
    float masterVolume() const { return master_.load(); }
    void pause();
    void resume();

    // Mixes `frames` interleaved stereo frames into out. Called by the backend thread
    // (and directly by tests).
    void mix(int16_t* out, int frames);

    // Parses a RIFF/WAVE PCM16 (mono or stereo -> downmixed) file.
    static bool decodeWav(const std::vector<uint8_t>& data, SoundBuffer& out);

    int activeVoices();
    bool isLoaded(SoundId id) const;

    // Test hook: injects a decoded sound (marks it loaded). Stops any voice
    // currently playing that sound. Not meant for use while a real backend runs.
    void setSoundForTest(SoundId id, const SoundBuffer& buf);

private:
    struct Voice {
        const SoundBuffer* buf = nullptr;
        double pos = 0.0;
        double step = 1.0;
        float gainL = 0.f, gainR = 0.f;
        bool active = false;
        uint32_t gen = 0;  // bumped whenever the slot is (re)assigned
    };
    // Picks a free voice slot, or steals the one closest to finishing. Caller holds mutex_.
    int allocVoiceLocked();
    SoundBuffer sounds_[static_cast<int>(SoundId::Count)];
    bool loaded_[static_cast<int>(SoundId::Count)] = {};
    Voice voices_[kMaxVoices];
    std::mutex mutex_;
    std::atomic<float> master_{1.0f};
    std::unique_ptr<AudioBackend> backend_;
    bool started_ = false;
};

}  // namespace forge
