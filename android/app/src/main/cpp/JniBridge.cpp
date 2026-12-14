// Forge Craft - Android JNI bridge connecting Kotlin Activity/GLSurfaceView to C++ Forge Engine.
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <jni.h>

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/Game.h"
#include "core/Log.h"
#include "core/Platform.h"

namespace {

JavaVM* gVm = nullptr;

class AndroidPlatform final : public forge::Platform {
public:
    AndroidPlatform(JNIEnv* env, jobject assetMgrJava, const std::string& storagePath, jobject bridgeGlobal)
        : storageDir_(storagePath), bridgeObj_(bridgeGlobal) {
        assetMgrRef_ = env->NewGlobalRef(assetMgrJava);
        assetMgr_ = AAssetManager_fromJava(env, assetMgrRef_);
        jclass cls = env->GetObjectClass(bridgeObj_);
        midTextInput_ = env->GetMethodID(cls, "onNativeRequestTextInput", "(ILjava/lang/String;Ljava/lang/String;)V");
        midVibrate_   = env->GetMethodID(cls, "onNativeVibrate", "(I)V");
        midQuit_      = env->GetMethodID(cls, "onNativeQuit", "()V");
    }

    ~AndroidPlatform() override {
        JNIEnv* env = attachEnv();
        if (env) {
            if (bridgeObj_) env->DeleteGlobalRef(bridgeObj_);
            if (assetMgrRef_) env->DeleteGlobalRef(assetMgrRef_);
        }
    }

    bool readAsset(const std::string& path, std::vector<uint8_t>& out) override {
        out.clear();
        if (!assetMgr_) return false;
        AAsset* a = AAssetManager_open(assetMgr_, path.c_str(), AASSET_MODE_BUFFER);
        if (!a) return false;
        off_t len = AAsset_getLength(a);
        if (len > 0) {
            out.resize((size_t)len);
            int rd = AAsset_read(a, out.data(), (size_t)len);
            if (rd != (int)len) {
                out.clear();
                AAsset_close(a);
                return false;
            }
        }
        AAsset_close(a);
        return !out.empty();
    }

    std::string storageDir() override { return storageDir_; }

    void requestTextInput(int requestId, const std::string& title, const std::string& initial) override {
        JNIEnv* env = attachEnv();
        if (!env || !bridgeObj_ || !midTextInput_) return;
        jstring jTitle = env->NewStringUTF(title.c_str());
        jstring jInit  = env->NewStringUTF(initial.c_str());
        env->CallVoidMethod(bridgeObj_, midTextInput_, (jint)requestId, jTitle, jInit);
        env->DeleteLocalRef(jTitle);
        env->DeleteLocalRef(jInit);
    }

    void vibrate(int ms) override {
        JNIEnv* env = attachEnv();
        if (!env || !bridgeObj_ || !midVibrate_) return;
        env->CallVoidMethod(bridgeObj_, midVibrate_, (jint)ms);
    }

    void quit() override {
        JNIEnv* env = attachEnv();
        if (!env || !bridgeObj_ || !midQuit_) return;
        env->CallVoidMethod(bridgeObj_, midQuit_);
    }

private:
    static JNIEnv* attachEnv() {
        if (!gVm) return nullptr;
        JNIEnv* env = nullptr;
        jint st = gVm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (st == JNI_EDETACHED) {
            if (gVm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
        }
        return env;
    }

    std::string storageDir_;
    jobject assetMgrRef_ = nullptr;
    AAssetManager* assetMgr_ = nullptr;
    jobject bridgeObj_ = nullptr;
    jmethodID midTextInput_ = nullptr;
    jmethodID midVibrate_ = nullptr;
    jmethodID midQuit_ = nullptr;
};

std::mutex gEngineMutex;
std::unique_ptr<AndroidPlatform> gPlatform;
std::unique_ptr<forge::Game> gGame;
std::chrono::steady_clock::time_point gLastTick;
bool gHasTick = false;

std::string jstringToStd(JNIEnv* env, jstring s) {
    if (!s) return {};
    const char* utf = env->GetStringUTFChars(s, nullptr);
    if (!utf) return {};
    std::string res(utf);
    env->ReleaseStringUTFChars(s, utf);
    return res;
}

}  // namespace

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    gVm = vm;
    return JNI_VERSION_1_6;
}

extern "C" {

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeInit(JNIEnv* env,
                                                 jobject thiz,
                                                 jobject assetManager,
                                                 jstring storageDir) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (gGame) return;
    std::string dir = jstringToStd(env, storageDir);
    jobject bridgeGlobal = env->NewGlobalRef(thiz);
    gPlatform = std::make_unique<AndroidPlatform>(env, assetManager, dir, bridgeGlobal);
    gGame = std::make_unique<forge::Game>(*gPlatform);
    gHasTick = false;
    FLOGI("Forge Engine initialized (storage=%s)", dir.c_str());
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeDestroy(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    gGame.reset();
    gPlatform.reset();
    gHasTick = false;
    FLOGI("Forge Engine destroyed");
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnSurfaceCreated(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (gGame) {
        gGame->onSurfaceCreated();
        gHasTick = false;
    }
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnSurfaceChanged(JNIEnv*, jobject, jint width, jint height) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (gGame) gGame->onSurfaceChanged((int)width, (int)height);
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnDrawFrame(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (!gGame) return;
    auto now = std::chrono::steady_clock::now();
    float dt = 1.f / 60.f;
    if (gHasTick) {
        dt = std::chrono::duration<float>(now - gLastTick).count();
    }
    gLastTick = now;
    gHasTick = true;
    gGame->stepFrame(dt);
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnPause(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (gGame) gGame->onPause();
    gHasTick = false;
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnResume(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (gGame) gGame->onResume();
    gHasTick = false;
}

JNIEXPORT jboolean JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnBackPressed(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (!gGame) return JNI_FALSE;
    return gGame->onBackPressed() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnTouch(JNIEnv*,
                                                    jobject,
                                                    jint action,
                                                    jint pointerId,
                                                    jfloat x,
                                                    jfloat y) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (!gGame) return;
    forge::TouchAction act = forge::TouchAction::Down;
    switch (action) {
        case 0: act = forge::TouchAction::Down; break;
        case 1: act = forge::TouchAction::Move; break;
        case 2: act = forge::TouchAction::Up; break;
        default: act = forge::TouchAction::Cancel; break;
    }
    gGame->onTouch(act, (int)pointerId, (float)x, (float)y);
}

JNIEXPORT void JNICALL
Java_com_forgecraft_game_NativeBridge_nativeOnTextInput(JNIEnv* env,
                                                        jobject,
                                                        jint requestId,
                                                        jstring text) {
    std::lock_guard<std::mutex> lk(gEngineMutex);
    if (!gGame) return;
    gGame->onTextInput((int)requestId, jstringToStd(env, text));
}

}  // extern "C"
