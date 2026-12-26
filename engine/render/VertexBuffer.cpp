#include "VertexBuffer.h"

#include <cstring>
#include <vector>

namespace nawah {

namespace {

// glTF does not require normals. Without them nothing can be lit, so a mesh that
// arrives without them gets face normals averaged at each shared vertex. It is
// not the smooth result a modelling package would produce, but it is honest and
// it lights.
void BuildNormals(const VertexSet& set, const IndexSet* indices, std::vector<float>* out) {
    const int vertexCount = set.position.count;
    out->assign(static_cast<size_t>(vertexCount) * 3, 0.0f);

    auto position = [&](int index) {
        const float* p = reinterpret_cast<const float*>(set.position.data + static_cast<size_t>(index) * set.position.stride);
        return Vec3(p[0], p[1], p[2]);
    };

    int triangleCount = 0;
    if (indices != nullptr) triangleCount = indices->count / 3;
    else triangleCount = vertexCount / 3;

    auto indexAt = [&](int i) -> int {
        if (indices == nullptr) return i;
        if (indices->componentType == GL_UNSIGNED_INT) {
            return static_cast<int>(reinterpret_cast<const unsigned int*>(indices->data)[i]);
        }
        if (indices->componentType == GL_UNSIGNED_SHORT) {
            return static_cast<int>(reinterpret_cast<const unsigned short*>(indices->data)[i]);
        }
        return static_cast<int>(indices->data[i]);
    };

    for (int t = 0; t < triangleCount; ++t) {
        const int i0 = indexAt(t * 3 + 0);
        const int i1 = indexAt(t * 3 + 1);
        const int i2 = indexAt(t * 3 + 2);
        if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount) continue;
        const Vec3 p0 = position(i0), p1 = position(i1), p2 = position(i2);
        const Vec3 n = Cross(p1 - p0, p2 - p0);   // length is twice the area, which weights the average
        for (int index : {i0, i1, i2}) {
            (*out)[static_cast<size_t>(index) * 3 + 0] += n.x;
            (*out)[static_cast<size_t>(index) * 3 + 1] += n.y;
            (*out)[static_cast<size_t>(index) * 3 + 2] += n.z;
        }
    }

    for (int i = 0; i < vertexCount; ++i) {
        Vec3 n((*out)[static_cast<size_t>(i) * 3 + 0], (*out)[static_cast<size_t>(i) * 3 + 1], (*out)[static_cast<size_t>(i) * 3 + 2]);
        n = Normalize(n);
        if (Length(n) < 0.5f) n = Vec3(0.0f, 1.0f, 0.0f);   // a stray vertex with no triangle gets "up"
        (*out)[static_cast<size_t>(i) * 3 + 0] = n.x;
        (*out)[static_cast<size_t>(i) * 3 + 1] = n.y;
        (*out)[static_cast<size_t>(i) * 3 + 2] = n.z;
    }
}

} // namespace

VertexBuffer::~VertexBuffer() { Destroy(); }

bool VertexBuffer::Upload(const VertexSet& set, const IndexSet* indicesForNormals, std::string* error) {
    Destroy();

    if (set.position.data == nullptr || set.position.count <= 0) {
        if (error) *error = "vertex set has no positions";
        return false;
    }
    count_ = set.position.count;
    hasUv_ = set.hasUv;

    // Positions: the bytes in the file are already the layout the GPU wants, so
    // they are uploaded as they are rather than copied through a temporary.
    glGenBuffers(1, &position_);
    glBindBuffer(GL_ARRAY_BUFFER, position_);
    if (set.position.stride == static_cast<int>(sizeof(float) * 3)) {
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 3) * count_, set.position.data, GL_STATIC_DRAW);
    } else {
        std::vector<float> packed(static_cast<size_t>(count_) * 3);
        for (int i = 0; i < count_; ++i) {
            const float* p = reinterpret_cast<const float*>(set.position.data + static_cast<size_t>(i) * set.position.stride);
            packed[static_cast<size_t>(i) * 3 + 0] = p[0];
            packed[static_cast<size_t>(i) * 3 + 1] = p[1];
            packed[static_cast<size_t>(i) * 3 + 2] = p[2];
        }
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 3) * count_, packed.data(), GL_STATIC_DRAW);
    }

    glGenBuffers(1, &normal_);
    glBindBuffer(GL_ARRAY_BUFFER, normal_);
    if (set.normal.data != nullptr && set.normal.count == count_) {
        if (set.normal.stride == static_cast<int>(sizeof(float) * 3)) {
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 3) * count_, set.normal.data, GL_STATIC_DRAW);
        } else {
            std::vector<float> packed(static_cast<size_t>(count_) * 3);
            for (int i = 0; i < count_; ++i) {
                const float* n = reinterpret_cast<const float*>(set.normal.data + static_cast<size_t>(i) * set.normal.stride);
                packed[static_cast<size_t>(i) * 3 + 0] = n[0];
                packed[static_cast<size_t>(i) * 3 + 1] = n[1];
                packed[static_cast<size_t>(i) * 3 + 2] = n[2];
            }
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 3) * count_, packed.data(), GL_STATIC_DRAW);
        }
    } else {
        std::vector<float> normals;
        BuildNormals(set, indicesForNormals, &normals);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * normals.size()), normals.data(), GL_STATIC_DRAW);
    }

    glGenBuffers(1, &uv_);
    glBindBuffer(GL_ARRAY_BUFFER, uv_);
    if (hasUv_ && set.uv.data != nullptr) {
        if (set.uv.stride == static_cast<int>(sizeof(float) * 2)) {
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 2) * count_, set.uv.data, GL_STATIC_DRAW);
        } else {
            std::vector<float> packed(static_cast<size_t>(count_) * 2);
            for (int i = 0; i < count_; ++i) {
                const float* t = reinterpret_cast<const float*>(set.uv.data + static_cast<size_t>(i) * set.uv.stride);
                packed[static_cast<size_t>(i) * 2 + 0] = t[0];
                packed[static_cast<size_t>(i) * 2 + 1] = t[1];
            }
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 2) * count_, packed.data(), GL_STATIC_DRAW);
        }
    }

    // TEXCOORD_1, when the file has one: the second UV set an occlusion map
    // often uses.
    if (set.hasUv1 && set.uv1.data != nullptr) {
        glGenBuffers(1, &uv1_);
        glBindBuffer(GL_ARRAY_BUFFER, uv1_);
        if (set.uv1.stride == static_cast<int>(sizeof(float) * 2)) {
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 2) * count_, set.uv1.data, GL_STATIC_DRAW);
        } else {
            std::vector<float> packed(static_cast<size_t>(count_) * 2);
            for (int i = 0; i < count_; ++i) {
                const float* t = reinterpret_cast<const float*>(set.uv1.data + static_cast<size_t>(i) * set.uv1.stride);
                packed[static_cast<size_t>(i) * 2 + 0] = t[0];
                packed[static_cast<size_t>(i) * 2 + 1] = t[1];
            }
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 2) * count_, packed.data(), GL_STATIC_DRAW);
        }
        hasUv1_ = true;
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

