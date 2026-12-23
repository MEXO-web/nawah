#pragma once
#include <GLES3/gl3.h>
#include <vector>

namespace nawah {

// The transforms of every placement of one file, in one buffer.
//
// A street is a handful of files placed many times: seventy buildings from five
// families, twenty cars from eight models. Drawing each placement on its own
// costs a draw call per primitive per placement, and the driver's cost per call
// does not fall as the call gets smaller. This buffer is what turns those into
// one call per primitive: the GPU reads a transform per instance instead of the
// CPU re-issuing the same bind.
class InstanceBatch {
public:
    InstanceBatch() : buffer_(0), count_(0), capacity_(0) {}
    ~InstanceBatch();

    InstanceBatch(const InstanceBatch&) = delete;
    InstanceBatch& operator=(const InstanceBatch&) = delete;

    // `matrices` is count * 16 floats, column-major, the same layout Mat4 uses.
    void Upload(const float* matrices, int count);
    void Destroy();

    // Attributes 4 to 7 carry the four columns of the instance matrix. They are
    // enabled on the vertex array object passed in and left enabled: the caller
    // detaches them with Detach when the group is done, or the next draw of that
    // mesh would read a transform that belongs to another group.
    void AttachTo(GLuint vao) const;
    static void DetachFrom(GLuint vao);

    int Count() const { return count_; }

private:
    GLuint buffer_;
    int count_;
    size_t capacity_;
};

} // namespace nawah
