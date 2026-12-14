// Forge Engine - standalone host test for the audio module.
// Build: g++ -std=c++17 -O1 -Wall -I engine tests/test_audio.cpp engine/audio/*.cpp -o test_audio -lpthread
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "audio/Audio.h"
#include "core/Platform.h"

using namespace forge;

static int g_fail = 0, g_pass = 0;

#define CHECK(cond, name)                                         \
    do {                                                          \
        if (cond) {                                               \
            ++g_pass;                                             \
            std::printf("PASS: %s\n", name);                      \
        } else {                                                  \
            ++g_fail;                                             \
            std::printf("FAIL: %s  (%s:%d)\n", name, __FILE__, __LINE__); \
        }                                                         \
    } while (0)

// ---------- synthetic WAV builder ----------
static void put16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(x & 0xff);
    v.push_back(x >> 8);
}
static void put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back((x >> (8 * i)) & 0xff);
}
static void putTag(std::vector<uint8_t>& v, const char* t) { v.insert(v.end(), t, t + 4); }

static std::vector<uint8_t> makeWav(int channels, int rate, const std::vector<int16_t>& interleaved,
                                    bool listChunk = false, int bits = 16, int format = 1) {
    std::vector<uint8_t> body;
    putTag(body, "WAVE");
    if (listChunk) {
        // Odd-sized LIST chunk to exercise pad-byte handling.
        putTag(body, "LIST");
        const char info[] = "INFOISFTForge";  // 13 bytes
        put32(body, 13);
        body.insert(body.end(), info, info + 13);
        body.push_back(0);  // pad
    }
    putTag(body, "fmt ");
    put32(body, 16);
    put16(body, static_cast<uint16_t>(format));
    put16(body, static_cast<uint16_t>(channels));
    put32(body, static_cast<uint32_t>(rate));
    put32(body, static_cast<uint32_t>(rate * channels * bits / 8));
    put16(body, static_cast<uint16_t>(channels * bits / 8));
    put16(body, static_cast<uint16_t>(bits));
    if (listChunk) {
        putTag(body, "fact");  // another unknown chunk between fmt and data
        put32(body, 4);
        put32(body, 1234);
    }
    putTag(body, "data");
    put32(body, static_cast<uint32_t>(interleaved.size() * 2));
    for (int16_t s : interleaved) put16(body, static_cast<uint16_t>(s));

    std::vector<uint8_t> out;
    putTag(out, "RIFF");
    put32(out, static_cast<uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// ---------- fake platform ----------
class FakePlatform : public Platform {
public:
    std::string root = "/home/antigravity/ForgeCraft/assets/";
    int found = 0, missing = 0;
    bool readAsset(const std::string& path, std::vector<uint8_t>& out) override {
        std::ifstream f(root + path, std::ios::binary);
        if (!f) {
            ++missing;
            return false;
        }
        out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        ++found;
        return true;
    }
    std::string storageDir() override { return "/tmp"; }
    void requestTextInput(int, const std::string&, const std::string&) override {}
};

static SoundBuffer makeTone(int rate, int samples, float amp, float freq = 440.f) {
    SoundBuffer b;
    b.sampleRate = rate;
    b.samples.resize(samples);
    for (int i = 0; i < samples; ++i)
        b.samples[i] = static_cast<int16_t>(amp * std::sin(2.0 * 3.14159265358979 * freq * i / rate));
    return b;
}

static long sumAbs(const std::vector<int16_t>& v, int ch = -1) {
    long s = 0;
    for (size_t i = 0; i < v.size(); ++i)
        if (ch < 0 || static_cast<int>(i % 2) == ch) s += std::abs(static_cast<int>(v[i]));
    return s;
}

int main() {
    // ---- decodeWav ----
    {
        std::vector<int16_t> mono = {0, 1000, -1000, 32767, -32768, 5};
        SoundBuffer b;
        bool ok = AudioEngine::decodeWav(makeWav(1, 22050, mono), b);
        CHECK(ok, "decode mono");
        CHECK(ok && b.sampleRate == 22050 && b.samples == mono, "mono samples/rate");

        std::vector<int16_t> st = {100, 300, -200, -400, 32767, 32767, -32768, -32768};
        SoundBuffer b2;
        ok = AudioEngine::decodeWav(makeWav(2, 44100, st), b2);
        CHECK(ok, "decode stereo");
        CHECK(ok && b2.sampleRate == 44100 && b2.samples.size() == 4 && b2.samples[0] == 200 &&
                  b2.samples[1] == -300 && b2.samples[2] == 32767 && b2.samples[3] == -32768,
              "stereo downmix");

        SoundBuffer b3;
        ok = AudioEngine::decodeWav(makeWav(1, 16000, mono, true), b3);
        CHECK(ok && b3.sampleRate == 16000 && b3.samples == mono, "decode with LIST/fact chunks");

        SoundBuffer bx;
        CHECK(!AudioEngine::decodeWav(makeWav(1, 22050, mono, false, 8), bx), "reject 8-bit");
        CHECK(!AudioEngine::decodeWav(makeWav(1, 22050, mono, false, 16, 3), bx), "reject float format");
        CHECK(!AudioEngine::decodeWav(makeWav(3, 22050, {1, 2, 3}), bx), "reject 3 channels");
        CHECK(!AudioEngine::decodeWav(std::vector<uint8_t>(), bx), "reject empty");
        std::vector<uint8_t> junk(64, 0x41);
        CHECK(!AudioEngine::decodeWav(junk, bx), "reject junk");
        auto trunc = makeWav(1, 22050, mono);
        trunc.resize(30);  // cut inside fmt chunk
        CHECK(!AudioEngine::decodeWav(trunc, bx), "reject truncated header");
        auto truncData = makeWav(1, 22050, mono);
        truncData.resize(truncData.size() - 4);  // data chunk shorter than declared
        SoundBuffer bt;
        CHECK(AudioEngine::decodeWav(truncData, bt) && bt.samples.size() == mono.size() - 2,
              "tolerate truncated data chunk");
    }

    // ---- engine init with fake platform ----
    AudioEngine eng;
    FakePlatform plat;
    bool initOk = eng.init(plat);
    CHECK(initOk, "init (null backend) succeeds");
    std::printf("INFO: assets found=%d missing=%d\n", plat.found, plat.missing);
    if (plat.found > 0) {
        int loaded = 0;
        for (int i = 0; i < static_cast<int>(SoundId::Count); ++i)
            if (eng.isLoaded(static_cast<SoundId>(i))) ++loaded;
        CHECK(loaded == plat.found, "all present assets decoded");
    } else {
        std::printf("SKIP: no sound assets on disk yet, skipping loaded-asset checks\n");
    }

    // Inject deterministic sounds for the mixer checks.
    eng.setSoundForTest(SoundId::Click, makeTone(22050, 2205, 8000.f));       // 0.1 s
    eng.setSoundForTest(SoundId::Explode, makeTone(22050, 22050, 30000.f));   // 1 s, loud
    CHECK(eng.isLoaded(SoundId::Click) && eng.isLoaded(SoundId::Explode), "setSoundForTest marks loaded");

    const int F = 1024;
    std::vector<int16_t> buf(F * 2);

    // Silence when nothing plays.
    eng.mix(buf.data(), F);
    CHECK(sumAbs(buf) == 0, "silence with no voices");

    // Non-silent output.
    eng.play(SoundId::Click);
    CHECK(eng.activeVoices() == 1, "one voice active after play");
    eng.mix(buf.data(), F);
    CHECK(sumAbs(buf) > 0, "mix produces non-silent output");
    long l = sumAbs(buf, 0), r = sumAbs(buf, 1);
    CHECK(std::labs(l - r) <= l / 100 + 2, "center pan is balanced");

    // Resampling: 2205 samples @22050 -> ~4410 output frames.
    {
        int frames = F;
        while (eng.activeVoices() > 0 && frames < 100000) {
            eng.mix(buf.data(), 64);
            frames += 64;
        }
        CHECK(frames >= 4400 && frames <= 4410 + 64, "resampled duration ~2x at 22050->44100");
    }

    // Hard pan.
    eng.play(SoundId::Click, 1.f, 1.f, 1.f);
    eng.mix(buf.data(), F);
    CHECK(sumAbs(buf, 0) < 50 && sumAbs(buf, 1) > 1000, "hard right pan");
    eng.play(SoundId::Click, 1.f, 1.f, -1.f);
    for (int i = 0; i < 10; ++i) eng.mix(buf.data(), F);  // drain both
    eng.play(SoundId::Click, 1.f, 1.f, -1.f);
    eng.mix(buf.data(), F);
    CHECK(sumAbs(buf, 1) < 50 && sumAbs(buf, 0) > 1000, "hard left pan");
    for (int i = 0; i < 10; ++i) eng.mix(buf.data(), F);

    // Master volume.
    eng.setMasterVolume(0.f);
    eng.play(SoundId::Click);
    eng.mix(buf.data(), F);
    CHECK(sumAbs(buf) == 0, "master volume 0 is silent");
    eng.setMasterVolume(1.f);
    for (int i = 0; i < 10; ++i) eng.mix(buf.data(), F);
    CHECK(eng.activeVoices() == 0, "voices drained");

    // Clipping: many loud voices summed must saturate, not wrap.
    {
        for (int i = 0; i < 8; ++i) eng.play(SoundId::Explode, 1.f, 1.f, 0.f);
        eng.mix(buf.data(), F);
        int16_t mx = 0, mn = 0;
        bool sane = true;
        for (size_t i = 0; i + 2 < buf.size(); i += 2) {
            mx = std::max(mx, buf[i]);
            mn = std::min(mn, buf[i]);
            // No wrap-around: adjacent samples of a 440 Hz tone never jump by > 40000.
            if (std::abs(static_cast<int>(buf[i]) - static_cast<int>(buf[i + 2])) > 40000) sane = false;
        }
        CHECK(mx == 32767 && mn == -32768, "clipping saturates at int16 limits");
        CHECK(sane, "no wrap-around on clip");
    }

    // Voice stealing.
    {
        for (int i = 0; i < AudioEngine::kMaxVoices * 3; ++i)
            eng.play(i % 2 ? SoundId::Click : SoundId::Explode, 0.1f, 1.f + 0.01f * i);
        CHECK(eng.activeVoices() <= AudioEngine::kMaxVoices, "activeVoices <= kMaxVoices");
        CHECK(eng.activeVoices() == AudioEngine::kMaxVoices, "pool full after overflow");
        eng.mix(buf.data(), F);
        CHECK(sumAbs(buf) > 0, "mix after stealing is non-silent");
    }

    // 3D: out-of-range sound is culled, nearby sound plays and pans.
    {
        for (int i = 0; i < 200; ++i) eng.mix(buf.data(), F);
        CHECK(eng.activeVoices() == 0, "all voices finish after long mix");
        eng.play3D(SoundId::Click, 100, 0, 0, 0, 0, 0, 1, 0);
        CHECK(eng.activeVoices() == 0, "play3D beyond range culled");
        eng.play3D(SoundId::Click, 4, 0, 0, 0, 0, 0, 1, 0);  // to the right
        eng.mix(buf.data(), F);
        CHECK(sumAbs(buf, 1) > sumAbs(buf, 0) * 4, "play3D source on right pans right");
        for (int i = 0; i < 10; ++i) eng.mix(buf.data(), F);
    }

    // Pitch: double pitch halves duration.
    {
        eng.play(SoundId::Click, 1.f, 2.f);
        int frames = 0;
        while (eng.activeVoices() > 0 && frames < 100000) {
            eng.mix(buf.data(), 32);
            frames += 32;
        }
        CHECK(frames >= 2200 && frames <= 2205 + 32, "pitch 2.0 halves duration");
    }

    // Unloaded / invalid ids are ignored.
    eng.setSoundForTest(SoundId::Moo, SoundBuffer{});
    eng.play(SoundId::Moo);
    eng.play(SoundId::Count);
    CHECK(eng.activeVoices() == 0, "unloaded/invalid ids ignored");

    eng.pause();
    eng.resume();
    eng.shutdown();
    CHECK(eng.activeVoices() == 0, "shutdown clears voices");

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
