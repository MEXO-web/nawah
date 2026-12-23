#include "InstanceBatch.h"

#include <cstddef>

namespace nawah {

InstanceBatch::~InstanceBatch() { Destroy(); }

void InstanceBatch::Upload(const float* matrices, int count) {
    if (matrices == nullptr || count <= 0) { count_ = 0; return; }
    if (buffer_ == 0) glGenBuffers(1, &buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    const size_t bytes = static_cast<size_t>(count) * 16 * sizeof(float);
    if (bytes > capacity_) {
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(bytes), matrices, GL_STATIC_DRAW);
        capacity_ = bytes;
    } else {
        // Same size or smaller: overwrite in place. A street re-sent every frame
        // would otherwise reallocate the whole buffer sixty times a second.
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), matrices);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    count_ = count;
}

void InstanceBatch::AttachTo(GLuint vao) const {
    if (buffer_ == 0 || vao == 0) return;
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    for (int column = 0; column < 4; ++column) {
        const GLuint location = static_cast<GLuint>(4 + column);
        glEnableVertexAttribArray(location);
        glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 16,
                              reinterpret_cast<void*>(static_cast<size_t>(column) * sizeof(float) * 4));
        glVertexAttribDivisor(location, 1);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void InstanceBatch::DetachFrom(GLuint vao) {
    if (vao == 0) return;
    glBindVertexArray(vao);
    for (GLuint location = 4; location <= 7; ++location) {
        glVertexAttribDivisor(location, 0);
        glDisableVertexAttribArray(location);
    }
    glBindVertexArray(0);
}

void InstanceBatch::Destroy() {
    if (buffer_ != 0) { glDeleteBuffers(1, &buffer_); buffer_ = 0; }
    count_ = 0;
    capacity_ = 0;
}

} // namespace nawah
