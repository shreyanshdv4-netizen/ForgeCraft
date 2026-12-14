// Forge Engine - audio output backends.
// Android: OpenSL ES player fed through an Android simple buffer queue; the
// queue callback (on OpenSL's audio thread) pulls samples from AudioEngine::mix.
// Other platforms: a silent null backend so host builds/tests link unchanged.
#include "AudioBackend.h"

#ifdef __ANDROID__

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>

#include <atomic>
#include <cstring>

#include "../core/Log.h"

namespace forge {

namespace {

class SLESAudioBackend final : public AudioBackend {
public:
    explicit SLESAudioBackend(AudioEngine* engine) : engine_(engine) {}
    ~SLESAudioBackend() override { stop(); }

    bool start(int sampleRate) override {
        if (playerObj_) return true;
        sampleRate_ = sampleRate;

        SLresult r = slCreateEngine(&engineObj_, 0, nullptr, 0, nullptr, nullptr);
        if (r != SL_RESULT_SUCCESS) return fail("slCreateEngine", r);
        r = (*engineObj_)->Realize(engineObj_, SL_BOOLEAN_FALSE);
        if (r != SL_RESULT_SUCCESS) return fail("engine Realize", r);
        r = (*engineObj_)->GetInterface(engineObj_, SL_IID_ENGINE, &engineItf_);
        if (r != SL_RESULT_SUCCESS) return fail("SL_IID_ENGINE", r);

        r = (*engineItf_)->CreateOutputMix(engineItf_, &outputMixObj_, 0, nullptr, nullptr);
        if (r != SL_RESULT_SUCCESS) return fail("CreateOutputMix", r);
        r = (*outputMixObj_)->Realize(outputMixObj_, SL_BOOLEAN_FALSE);
        if (r != SL_RESULT_SUCCESS) return fail("outputMix Realize", r);

        SLDataLocator_AndroidSimpleBufferQueue locBq = {
            SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, static_cast<SLuint32>(kNumBuffers)};
        SLDataFormat_PCM fmt;
        fmt.formatType = SL_DATAFORMAT_PCM;
        fmt.numChannels = 2;
        fmt.samplesPerSec = static_cast<SLuint32>(sampleRate) * 1000u;  // milliHz
        fmt.bitsPerSample = SL_PCMSAMPLEFORMAT_FIXED_16;
        fmt.containerSize = SL_PCMSAMPLEFORMAT_FIXED_16;
        fmt.channelMask = SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT;
        fmt.endianness = SL_BYTEORDER_LITTLEENDIAN;
        SLDataSource src = {&locBq, &fmt};

        SLDataLocator_OutputMix locOut = {SL_DATALOCATOR_OUTPUTMIX, outputMixObj_};
        SLDataSink sink = {&locOut, nullptr};

        const SLInterfaceID ids[1] = {SL_IID_ANDROIDSIMPLEBUFFERQUEUE};
        const SLboolean req[1] = {SL_BOOLEAN_TRUE};
        r = (*engineItf_)->CreateAudioPlayer(engineItf_, &playerObj_, &src, &sink, 1, ids, req);
        if (r != SL_RESULT_SUCCESS) return fail("CreateAudioPlayer", r);
        r = (*playerObj_)->Realize(playerObj_, SL_BOOLEAN_FALSE);
        if (r != SL_RESULT_SUCCESS) return fail("player Realize", r);
        r = (*playerObj_)->GetInterface(playerObj_, SL_IID_PLAY, &playItf_);
        if (r != SL_RESULT_SUCCESS) return fail("SL_IID_PLAY", r);
        r = (*playerObj_)->GetInterface(playerObj_, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &bqItf_);
        if (r != SL_RESULT_SUCCESS) return fail("SL_IID_ANDROIDSIMPLEBUFFERQUEUE", r);
        r = (*bqItf_)->RegisterCallback(bqItf_, &SLESAudioBackend::bqCallback, this);
        if (r != SL_RESULT_SUCCESS) return fail("RegisterCallback", r);

        // Prime the queue with silence; each completion then refills via mix().
        running_.store(true);
        for (int i = 0; i < kNumBuffers; ++i) {
            std::memset(buffers_[i], 0, sizeof(buffers_[i]));
            (*bqItf_)->Enqueue(bqItf_, buffers_[i], sizeof(buffers_[i]));
        }
        next_ = 0;

        r = (*playItf_)->SetPlayState(playItf_, SL_PLAYSTATE_PLAYING);
        if (r != SL_RESULT_SUCCESS) return fail("SetPlayState(PLAYING)", r);
        FLOGI("Audio: OpenSL ES started (%d Hz, %d x %d frames)", sampleRate, kNumBuffers, kFrames);
        return true;
    }

