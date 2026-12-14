#include "Shader.h"

#include <cstring>
#include <vector>

#include "../core/Log.h"

namespace forge {

void GLCaps::detect() {
    const char* ver = (const char*)glGetString(GL_VERSION);
    const char* ext = (const char*)glGetString(GL_EXTENSIONS);
    isGLES3 = (ver && (std::strstr(ver, "OpenGL ES 3.") != nullptr || std::strstr(ver, "OpenGL ES-CM 3.") != nullptr));
    uint32Indices = isGLES3 || (ext && std::strstr(ext, "GL_OES_element_index_uint") != nullptr);
    GLint mts = 2048;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &mts);
    maxTextureSize = (int)mts;
    FLOGI("GL_VERSION='%s' GLES3=%d uint32Idx=%d maxTex=%d",
          ver ? ver : "?", (int)isGLES3, (int)uint32Indices, maxTextureSize);
}

ShaderProgram::~ShaderProgram() { destroy(); }

void ShaderProgram::destroy() {
    if (program_ != 0) {
        glDeleteProgram(program_);
        program_ = 0;
    }
}

static GLuint compileStage(GLenum type, const char* src, const char* name) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(s, sizeof(log) - 1, nullptr, log);
        FLOGE("Shader compile failed (%s): %s", name, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool ShaderProgram::compile(const char* vertSrc, const char* fragSrc, const char* debugName) {
    destroy();
    GLuint vs = compileStage(GL_VERTEX_SHADER, vertSrc, debugName);
    if (!vs) return false;
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragSrc, debugName);
    if (!fs) { glDeleteShader(vs); return false; }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024] = {};
        glGetProgramInfoLog(prog, sizeof(log) - 1, nullptr, log);
        FLOGE("Program link failed (%s): %s", debugName, log);
        glDeleteProgram(prog);
        return false;
    }
    program_ = prog;
    return true;
}

bool ShaderProgram::loadFromAssets(Platform& platform,
                                   const char* vertAssetPath,
                                   const char* fragAssetPath,
                                   const char* fallbackVert,
                                   const char* fallbackFrag) {
    std::vector<uint8_t> vb, fb;
    std::string vs, fs;
    if (platform.readAsset(vertAssetPath, vb) && !vb.empty()) {
        vs.assign((const char*)vb.data(), vb.size());
    } else if (fallbackVert) {
        vs = fallbackVert;
    }
    if (platform.readAsset(fragAssetPath, fb) && !fb.empty()) {
        fs.assign((const char*)fb.data(), fb.size());
    } else if (fallbackFrag) {
        fs = fallbackFrag;
    }
    return compile(vs.c_str(), fs.c_str(), vertAssetPath);
}

}  // namespace forge
