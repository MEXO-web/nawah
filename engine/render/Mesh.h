#pragma once
#include <GLES3/gl3.h>
#include "VertexBuffer.h"

namespace nawah {

// One indexed draw: a vertex array object that remembers which buffers feed
// which attribute, plus the index buffer for this particular part of the model.
class Mesh {
public:
    Mesh() : vao_(0), ibo_(0), count_(0), indexed_(false), indexType_(GL_UNSIGNED_INT), hasUv1_(false), hasColor_(false) {}
    ~Mesh();

    // These own GL handles. A copy would be two objects destroying one buffer, so
    // copying is deleted and moving transfers ownership; a std::vector of them can
    // still grow without freeing what it moved from.
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& other) noexcept;
    Mesh& operator=(Mesh&& other) noexcept;

    bool Build(const VertexBuffer& vertices, const IndexSet* indices);
    bool HasVertexColor() const { return hasColor_; }
    void Destroy();
    void Draw() const;
    // One call for `instances` placements of this mesh. The instance transforms
    // come from attributes 4 to 7, which the caller has already attached.
    void DrawInstanced(GLsizei instances) const;
    GLuint Vao() const { return vao_; }

    GLsizei Count() const { return count_; }
    bool HasUv1() const { return hasUv1_; }
    bool Indexed() const { return indexed_; }

private:
    GLuint vao_;
    GLuint ibo_;
    GLsizei count_;
    bool indexed_;
    GLenum indexType_;
    bool hasUv1_;
    bool hasColor_;
};

} // namespace nawah