    void stop() override {
        running_.store(false);
        if (playItf_) (*playItf_)->SetPlayState(playItf_, SL_PLAYSTATE_STOPPED);
        if (bqItf_) (*bqItf_)->Clear(bqItf_);
        // Destroying the player blocks until any in-flight callback has returned.
        if (playerObj_) (*playerObj_)->Destroy(playerObj_);
        playerObj_ = nullptr;
        playItf_ = nullptr;
        bqItf_ = nullptr;
        if (outputMixObj_) (*outputMixObj_)->Destroy(outputMixObj_);
        outputMixObj_ = nullptr;
        if (engineObj_) (*engineObj_)->Destroy(engineObj_);
        engineObj_ = nullptr;
        engineItf_ = nullptr;
    }

    void pause() override {
        if (playItf_) (*playItf_)->SetPlayState(playItf_, SL_PLAYSTATE_PAUSED);
    }

    void resume() override {
        if (playItf_) (*playItf_)->SetPlayState(playItf_, SL_PLAYSTATE_PLAYING);
    }

private:
    static constexpr int kNumBuffers = 3;
    static constexpr int kFrames = 1024;

    static void bqCallback(SLAndroidSimpleBufferQueueItf bq, void* ctx) {
        static_cast<SLESAudioBackend*>(ctx)->onBufferDone(bq);
    }

    void onBufferDone(SLAndroidSimpleBufferQueueItf bq) {
        if (!running_.load()) return;
        int16_t* buf = buffers_[next_];
        next_ = (next_ + 1) % kNumBuffers;
        engine_->mix(buf, kFrames);
        (*bq)->Enqueue(bq, buf, sizeof(buffers_[0]));
    }

    bool fail(const char* what, SLresult r) {
        FLOGE("Audio: OpenSL ES %s failed (0x%x)", what, static_cast<unsigned>(r));
        stop();
        return false;
    }

    AudioEngine* engine_;
    int sampleRate_ = 44100;
    SLObjectItf engineObj_ = nullptr;
    SLEngineItf engineItf_ = nullptr;
    SLObjectItf outputMixObj_ = nullptr;
    SLObjectItf playerObj_ = nullptr;
    SLPlayItf playItf_ = nullptr;
    SLAndroidSimpleBufferQueueItf bqItf_ = nullptr;
    std::atomic<bool> running_{false};
    int next_ = 0;
    int16_t buffers_[kNumBuffers][kFrames * 2] = {};
};

}  // namespace

std::unique_ptr<AudioBackend> createPlatformAudioBackend(AudioEngine* engine) {
    return std::unique_ptr<AudioBackend>(new SLESAudioBackend(engine));
}

}  // namespace forge

#else  // !__ANDROID__

namespace forge {

namespace {

// Silent backend for host builds: never pulls audio. Tests drive mix() directly.
class NullAudioBackend final : public AudioBackend {
public:
    bool start(int sampleRate) override {
        (void)sampleRate;
        return true;
    }
    void stop() override {}
    void pause() override {}
    void resume() override {}
};

}  // namespace

std::unique_ptr<AudioBackend> createPlatformAudioBackend(AudioEngine* engine) {
    (void)engine;
    return std::unique_ptr<AudioBackend>(new NullAudioBackend());
}

}  // namespace forge

#endif  // __ANDROID__
