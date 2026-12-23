#include "Mesh.h"

#include <cstddef>

namespace nawah {

Mesh::~Mesh() { Destroy(); }

bool Mesh::Build(const VertexBuffer& vertices, const IndexSet* indices) {
    Destroy();

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);

    glBindBuffer(GL_ARRAY_BUFFER, vertices.PositionBuffer());
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, static_cast<void*>(0));

    glBindBuffer(GL_ARRAY_BUFFER, vertices.NormalBuffer());
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, static_cast<void*>(0));

    if (vertices.HasUv() && vertices.UvBuffer() != 0) {
        glBindBuffer(GL_ARRAY_BUFFER, vertices.UvBuffer());
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, static_cast<void*>(0));
    } else {
        // A constant attribute keeps the shader valid for models without UVs.
        glDisableVertexAttribArray(2);
        glVertexAttrib2f(2, 0.0f, 0.0f);
    }

    if (vertices.HasUv1() && vertices.Uv1Buffer() != 0) {
        glBindBuffer(GL_ARRAY_BUFFER, vertices.Uv1Buffer());
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, static_cast<void*>(0));
        hasUv1_ = true;
    } else {
        glDisableVertexAttribArray(3);
        glVertexAttrib2f(3, 0.0f, 0.0f);
        hasUv1_ = false;
    }

    // Skin weights. Slot 4 is the four joint indices and slot 5 the four weights;
    // a mesh that has none still feeds a constant, so one program draws both a
    // building and a person without a second shader.
    if (vertices.HasSkin() && vertices.JointsBuffer() != 0 && vertices.WeightsBuffer() != 0) {
        glBindBuffer(GL_ARRAY_BUFFER, vertices.JointsBuffer());
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 4, static_cast<void*>(0));
        glBindBuffer(GL_ARRAY_BUFFER, vertices.WeightsBuffer());
        glEnableVertexAttribArray(5);
        glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 4, static_cast<void*>(0));
        hasSkin_ = true;
    } else {
        glDisableVertexAttribArray(4);
        glVertexAttrib4f(4, 0.0f, 0.0f, 0.0f, 0.0f);
        glDisableVertexAttribArray(5);
        glVertexAttrib4f(5, 0.0f, 0.0f, 0.0f, 0.0f);
        hasSkin_ = false;
    }

    if (indices != nullptr && indices->data != nullptr) {
        glGenBuffers(1, &ibo_);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
        const int elementSize = (indices->componentType == GL_UNSIGNED_INT) ? 4
                              : (indices->componentType == GL_UNSIGNED_SHORT ? 2 : 1);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(elementSize) * indices->count,
                     indices->data, GL_STATIC_DRAW);
        count_ = indices->count;
        indexed_ = true;
        indexType_ = static_cast<GLenum>(indices->componentType);
    } else {
        count_ = vertices.Count();
        indexed_ = false;
    }

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

Mesh::Mesh(Mesh&& other) noexcept
    : vao_(other.vao_), ibo_(other.ibo_), count_(other.count_), indexed_(other.indexed_),
      indexType_(other.indexType_), hasUv1_(other.hasUv1_), hasSkin_(other.hasSkin_) {
    other.vao_ = 0;
    other.ibo_ = 0;
    other.count_ = 0;
    other.indexed_ = false;
}

Mesh& Mesh::operator=(Mesh&& other) noexcept {
    if (this == &other) return *this;
    Destroy();
    vao_ = other.vao_;
    ibo_ = other.ibo_;
    count_ = other.count_;
    indexed_ = other.indexed_;
    indexType_ = other.indexType_;
    hasUv1_ = other.hasUv1_;
    hasSkin_ = other.hasSkin_;
    other.vao_ = 0;
    other.ibo_ = 0;
    other.count_ = 0;
    other.indexed_ = false;
    return *this;
}

void Mesh::Destroy() {
    if (ibo_ != 0) { glDeleteBuffers(1, &ibo_); ibo_ = 0; }
    if (vao_ != 0) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    count_ = 0;
    indexed_ = false;
}

void Mesh::Draw() const {
    if (vao_ == 0 || count_ == 0) return;
    glBindVertexArray(vao_);
    if (indexed_) glDrawElements(GL_TRIANGLES, count_, indexType_, nullptr);
    else glDrawArrays(GL_TRIANGLES, 0, count_);
    glBindVertexArray(0);
}

} // namespace nawah
