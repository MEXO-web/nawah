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
    // A uniform array of matrices, in one call: a joint palette is uploaded every
    // frame for every person on the pavement, and one glUniformMatrix4fv for the
    // whole array is the difference between a pose and a stutter.
    void SetMat4Array(const char* name, const float* values, int count) const;
    void SetMat3(const char* name, const Mat3& value) const;
    void SetVec2(const char* name, float x, float y) const;
    void SetVec3(const char* name, const Vec3& value) const;
    void SetVec4(const char* name, const Vec4& value) const;
    void SetFloat(const char* name, float value) const;
    void SetInt(const char* name, int value) const;
    // Point a named uniform block at a binding slot. A scanned human rig carries
    // far more joints than the vertex uniform budget holds, so its palette goes
    // through a buffer object and the shader reads it as a block.
    void BindUniformBlock(const char* name, int binding) const;

    GLuint Program() const { return program_; }

private:
    GLuint Compile(GLenum type, const char* source) const;
    GLint Location(const char* name) const;

    GLuint program_;
    mutable std::unordered_map<std::string, GLint> locations_;
};

} // namespace nawah
