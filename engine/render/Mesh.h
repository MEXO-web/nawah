#pragma once
#include <GLES3/gl3.h>

namespace nawah {

// A static indexed mesh living on the GPU: one vertex buffer, one index buffer,
// one vertex array object. Interleaved layout: position (3 floats), colour (3 floats).
class Mesh {
public:
    Mesh() : vao_(0), vbo_(0), ibo_(0), indexCount_(0) {}
    ~Mesh();

    bool Upload(const float* vertices, int vertexCount, const unsigned short* indices, int indexCount);
    void Destroy();
    void Draw() const;

private:
    GLuint vao_;
    GLuint vbo_;
    GLuint ibo_;
    GLsizei indexCount_;
};

} // namespace nawah
