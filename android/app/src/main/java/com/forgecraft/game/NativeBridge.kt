package com.forgecraft.game

import android.content.res.AssetManager

class NativeBridge(private val listener: HostCallbacks) {

    interface HostCallbacks {
        fun requestTextInput(requestId: Int, title: String, initial: String)
        fun vibrate(durationMs: Int)
        fun quitApp()
    }

    companion object {
        init {
            System.loadLibrary("forgecraft")
        }
    }

    external fun nativeInit(assetManager: AssetManager, storageDir: String)
    external fun nativeDestroy()
    external fun nativeOnSurfaceCreated()
    external fun nativeOnSurfaceChanged(width: Int, height: Int)
    external fun nativeOnDrawFrame()
    external fun nativeOnPause()
    external fun nativeOnResume()
    external fun nativeOnBackPressed(): Boolean
    external fun nativeOnTouch(action: Int, pointerId: Int, x: Float, y: Float)
    external fun nativeOnTextInput(requestId: Int, text: String)

    // Invoked from C++ Forge Engine (potentially on GL thread):
    fun onNativeRequestTextInput(requestId: Int, title: String, initial: String) {
        listener.requestTextInput(requestId, title, initial)
    }

    fun onNativeVibrate(durationMs: Int) {
        listener.vibrate(durationMs)
    }

    fun onNativeQuit() {
        listener.quitApp()
    }
}
