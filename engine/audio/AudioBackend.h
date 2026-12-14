// Forge Engine - platform audio output backend factory.
// Android: OpenSL ES buffer-queue player. Other platforms: silent null backend.
#pragma once
#include <memory>

#include "Audio.h"

namespace forge {

// Creates the output backend for the current platform. The backend pulls
// audio by calling engine->mix() from its own thread once started.
std::unique_ptr<AudioBackend> createPlatformAudioBackend(AudioEngine* engine);

}  // namespace forge
