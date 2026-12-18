#pragma once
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

    void SetMat4(const char* name, const Mat4& value) const;

private:
    GLuint Compile(GLenum type, const char* source) const;
    GLuint program_;
};

} // namespace nawah
