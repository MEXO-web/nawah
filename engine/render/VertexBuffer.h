#pragma once
#include <string>

#include <GLES3/gl3.h>
#include "../asset/Gltf.h"

namespace nawah {

// The vertex side of one glTF vertex array: position, normal and texture
// coordinates in three buffers. Several draw calls can share it, which is what a
// city with one vertex array and six material parts does.
class VertexBuffer {
public:
    VertexBuffer() : count_(0), hasUv_(false) {
        position_ = normal_ = uv_ = 0;
    }
    ~VertexBuffer();

    bool Upload(const VertexSet& set, const IndexSet* indicesForNormals, std::string* error);
    void Destroy();

    GLuint PositionBuffer() const { return position_; }
    GLuint NormalBuffer() const { return normal_; }
    GLuint UvBuffer() const { return uv_; }
    int Count() const { return count_; }
    bool HasUv() const { return hasUv_; }

private:
    GLuint position_;
    GLuint normal_;
    GLuint uv_;
    int count_;
    bool hasUv_;
};

} // namespace nawah
