package com.forgecraft.game

import android.annotation.SuppressLint
import android.content.Context
import android.opengl.GLSurfaceView
import android.view.MotionEvent
import javax.microedition.khronos.egl.EGL10
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.egl.EGLContext
import javax.microedition.khronos.egl.EGLDisplay
import javax.microedition.khronos.opengles.GL10

@SuppressLint("ViewConstructor")
class ForgeGLSurfaceView(
    context: Context,
    private val bridge: NativeBridge
) : GLSurfaceView(context), GLSurfaceView.Renderer {

    init {
        // Request RGBA8888 + 16-bit depth buffer compatible with OpenGL ES 2.0 & ES 3.0 GPUs.
        setEGLConfigChooser(8, 8, 8, 8, 16, 0)
        // Prefer OpenGL ES 3.0 when supported by device GPU, seamlessly falling back to OpenGL ES 2.0 baseline.
        setEGLContextFactory(object : EGLContextFactory {
            private val EGL_CONTEXT_CLIENT_VERSION = 0x3098

            override fun createContext(egl: EGL10, display: EGLDisplay, config: EGLConfig): EGLContext {
                val attrs3 = intArrayOf(EGL_CONTEXT_CLIENT_VERSION, 3, EGL10.EGL_NONE)
                val ctx3 = egl.eglCreateContext(display, config, EGL10.EGL_NO_CONTEXT, attrs3)
                if (ctx3 != null && ctx3 != EGL10.EGL_NO_CONTEXT && egl.eglGetError() == EGL10.EGL_SUCCESS) {
                    return ctx3
                }
                val attrs2 = intArrayOf(EGL_CONTEXT_CLIENT_VERSION, 2, EGL10.EGL_NONE)
                return egl.eglCreateContext(display, config, EGL10.EGL_NO_CONTEXT, attrs2)
            }

            override fun destroyContext(egl: EGL10, display: EGLDisplay, context: EGLContext) {
                egl.eglDestroyContext(display, context)
            }
        })
        preserveEGLContextOnPause = true
        setRenderer(this)
        renderMode = RENDERMODE_CONTINUOUSLY
        isFocusable = true
        isFocusableInTouchMode = true
    }

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        bridge.nativeOnSurfaceCreated()
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        bridge.nativeOnSurfaceChanged(width, height)
    }

    override fun onDrawFrame(gl: GL10?) {
        bridge.nativeOnDrawFrame()
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val idx = event.actionIndex
                val pid = event.getPointerId(idx)
                val x = event.getX(idx)
                val y = event.getY(idx)
                queueEvent { bridge.nativeOnTouch(0, pid, x, y) }
            }
            MotionEvent.ACTION_MOVE -> {
                val count = event.pointerCount
                val ids = IntArray(count) { event.getPointerId(it) }
                val xs = FloatArray(count) { event.getX(it) }
                val ys = FloatArray(count) { event.getY(it) }
                queueEvent {
                    for (i in 0 until count) {
                        bridge.nativeOnTouch(1, ids[i], xs[i], ys[i])
                    }
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val idx = event.actionIndex
                val pid = event.getPointerId(idx)
                val x = event.getX(idx)
                val y = event.getY(idx)
                queueEvent { bridge.nativeOnTouch(2, pid, x, y) }
            }
            MotionEvent.ACTION_CANCEL -> {
                val count = event.pointerCount
                val ids = IntArray(count) { event.getPointerId(it) }
                queueEvent {
                    for (pid in ids) {
                        bridge.nativeOnTouch(3, pid, 0f, 0f)
                    }
                }
            }
        }
        return true
    }
}