VertexBuffer::VertexBuffer(VertexBuffer&& other) noexcept
    : position_(other.position_), normal_(other.normal_), uv_(other.uv_), uv1_(other.uv1_),
      color_(other.color_), count_(other.count_), hasUv_(other.hasUv_), hasUv1_(other.hasUv1_),
      hasColor_(other.hasColor_) {
    other.position_ = other.normal_ = other.uv_ = other.uv1_ = other.color_ = 0;
    other.count_ = 0;
    other.hasUv_ = false;
    other.hasUv1_ = false;
    other.hasColor_ = false;
}

VertexBuffer& VertexBuffer::operator=(VertexBuffer&& other) noexcept {
    if (this == &other) return *this;
    Destroy();
    position_ = other.position_;
    normal_ = other.normal_;
    uv_ = other.uv_;
    uv1_ = other.uv1_;
    color_ = other.color_;
    count_ = other.count_;
    hasUv_ = other.hasUv_;
    hasUv1_ = other.hasUv1_;
    hasColor_ = other.hasColor_;
    other.position_ = other.normal_ = other.uv_ = other.uv1_ = other.color_ = 0;
    other.count_ = 0;
    other.hasUv_ = false;
    other.hasUv1_ = false;
    other.hasColor_ = false;
    return *this;
}

bool VertexBuffer::UploadColored(const float* positions, const float* normals, const float* uvs,
                                 const float* colors, int count, std::string* error) {
    Destroy();
    if (positions == nullptr || count <= 0) {
        if (error) *error = "a merged vertex buffer needs positions";
        return false;
    }
    count_ = count;
    hasUv_ = uvs != nullptr;
    hasUv1_ = false;
    hasColor_ = colors != nullptr;

    glGenBuffers(1, &position_);
    glBindBuffer(GL_ARRAY_BUFFER, position_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 3) * count_, positions, GL_STATIC_DRAW);

    glGenBuffers(1, &normal_);
    glBindBuffer(GL_ARRAY_BUFFER, normal_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 3) * count_,
                 normals != nullptr ? normals : positions, GL_STATIC_DRAW);

    if (hasUv_) {
        glGenBuffers(1, &uv_);
        glBindBuffer(GL_ARRAY_BUFFER, uv_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 2) * count_, uvs, GL_STATIC_DRAW);
    }
    if (hasColor_) {
        glGenBuffers(1, &color_);
        glBindBuffer(GL_ARRAY_BUFFER, color_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 3) * count_, colors, GL_STATIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void VertexBuffer::Destroy() {
    if (position_ != 0) { glDeleteBuffers(1, &position_); position_ = 0; }
    if (normal_ != 0) { glDeleteBuffers(1, &normal_); normal_ = 0; }
    if (uv_ != 0) { glDeleteBuffers(1, &uv_); uv_ = 0; }
    if (uv1_ != 0) { glDeleteBuffers(1, &uv1_); uv1_ = 0; }
    if (color_ != 0) { glDeleteBuffers(1, &color_); color_ = 0; }
    count_ = 0;
    hasUv_ = false;
    hasUv1_ = false;
    hasColor_ = false;
}

} // namespace nawah
