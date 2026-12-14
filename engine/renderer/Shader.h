// Forge Engine - GLSL ES shader compiler and program wrapper.
#pragma once
#include <string>
#include "../core/Math.h"
#include "../core/Platform.h"
#include "GLHeaders.h"

namespace forge {

class ShaderProgram {
public:
    ShaderProgram() = default;
    ~ShaderProgram();

    ShaderProgram(const ShaderProgram&) = delete;
    ShaderProgram& operator=(const ShaderProgram&) = delete;

    bool compile(const char* vertSrc, const char* fragSrc, const char* debugName = "shader");
    bool loadFromAssets(Platform& platform,
                        const char* vertAssetPath,
                        const char* fragAssetPath,
                        const char* fallbackVert,
                        const char* fallbackFrag);
    void destroy();

    void use() const { glUseProgram(program_); }
    GLuint id() const { return program_; }
    bool valid() const { return program_ != 0; }

    GLint attrib(const char* name) const { return glGetAttribLocation(program_, name); }
    GLint uniform(const char* name) const { return glGetUniformLocation(program_, name); }

    void setMat4(GLint loc, const Mat4& m) const {
        if (loc >= 0) glUniformMatrix4fv(loc, 1, GL_FALSE, m.m);
    }
    void setVec3(GLint loc, const Vec3& v) const {
        if (loc >= 0) glUniform3f(loc, v.x, v.y, v.z);
    }
    void setVec4(GLint loc, float x, float y, float z, float w) const {
        if (loc >= 0) glUniform4f(loc, x, y, z, w);
    }
    void setFloat(GLint loc, float v) const {
        if (loc >= 0) glUniform1f(loc, v);
    }
    void setInt(GLint loc, int v) const {
        if (loc >= 0) glUniform1i(loc, v);
    }

private:
    GLuint program_ = 0;
};

}  // namespace forge
