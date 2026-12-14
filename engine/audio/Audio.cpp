// Forge Engine - software audio mixer.
#include "Audio.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "../core/Log.h"
#include "../core/Platform.h"
#include "AudioBackend.h"

namespace forge {

namespace {

constexpr int kSoundCount = static_cast<int>(SoundId::Count);

inline uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Equal-power pan law: pan -1 = hard left, 0 = center, +1 = hard right.
inline void panGains(float pan, float volume, float& l, float& r) {
    pan = clampf(pan, -1.f, 1.f);
    const float angle = (pan + 1.f) * 0.25f * 3.14159265358979f;  // 0..pi/2
    l = std::cos(angle) * volume;
    r = std::sin(angle) * volume;
}

}  // namespace

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine() { shutdown(); }

bool AudioEngine::init(Platform& platform) {
    if (started_) return true;
    int loadedCount = 0;
    for (int i = 0; i < kSoundCount; ++i) {
        const SoundId id = static_cast<SoundId>(i);
        const std::string path = std::string("sounds/") + soundFileName(id) + ".wav";
        std::vector<uint8_t> data;
        if (!platform.readAsset(path, data)) {
            FLOGW("Audio: missing sound asset %s", path.c_str());
            continue;
        }
        SoundBuffer buf;
        if (!decodeWav(data, buf)) {
            FLOGW("Audio: failed to decode %s", path.c_str());
            continue;
        }
        sounds_[i] = std::move(buf);
        loaded_[i] = true;
        ++loadedCount;
    }
    FLOGI("Audio: loaded %d/%d sounds", loadedCount, kSoundCount);

    backend_ = createPlatformAudioBackend(this);
    if (!backend_ || !backend_->start(kOutputRate)) {
        FLOGW("Audio: backend failed to start, audio disabled");
        backend_.reset();
        return false;
    }
    started_ = true;
    return true;
}

void AudioEngine::shutdown() {
    if (backend_) {
        backend_->stop();  // joins/destroys the audio thread before we touch voices
        backend_.reset();
    }
    started_ = false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (Voice& v : voices_) {
        v.active = false;
        v.buf = nullptr;
    }
}

void AudioEngine::pause() {
    if (backend_) backend_->pause();
}

void AudioEngine::resume() {
    if (backend_) backend_->resume();
}

int AudioEngine::allocVoiceLocked() {
    int best = 0;
    double bestRemaining = 1e300;
    for (int i = 0; i < kMaxVoices; ++i) {
        const Voice& v = voices_[i];
        if (!v.active || !v.buf) return i;
        const double len = static_cast<double>(v.buf->samples.size());
        const double remaining = (len - v.pos) / (v.step > 0.0 ? v.step : 1.0);
        if (remaining < bestRemaining) {
            bestRemaining = remaining;
            best = i;
        }
    }
    return best;
}

void AudioEngine::play(SoundId id, float volume, float pitch, float pan) {
    const int idx = static_cast<int>(id);
    if (idx < 0 || idx >= kSoundCount || !loaded_[idx]) return;
    const SoundBuffer& sb = sounds_[idx];
    if (sb.samples.empty() || sb.sampleRate <= 0) return;
    if (!(volume > 0.f)) return;
    if (!(pitch > 0.01f)) pitch = 0.01f;

    float gl, gr;
    panGains(pan, volume, gl, gr);
    const double step = (static_cast<double>(sb.sampleRate) / kOutputRate) * pitch;

    std::lock_guard<std::mutex> lock(mutex_);
    Voice& v = voices_[allocVoiceLocked()];
    v.buf = &sb;
    v.pos = 0.0;
    v.step = step;
    v.gainL = gl;
    v.gainR = gr;
    v.active = true;
    ++v.gen;
}

void AudioEngine::play3D(SoundId id, float sx, float sy, float sz, float lx, float ly, float lz,
                         float rightX, float rightZ, float volume, float pitch) {
    const float dx = sx - lx, dy = sy - ly, dz = sz - lz;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    float att = clampf(1.f - dist / 24.f, 0.f, 1.f);
    att *= att;
    if (att <= 0.001f) return;

    float pan = 0.f;
    const float hlen = std::sqrt(dx * dx + dz * dz);
    const float rlen = std::sqrt(rightX * rightX + rightZ * rightZ);
    if (hlen > 1e-4f && rlen > 1e-4f) {
        pan = (dx * rightX + dz * rightZ) / (hlen * rlen);
        // Fade panning in as the source moves away from the listener's head.
        pan *= clampf(hlen, 0.f, 1.f);
        pan = clampf(pan, -1.f, 1.f);
    }
    play(id, volume * att, pitch, pan);
}

void AudioEngine::mix(int16_t* out, int frames) {
    if (!out || frames <= 0) return;

    // Snapshot voices under the lock, mix without it, then write back the
    // positions for slots that were not reassigned in the meantime.
    Voice local[kMaxVoices];
    int count = 0;
    int slot[kMaxVoices];
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (int i = 0; i < kMaxVoices; ++i) {
            if (voices_[i].active && voices_[i].buf) {
                local[count] = voices_[i];
                slot[count] = i;
                ++count;
            }
        }
    }

