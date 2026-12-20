#include "Model.h"

#include <cstdio>

namespace nawah {

bool Model::Upload(const GltfModel& source, int maxTextureSize, std::string* error) {
    // Vertex buffers, one per shared vertex array.
    vertexBuffers_.resize(source.VertexSets().size());
    for (size_t i = 0; i < source.VertexSets().size(); ++i) {
        // Normals are generated per primitive when they are missing, so hand the
        // first primitive that uses this vertex array to the uploader.
        const IndexSet* indices = nullptr;
        for (const Primitive& primitive : source.Primitives()) {
            if (primitive.vertexSet != static_cast<int>(i)) continue;
            if (primitive.indexSet >= 0) indices = &source.IndexSets()[static_cast<size_t>(primitive.indexSet)];
            break;
        }
        if (!vertexBuffers_[i].Upload(source.VertexSets()[i], indices, error)) return false;
    }

    // One mesh per primitive: the same vertex array with a different index range
    // and a different material is the normal way a city is split up.
    meshes_.resize(source.Primitives().size());
    for (size_t i = 0; i < source.Primitives().size(); ++i) {
        const Primitive& primitive = source.Primitives()[i];
        const IndexSet* indices = primitive.indexSet >= 0 ? &source.IndexSets()[static_cast<size_t>(primitive.indexSet)] : nullptr;
        if (!meshes_[i].Build(vertexBuffers_[static_cast<size_t>(primitive.vertexSet)], indices)) {
            if (error) *error = "index buffer upload failed";
            return false;
        }
        triangleCount_ += static_cast<int>(meshes_[i].Count() / 3);
    }

    // Textures. Only base colour is colour data; normal, metallic-roughness and
    // occlusion maps hold numbers, so they are uploaded linear. Decoding a normal
    // map through the sRGB curve bends every normal in the file.
    std::vector<bool> isColor(source.Images().size(), false);
    for (const Material& material : source.Materials()) {
        if (material.baseColorTexture >= 0 && static_cast<size_t>(material.baseColorTexture) < isColor.size()) {
            isColor[static_cast<size_t>(material.baseColorTexture)] = true;
        }
    }
    textures_.resize(source.Images().size());
    for (size_t i = 0; i < source.Images().size(); ++i) {
        const Image& image = source.Images()[i];
        if (image.data == nullptr || image.size == 0) continue;
        if (!textures_[i].UploadFromMemory(image.data, image.size, isColor[i], maxTextureSize, error)) {
            if (error) *error = "texture " + std::to_string(i) + ": " + *error;
            return false;
        }
    }

    materials_ = source.Materials();
    vertexCount_ = source.VertexCount();
    boundsMin_ = source.BoundsMin();
    boundsMax_ = source.BoundsMax();

    for (const Instance& instance : source.Instances()) {
        for (int primitiveIndex : source.Meshes()[static_cast<size_t>(instance.mesh)].primitives) {
            DrawCall call;
            call.mesh = primitiveIndex;
            call.material = source.Primitives()[static_cast<size_t>(primitiveIndex)].material;
            call.world = instance.world;
            drawCalls_.push_back(call);
        }
    }

    std::fprintf(stderr, "nawah: uploaded %d draw(s), %d triangles, %d vertices, %d texture(s), %.1f MB of textures\n",
                 DrawCount(), triangleCount_, vertexCount_, TextureCount(),
                 static_cast<double>(TextureBytes()) / (1024.0 * 1024.0));
    return true;
}

long Model::TextureBytes() const {
    long total = 0;
    for (const Texture& texture : textures_) {
        if (!texture.Valid()) continue;
        // RGBA8 plus the mip chain, which is a third again on top.
        long bytes = static_cast<long>(texture.Width()) * texture.Height() * 4;
        total += bytes + bytes / 3;
    }
    return total;
}

void Model::Destroy() {
    for (Mesh& mesh : meshes_) mesh.Destroy();
    meshes_.clear();
    for (VertexBuffer& buffer : vertexBuffers_) buffer.Destroy();
    vertexBuffers_.clear();
    for (Texture& texture : textures_) texture.Destroy();
    textures_.clear();
    materials_.clear();
    drawCalls_.clear();
    triangleCount_ = vertexCount_ = 0;
}

} // namespace nawah
