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

// Four components of one vertex, as floats. JOINTS_0 and WEIGHTS_0 are allowed to
// be bytes, shorts or floats, and weights are allowed to be normalised integers;
// both are turned into floats here so the shader reads one shape. memcpy, not a
// cast: a glTF buffer view is four-byte aligned as a whole, and a single vertex
// inside it is not.
void ReadFour(const VertexStream& stream, int index, bool normalise, float* out) {
    const unsigned char* base = stream.data + static_cast<size_t>(index) * stream.stride;
    for (int c = 0; c < 4; ++c) {
        float value = 0.0f;
        switch (stream.componentType) {
            case 5120: { signed char v = 0; std::memcpy(&v, base + c, 1); value = static_cast<float>(v);
                         if (normalise) value = value < -1.0f ? -1.0f : value / 127.0f; break; }
            case 5121: { unsigned char v = 0; std::memcpy(&v, base + c, 1); value = static_cast<float>(v);
                         if (normalise) value /= 255.0f; break; }
            case 5122: { short v = 0; std::memcpy(&v, base + c * 2, 2); value = static_cast<float>(v);
                         if (normalise) value = value < -1.0f ? -1.0f : value / 32767.0f; break; }
            case 5123: { unsigned short v = 0; std::memcpy(&v, base + c * 2, 2); value = static_cast<float>(v);
                         if (normalise) value /= 65535.0f; break; }
            case 5126: { float v = 0.0f; std::memcpy(&v, base + c * 4, 4); value = v; break; }
            default: break;
        }
        out[c] = value;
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

    // Skinning inputs. Only when both are present and as long as the positions:
    // half a skin is worse than none, because the shader would blend every vertex
    // towards joint 0 and the model would collapse to a point.
    if (set.hasSkin && set.joints.data != nullptr && set.weights.data != nullptr &&
        set.joints.count == count_ && set.weights.count == count_) {
        std::vector<float> jointData(static_cast<size_t>(count_) * 4);
        std::vector<float> weightData(static_cast<size_t>(count_) * 4);
        for (int i = 0; i < count_; ++i) {
            ReadFour(set.joints, i, false, jointData.data() + static_cast<size_t>(i) * 4);
            ReadFour(set.weights, i, true, weightData.data() + static_cast<size_t>(i) * 4);
        }
        glGenBuffers(1, &joints_);
        glBindBuffer(GL_ARRAY_BUFFER, joints_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 4) * count_, jointData.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &weights_);
        glBindBuffer(GL_ARRAY_BUFFER, weights_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(float) * 4) * count_, weightData.data(), GL_STATIC_DRAW);
        hasSkin_ = true;
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

VertexBuffer::VertexBuffer(VertexBuffer&& other) noexcept
    : position_(other.position_), normal_(other.normal_), uv_(other.uv_), uv1_(other.uv1_),
      joints_(other.joints_), weights_(other.weights_),
      count_(other.count_), hasUv_(other.hasUv_), hasUv1_(other.hasUv1_), hasSkin_(other.hasSkin_) {
    other.position_ = other.normal_ = other.uv_ = other.uv1_ = other.joints_ = other.weights_ = 0;
    other.count_ = 0;
    other.hasUv_ = false;
    other.hasUv1_ = false;
    other.hasSkin_ = false;
}

VertexBuffer& VertexBuffer::operator=(VertexBuffer&& other) noexcept {
    if (this == &other) return *this;
    Destroy();
    position_ = other.position_;
    normal_ = other.normal_;
    uv_ = other.uv_;
    uv1_ = other.uv1_;
    joints_ = other.joints_;
    weights_ = other.weights_;
    count_ = other.count_;
    hasUv_ = other.hasUv_;
    hasUv1_ = other.hasUv1_;
    hasSkin_ = other.hasSkin_;
    other.position_ = other.normal_ = other.uv_ = other.uv1_ = other.joints_ = other.weights_ = 0;
    other.count_ = 0;
    other.hasUv_ = false;
    other.hasUv1_ = false;
    other.hasSkin_ = false;
    return *this;
}

void VertexBuffer::Destroy() {
    if (position_ != 0) { glDeleteBuffers(1, &position_); position_ = 0; }
    if (normal_ != 0) { glDeleteBuffers(1, &normal_); normal_ = 0; }
    if (uv_ != 0) { glDeleteBuffers(1, &uv_); uv_ = 0; }
    if (uv1_ != 0) { glDeleteBuffers(1, &uv1_); uv1_ = 0; }
    if (joints_ != 0) { glDeleteBuffers(1, &joints_); joints_ = 0; }
    if (weights_ != 0) { glDeleteBuffers(1, &weights_); weights_ = 0; }
    count_ = 0;
    hasUv_ = false;
    hasUv1_ = false;
    hasSkin_ = false;
}

} // namespace nawah
