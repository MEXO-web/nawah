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
    VertexBuffer() : count_(0), hasUv_(false), hasUv1_(false), hasSkin_(false) {
        position_ = normal_ = uv_ = uv1_ = joints_ = weights_ = 0;
    }
    ~VertexBuffer();

    // These own GL handles. A copy would be two objects destroying one buffer, so
    // copying is deleted and moving transfers ownership; a std::vector of them can
    // still grow without freeing what it moved from.
    VertexBuffer(const VertexBuffer&) = delete;
    VertexBuffer& operator=(const VertexBuffer&) = delete;
    VertexBuffer(VertexBuffer&& other) noexcept;
    VertexBuffer& operator=(VertexBuffer&& other) noexcept;

    bool Upload(const VertexSet& set, const IndexSet* indicesForNormals, std::string* error);
    void Destroy();

    GLuint PositionBuffer() const { return position_; }
    GLuint NormalBuffer() const { return normal_; }
    GLuint UvBuffer() const { return uv_; }
    GLuint Uv1Buffer() const { return uv1_; }
    // Skinning inputs, converted to float on the way in: the file may write joint
    // indices as bytes or shorts and weights as normalised integers, and a shader
    // that has to know which is which is a shader that gets it wrong once per
    // exporter.
    GLuint JointsBuffer() const { return joints_; }
    GLuint WeightsBuffer() const { return weights_; }
    int Count() const { return count_; }
    bool HasUv() const { return hasUv_; }
    bool HasUv1() const { return hasUv1_; }
    bool HasSkin() const { return hasSkin_; }

private:
    GLuint position_;
    GLuint normal_;
    GLuint uv_;
    GLuint uv1_;
    GLuint joints_;
    GLuint weights_;
    int count_;
    bool hasUv_;
    bool hasUv1_;
    bool hasSkin_;
};

} // namespace nawah
