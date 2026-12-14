// Forge Engine - OpenGL ES 2.0 baseline headers with runtime ES 3.0 capability detection.
#pragma once
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#ifndef GL_UNSIGNED_INT
#define GL_UNSIGNED_INT 0x1405
#endif

namespace forge {

struct GLCaps {
    bool isGLES3 = false;
    bool uint32Indices = false;
    int maxTextureSize = 2048;

    void detect();
};

}  // namespace forge
