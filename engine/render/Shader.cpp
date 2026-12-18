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
        char log[512];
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
    glBindAttribLocation(program_, 0, "aPos");
    glBindAttribLocation(program_, 1, "aColor");
    glLinkProgram(program_);

    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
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
}

void Shader::Use() const { glUseProgram(program_); }

void Shader::SetMat4(const char* name, const Mat4& value) const {
    GLint location = glGetUniformLocation(program_, name);
    if (location >= 0) glUniformMatrix4fv(location, 1, GL_FALSE, value.m);
}

} // namespace nawah
