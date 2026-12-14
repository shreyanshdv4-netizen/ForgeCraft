// Forge Engine - platform abstraction layer.
// Every OS-specific service the engine needs goes through this interface so
// the whole engine can run on Android (AAssetManager, OpenSL ES) and on a
// desktop host (plain files, headless EGL) for automated testing.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace forge {

class Platform {
public:
    virtual ~Platform() = default;
    // Read a file bundled with the app (Android: APK assets/, host: assets dir).
    virtual bool readAsset(const std::string& path, std::vector<uint8_t>& out) = 0;
    // Writable directory for saves/settings (no trailing slash).
    virtual std::string storageDir() = 0;
    // Ask the OS for a line of text (world name / seed). Result is delivered
    // asynchronously through Game::onTextInput(requestId, text).
    virtual void requestTextInput(int requestId, const std::string& title, const std::string& initial) = 0;
    // Optional haptic feedback.
    virtual void vibrate(int ms) { (void)ms; }
    // Close the application.
    virtual void quit() {}
};

}  // namespace forge
