#include "Shader.h"
#include <cstdio>

namespace nawah {

Shader::~Shader() { Destroy(); }

GLuint Shader::Compile(GLenum type, const char* source) const {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::fprintf(stderr, "shader compile failed: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool Shader::Build(const char* vertexSource, const char* fragmentSource) {
    GLuint vs = Compile(GL_VERTEX_SHADER, vertexSource);
    if (vs == 0) return false;
    GLuint fs = Compile(GL_FRAGMENT_SHADER, fragmentSource);
    if (fs == 0) { glDeleteShader(vs); return false; }

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);

    // Fixed attribute slots, so a mesh never has to look anything up.
    glBindAttribLocation(program_, 0, "aPos");
    glBindAttribLocation(program_, 1, "aNormal");
    glBindAttribLocation(program_, 2, "aUv");
    glBindAttribLocation(program_, 3, "aUv1");
    glBindAttribLocation(program_, 4, "aJoints");
    glBindAttribLocation(program_, 5, "aWeights");
    glLinkProgram(program_);

    glDeleteShader(vs);
    glDeleteShader(fs);
    locations_.clear();

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
        std::fprintf(stderr, "program link failed: %s\n", log);
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }
    return true;
}

void Shader::Destroy() {
    if (program_ != 0) {
        glDeleteProgram(program_);
        program_ = 0;
    }
    locations_.clear();
}

void Shader::Use() const { glUseProgram(program_); }

GLint Shader::Location(const char* name) const {
    auto it = locations_.find(name);
    if (it != locations_.end()) return it->second;
    const GLint location = glGetUniformLocation(program_, name);
    locations_.emplace(name, location);
    return location;
}

void Shader::SetMat4(const char* name, const Mat4& value) const {
    const GLint location = Location(name);
    if (location >= 0) glUniformMatrix4fv(location, 1, GL_FALSE, value.m);
}

void Shader::SetMat4Array(const char* name, const float* values, int count) const {
    if (values == nullptr || count <= 0) return;
    const GLint location = Location(name);
    if (location >= 0) glUniformMatrix4fv(location, count, GL_FALSE, values);
}

void Shader::BindUniformBlock(const char* name, int binding) const {
    if (program_ == 0) return;
    const GLuint index = glGetUniformBlockIndex(program_, name);
    if (index != GL_INVALID_INDEX) glUniformBlockBinding(program_, index, static_cast<GLuint>(binding));
}

void Shader::SetMat3(const char* name, const Mat3& value) const {
    const GLint location = Location(name);
    if (location >= 0) glUniformMatrix3fv(location, 1, GL_FALSE, value.m);
}

void Shader::SetVec2(const char* name, float x, float y) const {
    const GLint location = Location(name);
    if (location >= 0) glUniform2f(location, x, y);
}

void Shader::SetVec3(const char* name, const Vec3& value) const {
    const GLint location = Location(name);
    if (location >= 0) glUniform3f(location, value.x, value.y, value.z);
}

void Shader::SetVec4(const char* name, const Vec4& value) const {
    const GLint location = Location(name);
    if (location >= 0) glUniform4f(location, value.x, value.y, value.z, value.w);
}

void Shader::SetFloat(const char* name, float value) const {
    const GLint location = Location(name);
    if (location >= 0) glUniform1f(location, value);
}

void Shader::SetInt(const char* name, int value) const {
    const GLint location = Location(name);
    if (location >= 0) glUniform1i(location, value);
}

} // namespace nawah
