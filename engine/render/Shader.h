#pragma once
#include <string>
#include <unordered_map>

#include <GLES3/gl3.h>
#include "../math/Math.h"

namespace nawah {

// One compiled and linked GL program. Source is GLSL ES 3.00.
class Shader {
public:
    Shader() : program_(0) {}
    ~Shader();

    bool Build(const char* vertexSource, const char* fragmentSource);
    void Destroy();
    void Use() const;

    // Uniform setters. A missing uniform is not an error: a shader is free to
    // ignore anything the renderer offers it.
    void SetMat4(const char* name, const Mat4& value) const;
    void SetMat3(const char* name, const Mat3& value) const;
    void SetVec2(const char* name, float x, float y) const;
    void SetVec3(const char* name, const Vec3& value) const;
    void SetVec4(const char* name, const Vec4& value) const;
    void SetFloat(const char* name, float value) const;
    void SetInt(const char* name, int value) const;

    GLuint Program() const { return program_; }

private:
    GLuint Compile(GLenum type, const char* source) const;
    GLint Location(const char* name) const;

    GLuint program_;
    mutable std::unordered_map<std::string, GLint> locations_;
};

} // namespace nawah