    const float master = master_.load(std::memory_order_relaxed);
    constexpr int kChunk = 256;
    float acc[kChunk * 2];

    int done = 0;
    while (done < frames) {
        const int n = std::min(kChunk, frames - done);
        std::memset(acc, 0, sizeof(float) * 2 * n);

        for (int vi = 0; vi < count; ++vi) {
            Voice& v = local[vi];
            if (!v.active) continue;
            const int16_t* s = v.buf->samples.data();
            const size_t len = v.buf->samples.size();
            const double flen = static_cast<double>(len);
            double pos = v.pos;
            for (int f = 0; f < n; ++f) {
                if (pos >= flen) {
                    v.active = false;
                    break;
                }
                const size_t i0 = static_cast<size_t>(pos);
                const float frac = static_cast<float>(pos - static_cast<double>(i0));
                const float a = s[i0];
                const float b = (i0 + 1 < len) ? s[i0 + 1] : a;
                const float smp = a + (b - a) * frac;
                acc[f * 2] += smp * v.gainL;
                acc[f * 2 + 1] += smp * v.gainR;
                pos += v.step;
            }
            v.pos = pos;
            if (v.pos >= flen) v.active = false;
        }

        int16_t* o = out + static_cast<size_t>(done) * 2;
        for (int k = 0; k < n * 2; ++k) {
            float x = acc[k] * master;
            if (x > 32767.f) x = 32767.f;
            else if (x < -32768.f) x = -32768.f;
            o[k] = static_cast<int16_t>(std::lrintf(x));
        }
        done += n;
    }

    if (count > 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (int vi = 0; vi < count; ++vi) {
            Voice& dst = voices_[slot[vi]];
            if (dst.gen != local[vi].gen) continue;  // re-triggered by play() meanwhile
            dst.pos = local[vi].pos;
            dst.active = local[vi].active;
            if (!dst.active) dst.buf = nullptr;
        }
    }
}

bool AudioEngine::decodeWav(const std::vector<uint8_t>& data, SoundBuffer& out) {
    const size_t size = data.size();
    if (size < 12) return false;
    const uint8_t* p = data.data();
    if (std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0) return false;

    bool haveFmt = false;
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* dataPtr = nullptr;
    size_t dataSize = 0;

    size_t off = 12;
    while (off + 8 <= size) {
        const uint8_t* ck = p + off;
        const uint32_t ckSize = rd32(ck + 4);
        const size_t bodyOff = off + 8;
        const size_t avail = size - bodyOff;
        if (std::memcmp(ck, "fmt ", 4) == 0) {
            if (ckSize < 16 || avail < 16) return false;
            format = rd16(ck + 8);
            channels = rd16(ck + 10);
            rate = rd32(ck + 12);
            bits = rd16(ck + 22);
            haveFmt = true;
        } else if (std::memcmp(ck, "data", 4) == 0) {
            dataPtr = ck + 8;
            // Tolerate truncated files / bogus streaming sizes (0xFFFFFFFF).
            dataSize = std::min<size_t>(ckSize, avail);
        }
        // Advance, honoring the RIFF word-alignment pad byte.
        const size_t adv = static_cast<size_t>(ckSize) + (ckSize & 1u);
        if (adv > avail) break;
        off = bodyOff + adv;
    }

    if (!haveFmt || !dataPtr) return false;
    if (format != 1 || bits != 16 || (channels != 1 && channels != 2) || rate == 0) return false;

    const size_t frameBytes = static_cast<size_t>(channels) * 2;
    const size_t frames = dataSize / frameBytes;
    if (frames == 0) return false;

    out.sampleRate = static_cast<int>(rate);
    out.samples.resize(frames);
    if (channels == 1) {
        for (size_t i = 0; i < frames; ++i)
            out.samples[i] = static_cast<int16_t>(rd16(dataPtr + i * 2));
    } else {
        for (size_t i = 0; i < frames; ++i) {
            const int l = static_cast<int16_t>(rd16(dataPtr + i * 4));
            const int r = static_cast<int16_t>(rd16(dataPtr + i * 4 + 2));
            out.samples[i] = static_cast<int16_t>((l + r) / 2);
        }
    }
    return true;
}

int AudioEngine::activeVoices() {
    std::lock_guard<std::mutex> lock(mutex_);
    int n = 0;
    for (const Voice& v : voices_)
        if (v.active) ++n;
    return n;
}

bool AudioEngine::isLoaded(SoundId id) const {
    const int idx = static_cast<int>(id);
    return idx >= 0 && idx < kSoundCount && loaded_[idx];
}

void AudioEngine::setSoundForTest(SoundId id, const SoundBuffer& buf) {
    const int idx = static_cast<int>(id);
    if (idx < 0 || idx >= kSoundCount) return;
    std::lock_guard<std::mutex> lock(mutex_);
    for (Voice& v : voices_) {
        if (v.buf == &sounds_[idx]) {
            v.active = false;
            v.buf = nullptr;
            ++v.gen;
        }
    }
    sounds_[idx] = buf;
    loaded_[idx] = !buf.samples.empty() && buf.sampleRate > 0;
}

}  // namespace forge
