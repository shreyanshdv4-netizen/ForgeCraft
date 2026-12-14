package com.forgecraft.game

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.os.Build
import android.os.Bundle
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.text.InputType
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.widget.EditText

class MainActivity : Activity(), NativeBridge.HostCallbacks {

    private lateinit var bridge: NativeBridge
    private lateinit var glView: ForgeGLSurfaceView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        bridge = NativeBridge(this)
        bridge.nativeInit(assets, filesDir.absolutePath)

        glView = ForgeGLSurfaceView(this, bridge)
        setContentView(glView)
        applyImmersiveFullscreen()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) applyImmersiveFullscreen()
    }

    private fun applyImmersiveFullscreen() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false)
            window.insetsController?.let { ctrl ->
                ctrl.hide(WindowInsets.Type.statusBars() or WindowInsets.Type.navigationBars())
                ctrl.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        } else {
            @Suppress("DEPRECATION")
            window.decorView.systemUiVisibility = (
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    or View.SYSTEM_UI_FLAG_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    or View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                )
        }
    }

    override fun onPause() {
        bridge.nativeOnPause()
        glView.onPause()
        super.onPause()
    }

    override fun onResume() {
        super.onResume()
        glView.onResume()
        bridge.nativeOnResume()
        applyImmersiveFullscreen()
    }

    override fun onDestroy() {
        bridge.nativeDestroy()
        super.onDestroy()
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        val consumed = bridge.nativeOnBackPressed()
        if (!consumed) {
            @Suppress("DEPRECATION")
            super.onBackPressed()
        }
    }

    override fun requestTextInput(requestId: Int, title: String, initial: String) {
        runOnUiThread {
            if (isFinishing || isDestroyed) return@runOnUiThread
            val input = EditText(this).apply {
                inputType = InputType.TYPE_CLASS_TEXT
                setText(initial)
                setSelection(text.length)
                setSingleLine(true)
            }
            AlertDialog.Builder(this)
                .setTitle(title)
                .setView(input)
                .setPositiveButton("OK") { _, _ ->
                    val result = input.text?.toString()?.trim() ?: ""
                    glView.queueEvent {
                        bridge.nativeOnTextInput(requestId, result)
                    }
                    applyImmersiveFullscreen()
                }
                .setNegativeButton("Cancel") { _, _ ->
                    applyImmersiveFullscreen()
                }
                .setOnDismissListener {
                    applyImmersiveFullscreen()
                }
                .show()
        }
    }

    override fun vibrate(durationMs: Int) {
        if (durationMs <= 0) return
        try {
            val vib: Vibrator? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                val vm = getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
                vm?.defaultVibrator
            } else {
                @Suppress("DEPRECATION")
                getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            }
            if (vib != null && vib.hasVibrator()) {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    vib.vibrate(VibrationEffect.createOneShot(durationMs.toLong(), VibrationEffect.DEFAULT_AMPLITUDE))
                } else {
                    @Suppress("DEPRECATION")
                    vib.vibrate(durationMs.toLong())
                }
            }
        } catch (_: Throwable) {
        }
    }

    override fun quitApp() {
        runOnUiThread {
            finish()
        }
    }
}
