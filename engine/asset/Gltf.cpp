#include "Gltf.h"

#include <algorithm>

#include <cstdio>
#include <cstring>

#include "Json.h"

namespace nawah {

namespace {

constexpr uint32_t kGlbMagic = 0x46546C67u;   // "glTF"
constexpr uint32_t kChunkJson = 0x4E4F534Au;  // "JSON"
constexpr uint32_t kChunkBin  = 0x004E4942u;  // "BIN\0"

enum ComponentType {
    kByte = 5120, kUnsignedByte = 5121, kShort = 5122,
    kUnsignedShort = 5123, kUnsignedInt = 5125, kFloat = 5126,
};

// Lookup tables, not branches: the values are the glTF spec's, the table is the
// place they are written, and a wrong one is visible next to its neighbours
// instead of buried in a switch.
struct ComponentTypeSize {
    int componentType;
    int bytes;
};

const ComponentTypeSize kComponentSizes[] = {
    {kByte, 1}, {kUnsignedByte, 1},
    {kShort, 2}, {kUnsignedShort, 2},
    {kUnsignedInt, 4}, {kFloat, 4},
};

struct TypeComponentCount {
    const char* type;
    int components;
};

const TypeComponentCount kTypeComponents[] = {
    {"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4},
    {"MAT2", 4}, {"MAT3", 9}, {"MAT4", 16},
};

int ComponentSize(int componentType) {
    for (const ComponentTypeSize& entry : kComponentSizes) {
        if (entry.componentType == componentType) return entry.bytes;
    }
    return 0;
}

int TypeComponents(const std::string& type) {
    for (const TypeComponentCount& entry : kTypeComponents) {
        if (type == entry.type) return entry.components;
    }
    return 0;
}

struct AccessorInfo {
    int bufferView = -1;
    size_t byteOffset = 0;
    int componentType = 0;
    int count = 0;
    int components = 0;
    int byteStride = 0;      // 0 when the data is tightly packed
};

struct BufferViewInfo {
    size_t byteOffset = 0;
    size_t byteLength = 0;
    // byteStride belongs to the bufferView in glTF, not to the accessor. An
    // interleaved file puts it here, and reading it from the accessor instead
    // makes the loader treat interleaved data as tight: wrong geometry, no error.
    int byteStride = 0;
};

} // namespace

// A sidecar path comes from the file, so it is a path the file chooses. A glTF
// may legitimately say "../textures/brick.png", and the library models here say
// "../../Assets/Library/Textures/...", so ".." cannot simply be refused. What it
// may not do is leave the project: the rule is containment, not proximity. The
// path may climb to the top of the project tree and descend anywhere inside it,
// and it is refused the moment it would step above the root. Absolute paths, a
// drive letter and a URL are refused outright, and the loader underneath is
// itself rooted (the site on web, the asset manager on Android), so a path that
// stays inside this tree cannot reach anything the project was not given.
bool ResolveAssetPath(const std::string& basePath, const std::string& uri, std::string* out) {
    if (uri.empty()) return false;
    if (uri[0] == '/') return false;                        // absolute path
    if (uri.size() > 1 && uri[1] == ':') return false;      // a drive letter
    if (uri.find("://") != std::string::npos) return false; // a URL

    std::vector<std::string> segments;
    size_t start = 0;
    const std::string whole = basePath + uri;
    while (start <= whole.size()) {
        const size_t slash = whole.find('/', start);
        const std::string segment = whole.substr(start, slash == std::string::npos ? std::string::npos
                                                                                 : slash - start);
        if (segment == "..") {
            if (segments.empty()) return false;       // would climb above the project root
            segments.pop_back();
        } else if (!segment.empty() && segment != ".") {
            segments.push_back(segment);
        }
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    // Climbing to the root itself names no file: the root is a directory, not a
    // texture, so a path that ends there is refused for having nothing to open.
    if (segments.empty()) return false;
    std::string joined = (!whole.empty() && whole[0] == '/') ? std::string("/") : std::string();
    for (size_t i = 0; i < segments.size(); ++i) {
        if (i != 0) joined += '/';
        joined += segments[i];
    }
    *out = joined;
    return true;
}

namespace {

uint32_t ReadU32(const unsigned char* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace

bool GltfModel::Fail(const std::string& message, std::string* error) {
    if (error != nullptr) *error = message;
    return false;
}

bool GltfModel::Load(std::vector<unsigned char> bytes, std::string* error) {
    return Load(std::move(bytes), std::string(), nullptr, nullptr, error);
}

bool GltfModel::Load(std::vector<unsigned char> bytes, const std::string& basePath,
                     ExternalFileLoader loader, void* user, std::string* error) {
    bytes_ = std::move(bytes);

    if (bytes_.size() < 12) return Fail("file is smaller than a GLB header", error);
    if (ReadU32(bytes_.data()) != kGlbMagic) {
        return Fail("not a binary glTF (.glb): the glTF magic is missing", error);
    }
    if (ReadU32(bytes_.data() + 4) != 2) return Fail("only glTF 2.0 is supported", error);

    // Chunks: the first is the JSON document, the second is the binary blob that
    // every bufferView points into.
    size_t offset = 12;
    const unsigned char* jsonChunk = nullptr;
    size_t jsonLength = 0;
    const unsigned char* binChunk = nullptr;
    size_t binLength = 0;

    while (offset + 8 <= bytes_.size()) {
        const uint32_t chunkLength = ReadU32(bytes_.data() + offset);
        const uint32_t chunkType = ReadU32(bytes_.data() + offset + 4);
        const size_t dataStart = offset + 8;
        if (dataStart + chunkLength > bytes_.size()) {
            return Fail("a chunk claims more bytes than the file holds", error);
        }
        if (chunkType == kChunkJson && jsonChunk == nullptr) {
            jsonChunk = bytes_.data() + dataStart;
            jsonLength = chunkLength;
        } else if (chunkType == kChunkBin && binChunk == nullptr) {
            binChunk = bytes_.data() + dataStart;
            binLength = chunkLength;
        }
        offset = (dataStart + chunkLength + 3) & ~static_cast<size_t>(3);
    }

    if (jsonChunk == nullptr) return Fail("the GLB has no JSON chunk", error);

    std::string jsonError;
    const json::Value doc = json::Value::Parse(reinterpret_cast<const char*>(jsonChunk), jsonLength, &jsonError);
    if (!jsonError.empty()) return Fail("glTF JSON: " + jsonError, error);

    if (const json::Value* asset = doc.Find("asset")) generator_ = asset->MemberString("generator", "");

    // Anything the file says it requires and we do not implement is a hard stop:
    // drawing a Draco mesh as garbage would be worse than refusing it.
    // The extensions this loader actually implements. A file that requires one of
    // these loads; requiring anything else is still a hard stop, because drawing a
    // Draco mesh as garbage is worse than refusing it.
    static const char* const kSupportedExtensions[] = {"KHR_materials_unlit", "KHR_texture_basisu"};
    if (const json::Value* required = doc.Find("extensionsRequired")) {
        for (size_t i = 0; i < required->Size(); ++i) {
            const std::string name = (*required)[i].String();
            bool supported = false;
            for (const char* candidate : kSupportedExtensions) {
                if (name == candidate) { supported = true; break; }
            }
            if (!supported) return Fail("the file requires the unsupported extension '" + name + "'", error);
        }
    }

    // --- accessors and buffer views -----------------------------------------
    std::vector<AccessorInfo> accessors;
    if (const json::Value* list = doc.Find("accessors")) {
        accessors.resize(list->Size());
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& a = (*list)[i];
            AccessorInfo& info = accessors[i];
            info.bufferView = a.MemberInt("bufferView", -1);
            info.byteOffset = static_cast<size_t>(a.MemberNumber("byteOffset", 0.0));
            info.componentType = a.MemberInt("componentType", 0);
            info.count = a.MemberInt("count", 0);
            info.components = TypeComponents(a.MemberString("type", ""));
            info.byteStride = a.MemberInt("byteStride", 0);
            if (a.Find("sparse") != nullptr) return Fail("sparse accessors are not supported yet", error);
            if (info.components == 0 || ComponentSize(info.componentType) == 0) {
                return Fail("accessor " + std::to_string(i) + " has a type this loader does not know", error);
            }
            if (info.bufferView < 0) return Fail("accessor " + std::to_string(i) + " has no bufferView", error);
        }
    }

    std::vector<BufferViewInfo> views;
    if (const json::Value* list = doc.Find("bufferViews")) {
        views.resize(list->Size());
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& v = (*list)[i];
            views[i].byteOffset = static_cast<size_t>(v.MemberNumber("byteOffset", 0.0));
            views[i].byteLength = static_cast<size_t>(v.MemberNumber("byteLength", 0.0));
            views[i].byteStride = v.MemberInt("byteStride", 0);
        }
    }

    // Only the GLB's own binary chunk is supported as buffer storage. A .gltf
    // with side-car .bin files would need the platform file loader, and nothing
    // we ship uses one.
    if (const json::Value* buffers = doc.Find("buffers")) {
        for (size_t i = 0; i < buffers->Size(); ++i) {
            const json::Value& b = (*buffers)[i];
            if (b.Find("uri") != nullptr) return Fail("external buffer files are not supported; export a .glb", error);
            const size_t declared = static_cast<size_t>(b.MemberNumber("byteLength", 0.0));
            if (binChunk == nullptr || binLength < declared) return Fail("the GLB binary chunk is missing or short", error);
        }
    }

    // A view that runs past the chunk is not a rendering problem, it is a read
    // past the end of the buffer. Checked once, here, so the accessor path and the
    // image path both start from a view they can trust.
    for (size_t i = 0; i < views.size(); ++i) {
        const BufferViewInfo& view = views[i];
        if (view.byteOffset > binLength || view.byteLength > binLength - view.byteOffset) {
            return Fail("bufferView " + std::to_string(i) + " runs past the end of the binary chunk ("
                        + std::to_string(view.byteOffset) + "+" + std::to_string(view.byteLength)
                        + " against " + std::to_string(binLength) + " bytes)", error);
        }
    }

    // Pointer to the first byte of an accessor plus the stride to step by. Data
    // that is interleaved gets repacked once here, so every draw call sees a
    // tight array.
    auto accessorBytes = [&](int index, int* outStride, int* outCount, int* outComponentType) -> const unsigned char* {
        if (index < 0 || static_cast<size_t>(index) >= accessors.size()) return nullptr;
        const AccessorInfo& a = accessors[static_cast<size_t>(index)];
        const int elementSize = ComponentSize(a.componentType) * a.components;
        if (elementSize <= 0 || a.count <= 0) return nullptr;

        if (static_cast<size_t>(a.bufferView) >= views.size()) return nullptr;
        const BufferViewInfo& view = views[static_cast<size_t>(a.bufferView)];
        int stride = view.byteStride != 0 ? view.byteStride : (a.byteStride != 0 ? a.byteStride : elementSize);
        if (stride < elementSize) stride = elementSize;

        // The data is read through a float pointer, so the address has to be
        // aligned for one. A POSITION accessor at byteOffset 1 loads and draws and
        // says nothing, which is undefined behaviour and a fault waiting for a
        // stricter CPU. Checked here, where the address is computed.
        const size_t alignment = static_cast<size_t>(ComponentSize(a.componentType));
        if (alignment > 0 && ((view.byteOffset + a.byteOffset) % alignment) != 0) {
            if (error != nullptr) {
                *error = "accessor " + std::to_string(index) + " starts at byte "
                         + std::to_string(view.byteOffset + a.byteOffset) + ", which is not aligned for a "
                         + std::to_string(alignment) + "-byte component";
            }
            return nullptr;
        }
        if (a.byteOffset > view.byteLength) return nullptr;
        const unsigned char* base = binChunk + view.byteOffset + a.byteOffset;
        const size_t available = view.byteLength - a.byteOffset;
        // Division rather than multiplication: a malformed count and stride can
        // multiply past the end of a size_t and wrap back into range.
        const size_t elements = static_cast<size_t>(a.count - 1);
        const size_t lastElement = static_cast<size_t>(elementSize);
        if (lastElement > available) return nullptr;
        if (elements > (available - lastElement) / static_cast<size_t>(stride)) return nullptr;

        if (outCount) *outCount = a.count;
        if (outComponentType) *outComponentType = a.componentType;

        if (stride == elementSize) {
            if (outStride) *outStride = stride;
            return base;
        }

        packed_.emplace_back(static_cast<size_t>(elementSize) * static_cast<size_t>(a.count));
        std::vector<unsigned char>& dst = packed_.back();
        for (int i = 0; i < a.count; ++i) {
            std::memcpy(dst.data() + static_cast<size_t>(i) * elementSize,
                        base + static_cast<size_t>(i) * stride,
                        static_cast<size_t>(elementSize));
        }
        if (outStride) *outStride = elementSize;
        return dst.data();
    };

    // --- images --------------------------------------------------------------
    if (const json::Value* list = doc.Find("images")) {
        images_.resize(list->Size());
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& image = (*list)[i];
            Image& out = images_[i];
            out.mimeType = image.MemberString("mimeType", "");
            out.name = image.MemberString("name", "");
            if (image.Find("uri") != nullptr) {
                // A relative uri is a texture that sits beside the .glb, which is
                // how most exporters write them. Ask the loader for it.
                const std::string uri = image.Find("uri")->String();
                if (uri.rfind("data:", 0) == 0) {
                    return Fail("image " + std::to_string(i) + " is a data uri, which is not supported", error);
                }
                if (loader == nullptr) {
                    return Fail("image " + std::to_string(i) + " lives in '" + uri + "' beside the model and no file loader was given", error);
                }
                std::string full;
                if (!ResolveAssetPath(basePath, uri, &full)) {
                    return Fail("image " + std::to_string(i) + " points outside the project: '"
                                + uri + "'", error);
                }
                std::vector<unsigned char> file;
                if (!loader(user, full.c_str(), &file)) {
                    return Fail("image " + std::to_string(i) + " refers to '" + full + "', which could not be read", error);
                }
                externalFiles_.push_back(std::move(file));
                out.data = externalFiles_.back().data();
                out.size = externalFiles_.back().size();
                out.path = full;
                continue;
            }
            const int viewIndex = image.MemberInt("bufferView", -1);
            if (viewIndex < 0 || static_cast<size_t>(viewIndex) >= views.size()) {
                return Fail("image " + std::to_string(i) + " has no bufferView", error);
            }
            const BufferViewInfo& view = views[static_cast<size_t>(viewIndex)];
            out.data = binChunk + view.byteOffset;
            out.size = view.byteLength;
        }
    }

    std::vector<int> textureImage;
    if (const json::Value* list = doc.Find("textures")) {
        textureImage.resize(list->Size(), -1);
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& texture = (*list)[i];
            // A KTX2 texture names its image inside KHR_texture_basisu and leaves
            // `source` unset, so a loader that reads only `source` sees a texture
            // with no image and drops it. The compressed image is the one we want.
            int source = -1;
            if (const json::Value* extensions = texture.Find("extensions")) {
                if (const json::Value* basis = extensions->Find("KHR_texture_basisu")) {
                    source = basis->MemberInt("source", -1);
                }
            }
            if (source < 0) source = texture.MemberInt("source", -1);
            textureImage[i] = source;
        }
    }

    // --- materials -----------------------------------------------------------
    if (const json::Value* list = doc.Find("materials")) {
        materials_.resize(list->Size());
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& m = (*list)[i];
            Material& out = materials_[i];
            out.name = m.MemberString("name", "");
            if (const json::Value* ext = m.Find("extensions")) {
                out.unlit = ext->Find("KHR_materials_unlit") != nullptr;
            }
            out.doubleSided = m.Find("doubleSided") != nullptr && m.Find("doubleSided")->Bool(false);
            if (const json::Value* extras = m.Find("extras")) {
                out.specularScale = static_cast<float>(extras->MemberNumber("specularScale", 1.0));
            }
            // Alpha mode decides how the surface is cut out: MASK discards
            // fragments, BLEND mixes them, OPAQUE ignores alpha entirely.
            const std::string alphaMode = m.MemberString("alphaMode", "OPAQUE");
            out.alphaMode = alphaMode == "MASK" ? 1 : (alphaMode == "BLEND" ? 2 : 0);
            out.alphaCutoff = static_cast<float>(m.MemberNumber("alphaCutoff", 0.5));
            if (const json::Value* pbr = m.Find("pbrMetallicRoughness")) {
                if (const json::Value* f = pbr->Find("baseColorFactor")) {
                    out.baseColorFactor = Vec4(static_cast<float>((*f)[0].Number(1.0)),
                                               static_cast<float>((*f)[1].Number(1.0)),
                                               static_cast<float>((*f)[2].Number(1.0)),
                                               static_cast<float>((*f)[3].Number(1.0)));
                }
                out.metallicFactor = static_cast<float>(pbr->MemberNumber("metallicFactor", 1.0));
                out.roughnessFactor = static_cast<float>(pbr->MemberNumber("roughnessFactor", 1.0));
                // One texture carries both: green is roughness, blue is metalness.
                if (const json::Value* tex = pbr->Find("metallicRoughnessTexture")) {
                    const int texture = tex->MemberInt("index", -1);
                    if (texture >= 0 && static_cast<size_t>(texture) < textureImage.size()) {
                        out.metallicRoughnessTexture = textureImage[static_cast<size_t>(texture)];
                    }
                }
                if (const json::Value* tex = pbr->Find("baseColorTexture")) {
                    const int texture = tex->MemberInt("index", -1);
                    if (texture >= 0 && static_cast<size_t>(texture) < textureImage.size()) {
                        out.baseColorTexture = textureImage[static_cast<size_t>(texture)];
                    }
                }
            }
            if (const json::Value* tex = m.Find("occlusionTexture")) {
                const int texture = tex->MemberInt("index", -1);
                if (texture >= 0 && static_cast<size_t>(texture) < textureImage.size()) {
                    out.occlusionTexture = textureImage[static_cast<size_t>(texture)];
                }
                out.occlusionStrength = static_cast<float>(tex->MemberNumber("strength", 1.0));
            }
            // The normal map is a top-level material property, not part of the
            // metallic-roughness block.
            if (const json::Value* tex = m.Find("normalTexture")) {
                const int texture = tex->MemberInt("index", -1);
                if (texture >= 0 && static_cast<size_t>(texture) < textureImage.size()) {
                    out.normalTexture = textureImage[static_cast<size_t>(texture)];
                }
                out.normalScale = static_cast<float>(tex->MemberNumber("scale", 1.0));
            }
        }
    }

    // --- meshes --------------------------------------------------------------
    // Two primitives that point at the same POSITION/NORMAL/TEXCOORD_0 accessors
    // share one GPU vertex buffer. A city with six material parts and a single
    // vertex array is the normal case, and uploading it six times would waste
    // 150 MB of the phone's memory.
    struct VertexKey { int position, normal, uv, uv1, joints, weights; };
    std::vector<VertexKey> keys;

    if (const json::Value* list = doc.Find("meshes")) {
        meshes_.resize(list->Size());
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& mesh = (*list)[i];
            meshes_[i].name = mesh.MemberString("name", "");
            const json::Value* prims = mesh.Find("primitives");
            if (prims == nullptr) {
                std::fprintf(stderr, "nawah: mesh %zu has no primitives; nothing to draw for it\n", i);
                continue;
            }

            for (size_t p = 0; p < prims->Size(); ++p) {
                const json::Value& prim = (*prims)[p];
                Primitive out;
                out.material = prim.MemberInt("material", -1);

                const json::Value* attributes = prim.Find("attributes");
                if (attributes == nullptr) return Fail("a primitive has no attributes", error);
                const json::Value* position = attributes->Find("POSITION");
                if (position == nullptr) return Fail("a primitive has no POSITION attribute", error);
                const int positionAccessor = position->Int(-1);
                const int normalAccessor = attributes->Find("NORMAL") ? attributes->Find("NORMAL")->Int(-1) : -1;
                const int uvAccessor = attributes->Find("TEXCOORD_0") ? attributes->Find("TEXCOORD_0")->Int(-1) : -1;
                const int uv1Accessor = attributes->Find("TEXCOORD_1") ? attributes->Find("TEXCOORD_1")->Int(-1) : -1;
                const int jointsAccessor = attributes->Find("JOINTS_0") ? attributes->Find("JOINTS_0")->Int(-1) : -1;
                const int weightsAccessor = attributes->Find("WEIGHTS_0") ? attributes->Find("WEIGHTS_0")->Int(-1) : -1;

                // Indices. A primitive without them draws its vertices in order,
                // which the renderer handles by counting up to the vertex count.
                if (prim.Find("indices") != nullptr) {
                    int stride = 0, count = 0, componentType = 0;
                    const unsigned char* data = accessorBytes(prim.Find("indices")->Int(-1), &stride, &count, &componentType);
                    if (data == nullptr) {
                        // accessorBytes knows why it refused: a bad range or a
                        // misaligned start. Say that rather than a generic range
                        // message that sends the reader looking in the wrong place.
                        return Fail((error != nullptr && !error->empty())
                                        ? *error : std::string("index data runs past its bufferView"), error);
                    }
                    if (componentType != kUnsignedByte && componentType != kUnsignedShort && componentType != kUnsignedInt) {
                        return Fail("index accessor uses an unsupported component type", error);
                    }
                    IndexSet set;
                    set.data = data;
                    set.count = count;
                    set.componentType = componentType;
                    indexSets_.push_back(set);
                    out.indexSet = static_cast<int>(indexSets_.size()) - 1;
                    triangleCount_ += static_cast<size_t>(count / 3);
                }

                int existing = -1;
                for (size_t k = 0; k < keys.size(); ++k) {
                    if (keys[k].position == positionAccessor && keys[k].normal == normalAccessor &&
                        keys[k].uv == uvAccessor && keys[k].uv1 == uv1Accessor &&
                        keys[k].joints == jointsAccessor && keys[k].weights == weightsAccessor) {
                        existing = static_cast<int>(k);
                        break;
                    }
                }

                if (existing >= 0) {
                    out.vertexSet = existing;
                } else {
                    VertexSet set;
                    int stride = 0, count = 0, componentType = 0;
                    set.position.data = accessorBytes(positionAccessor, &stride, &count, &componentType);
                    if (set.position.data == nullptr) {
                        return Fail((error != nullptr && !error->empty())
                                        ? *error : std::string("POSITION must be a float VEC3 inside its bufferView"),
                                    error);
                    }
                    if (componentType != kFloat) {
                        return Fail("POSITION must be a float VEC3 inside its bufferView", error);
                    }
                    set.position.count = count;
                    set.position.stride = stride;

                    if (normalAccessor >= 0) {
                        set.normal.data = accessorBytes(normalAccessor, &stride, &count, &componentType);
                        if (set.normal.data == nullptr || componentType != kFloat) {
                            return Fail("NORMAL must be a float VEC3 inside its bufferView", error);
                        }
                        set.normal.count = count;
                        set.normal.stride = stride;
                    }
                    if (uvAccessor >= 0) {
                        set.uv.data = accessorBytes(uvAccessor, &stride, &count, &componentType);
                        if (set.uv.data == nullptr || componentType != kFloat) {
                            return Fail("TEXCOORD_0 must be a float VEC2 inside its bufferView", error);
                        }
                        set.uv.count = count;
                        set.uv.stride = stride;
                        set.hasUv = true;
                    }

                    if (uv1Accessor >= 0) {
                        set.uv1.data = accessorBytes(uv1Accessor, &stride, &count, &componentType);
                        if (set.uv1.data == nullptr || componentType != kFloat) {
                            return Fail("TEXCOORD_1 must be a float VEC2 inside its bufferView", error);
                        }
                        set.uv1.count = count;
                        set.uv1.stride = stride;
                        set.hasUv1 = true;
                    }

                    if (jointsAccessor >= 0 && weightsAccessor >= 0) {
                        set.joints.data = accessorBytes(jointsAccessor, &stride, &count, &componentType);
                        if (set.joints.data != nullptr) {
                            set.joints.count = count;
                            set.joints.stride = stride;
                            set.joints.componentType = componentType;
                        }
                        set.weights.data = accessorBytes(weightsAccessor, &stride, &count, &componentType);
                        if (set.weights.data != nullptr) {
                            set.weights.count = count;
                            set.weights.stride = stride;
                            set.weights.componentType = componentType;
                            set.hasSkin = set.joints.data != nullptr;
                        }
                    }

                    // Every attribute is read with the position count, so an
                    // attribute with fewer vertices than its siblings would be
                    // read past its own end on the GPU, where no check can see it.
                    struct AttributeCount {
                        const char* name;
                        int count;
                    };
                    const AttributeCount attributeCounts[] = {
                        {"NORMAL", set.normal.data != nullptr ? set.normal.count : -1},
                        {"TEXCOORD_0", set.uv.data != nullptr ? set.uv.count : -1},
                        {"TEXCOORD_1", set.uv1.data != nullptr ? set.uv1.count : -1},
                        {"JOINTS_0", set.joints.data != nullptr ? set.joints.count : -1},
                        {"WEIGHTS_0", set.weights.data != nullptr ? set.weights.count : -1},
                    };
                    for (const AttributeCount& attribute : attributeCounts) {
                        if (attribute.count >= 0 && attribute.count != set.position.count) {
                            return Fail(std::string(attribute.name) + " has " + std::to_string(attribute.count)
                                        + " vertices but POSITION has " + std::to_string(set.position.count),
                                        error);
                        }
                    }

                    vertexSets_.push_back(set);
                    keys.push_back(VertexKey{positionAccessor, normalAccessor, uvAccessor, uv1Accessor, jointsAccessor, weightsAccessor});
                    out.vertexSet = static_cast<int>(vertexSets_.size()) - 1;
                    vertexCount_ += static_cast<size_t>(set.position.count);
                }

                primitives_.push_back(out);
                meshes_[i].primitives.push_back(static_cast<int>(primitives_.size()) - 1);
            }
        }
    }

    // --- skins: joints and the matrices that undo the bind pose --------------
    if (const json::Value* list = doc.Find("skins")) {
        skins_.resize(list->Size());
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& skinValue = (*list)[i];
            Skin& skin = skins_[i];
            skin.name = skinValue.MemberString("name", "");
            skin.skeleton = skinValue.MemberInt("skeleton", -1);
            if (const json::Value* joints = skinValue.Find("joints")) {
                skin.joints.resize(joints->Size());
                for (size_t j = 0; j < joints->Size(); ++j) skin.joints[j] = (*joints)[j].Int(-1);
            }
            const int bindAccessor = skinValue.MemberInt("inverseBindMatrices", -1);
            if (bindAccessor >= 0) {
                int stride = 0, count = 0, componentType = 0;
                const unsigned char* data = accessorBytes(bindAccessor, &stride, &count, &componentType);
                if (data != nullptr && componentType == kFloat) {
                    // A matrix is 16 floats. The accessor's declared element count
                    // says how far the data actually goes: reading 16 floats per
                    // element out of a VEC3 accessor reads 52 bytes past the end
                    // of the buffer per element, which ASan caught.
                    const int components = accessors[static_cast<size_t>(bindAccessor)].components;
                    if (components != 16) {
                        return Fail("inverseBindMatrices accessor " + std::to_string(bindAccessor) + " has "
                                    + std::to_string(components) + " components per element, expected 16",
                                    error);
                    }
                    skin.inverseBindMatrices.resize(static_cast<size_t>(count));
                    for (int m = 0; m < count; ++m) {
                        const float* matrix = reinterpret_cast<const float*>(data + static_cast<size_t>(m) * stride);
                        for (int k = 0; k < 16; ++k) skin.inverseBindMatrices[static_cast<size_t>(m)].m[k] = matrix[k];
                    }
                }
            }
        }
    }

    // --- animations: channels, samplers, keyframes ---------------------------
    if (const json::Value* list = doc.Find("animations")) {
        animations_.resize(list->Size());
        for (size_t i = 0; i < list->Size(); ++i) {
            const json::Value& animationValue = (*list)[i];
            Animation& animation = animations_[i];
            animation.name = animationValue.MemberString("name", "");
            if (const json::Value* samplers = animationValue.Find("samplers")) {
                animation.samplers.resize(samplers->Size());
                for (size_t s = 0; s < samplers->Size(); ++s) {
                    const json::Value& samplerValue = (*samplers)[s];
                    AnimationSampler& sampler = animation.samplers[s];
                    const std::string interpolation = samplerValue.MemberString("interpolation", "LINEAR");
                    sampler.interpolation = interpolation == "STEP" ? 1 : (interpolation == "CUBICSPLINE" ? 2 : 0);

                    const int inputAccessor = samplerValue.MemberInt("input", -1);
                    const int outputAccessor = samplerValue.MemberInt("output", -1);
                    if (inputAccessor < 0 || outputAccessor < 0) {
                        std::fprintf(stderr, "nawah: animation '%s' sampler %zu has no input or output accessor; it is dropped\n",
                                     animation.name.c_str(), s);
                        continue;
                    }
                    if (static_cast<size_t>(outputAccessor) < accessors.size()) {
                        sampler.components = accessors[static_cast<size_t>(outputAccessor)].components;
                    }

                    int stride = 0, count = 0, componentType = 0;
                    const unsigned char* times = accessorBytes(inputAccessor, &stride, &count, &componentType);
                    if (times == nullptr || componentType != kFloat) {
                        std::fprintf(stderr, "nawah: animation '%s' sampler %zu has no readable float times; it is dropped\n",
                                     animation.name.c_str(), s);
                        continue;
                    }
                    sampler.times.resize(static_cast<size_t>(count));
                    for (int t = 0; t < count; ++t) {
                        sampler.times[static_cast<size_t>(t)] = reinterpret_cast<const float*>(times + static_cast<size_t>(t) * stride)[0];
                    }

                    const unsigned char* values = accessorBytes(outputAccessor, &stride, &count, &componentType);
                    if (values == nullptr || componentType != kFloat) {
                        std::fprintf(stderr, "nawah: animation '%s' sampler %zu has no readable float values; it is dropped\n",
                                     animation.name.c_str(), s);
                        continue;
                    }
                    sampler.values.resize(static_cast<size_t>(count) * static_cast<size_t>(sampler.components));
                    for (int v = 0; v < count; ++v) {
                        const float* value = reinterpret_cast<const float*>(values + static_cast<size_t>(v) * stride);
                        for (int c = 0; c < sampler.components; ++c) {
                            sampler.values[static_cast<size_t>(v) * static_cast<size_t>(sampler.components) + static_cast<size_t>(c)] = value[c];
                        }
                    }
                    if (!sampler.times.empty()) animation.duration = std::max(animation.duration, sampler.times.back());
                }
            }
            if (const json::Value* channels = animationValue.Find("channels")) {
                animation.channels.resize(channels->Size());
                for (size_t c = 0; c < channels->Size(); ++c) {
                    const json::Value& channelValue = (*channels)[c];
                    AnimationChannel& channel = animation.channels[c];
                    if (const json::Value* target = channelValue.Find("target")) {
                        channel.node = target->MemberInt("node", -1);
                        const std::string path = target->MemberString("path", "");
                        channel.path = path == "rotation" ? 1 : (path == "scale" ? 2 : 0);
                    }
                    channel.sampler = channelValue.MemberInt("sampler", -1);
                }
            }
        }
    }

    // --- nodes: flatten the scene graph into world-space instances -----------
    if (const json::Value* nodes = doc.Find("nodes")) {
        const size_t n = nodes->Size();
        std::vector<int> nodeMesh(n, -1);

        // Keep the hierarchy itself, not only the flattened result: a skin is a
        // set of nodes, and posing it means walking from a joint up through its
        // parents. The local transform of every node is read once here.
        nodes_.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const json::Value& node = (*nodes)[i];
            nodeMesh[i] = node.MemberInt("mesh", -1);
            nodes_[i].name = node.MemberString("name", "");
            nodes_[i].parent = -1;

            Mat4 local;
            if (const json::Value* matrix = node.Find("matrix")) {
                if (matrix->Size() == 16) {
                    for (int k = 0; k < 16; ++k) local.m[k] = static_cast<float>((*matrix)[static_cast<size_t>(k)].Number());
                }
            } else {
                Vec3 t(0.0f, 0.0f, 0.0f), s(1.0f, 1.0f, 1.0f);
                float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
                if (const json::Value* tr = node.Find("translation")) {
                    t = Vec3(static_cast<float>((*tr)[0].Number()), static_cast<float>((*tr)[1].Number()), static_cast<float>((*tr)[2].Number()));
                }
                if (const json::Value* rot = node.Find("rotation")) {
                    qx = static_cast<float>((*rot)[0].Number());
                    qy = static_cast<float>((*rot)[1].Number());
                    qz = static_cast<float>((*rot)[2].Number());
                    qw = static_cast<float>((*rot)[3].Number());
                }
                if (const json::Value* sc = node.Find("scale")) {
                    s = Vec3(static_cast<float>((*sc)[0].Number()), static_cast<float>((*sc)[1].Number()), static_cast<float>((*sc)[2].Number()));
                }
                local = Mat4::Translation(t) * Mat4::FromQuaternion(qx, qy, qz, qw) * Mat4::Scale(s);
            }
            nodes_[i].local = local;
            if (const json::Value* children = node.Find("children")) {
                for (size_t c = 0; c < children->Size(); ++c) {
                    const int child = (*children)[c].Int(-1);
                    if (child >= 0 && static_cast<size_t>(child) < n) nodes_[static_cast<size_t>(child)].parent = static_cast<int>(i);
                }
            }
        }

        std::vector<int> roots;
        const json::Value* scenes = doc.Find("scenes");
        if (scenes != nullptr && scenes->Size() > 0) {
            const int sceneIndex = doc.Find("scene") ? doc.Find("scene")->Int(0) : 0;
            if (static_cast<size_t>(sceneIndex) < scenes->Size()) {
                if (const json::Value* sceneNodes = (*scenes)[static_cast<size_t>(sceneIndex)].Find("nodes")) {
                    for (size_t i = 0; i < sceneNodes->Size(); ++i) roots.push_back((*sceneNodes)[i].Int(-1));
                }
            }
        }
        if (roots.empty()) {
            std::vector<bool> isChild(n, false);
            for (size_t i = 0; i < n; ++i) {
                if (const json::Value* children = (*nodes)[i].Find("children")) {
                    for (size_t c = 0; c < children->Size(); ++c) {
                        const int child = (*children)[c].Int(-1);
                        if (child >= 0 && static_cast<size_t>(child) < n) isChild[static_cast<size_t>(child)] = true;
                    }
                }
            }
            for (size_t i = 0; i < n; ++i) if (!isChild[i]) roots.push_back(static_cast<int>(i));
        }

        struct StackItem { int node; Mat4 parent; int depth; };
        std::vector<StackItem> stack;
        // The children loop checks every index it takes from the file; the roots
        // were taken on trust, and a root past the end of the node list is an
        // out-of-bounds read on a malformed file.
        for (int root : roots) {
            if (root < 0) continue;
            if (static_cast<size_t>(root) >= n) {
                return Fail("the scene names root node " + std::to_string(root) + " but the file has "
                            + std::to_string(n) + " node(s)", error);
            }
            stack.push_back(StackItem{root, Mat4(), 0});
        }

        // A node graph is not a tree in a hostile file: a node whose children
        // both point at the next index expands to 2^depth instances, and bounding
        // the depth bounds nothing, because the work is in the breadth. Each node
        // is visited once and the total number of instances is capped.
        std::vector<bool> visited(n, false);
        size_t instanceCount = 0;
        const size_t kInstanceCap = 100000;

        while (!stack.empty()) {
            const StackItem item = stack.back();
            stack.pop_back();
            if (item.depth > 256) return Fail("node hierarchy is deeper than 256", error);
            if (visited[static_cast<size_t>(item.node)]) continue;
            visited[static_cast<size_t>(item.node)] = true;
            if (++instanceCount > kInstanceCap) {
                return Fail("the scene graph expands to more than " + std::to_string(kInstanceCap)
                            + " node instances", error);
            }

            const json::Value& node = (*nodes)[static_cast<size_t>(item.node)];
            const Mat4 local = nodes_[static_cast<size_t>(item.node)].local;
            const Mat4 world = item.parent * local;
            const int mesh = nodeMesh[static_cast<size_t>(item.node)];
            if (mesh >= 0 && static_cast<size_t>(mesh) < meshes_.size()) {
                Instance instance;
                instance.mesh = mesh;
                instance.skin = node.MemberInt("skin", -1);
                instance.world = world;
                instances_.push_back(instance);
            }

            if (const json::Value* children = node.Find("children")) {
                for (size_t c = 0; c < children->Size(); ++c) {
                    const int child = (*children)[c].Int(-1);
                    if (child >= 0 && static_cast<size_t>(child) < n) {
                        stack.push_back(StackItem{child, world, item.depth + 1});
                    }
                }
            }
        }
    }

    if (primitives_.empty()) return Fail("the file has no drawable geometry", error);
    if (instances_.empty()) {
        // A file with meshes but no nodes still deserves to draw: put every mesh
        // at the origin rather than showing an empty screen.
        for (size_t m = 0; m < meshes_.size(); ++m) {
            Instance instance;
            instance.mesh = static_cast<int>(m);
            instances_.push_back(instance);
        }
    }

    // --- bounds --------------------------------------------------------------
    // Local bounds per vertex set, then the eight corners through each instance
    // matrix. That is exact enough for framing a camera and cheap enough to do
    // at load time.
    std::vector<Vec3> localMin(vertexSets_.size()), localMax(vertexSets_.size());
    for (size_t i = 0; i < vertexSets_.size(); ++i) {
        const VertexSet& set = vertexSets_[i];
        bool first = true;
        for (int v = 0; v < set.position.count; ++v) {
            const float* p = reinterpret_cast<const float*>(set.position.data + static_cast<size_t>(v) * set.position.stride);
            const Vec3 pv(p[0], p[1], p[2]);
            if (first) { localMin[i] = pv; localMax[i] = pv; first = false; }
            else { localMin[i] = Min(localMin[i], pv); localMax[i] = Max(localMax[i], pv); }
        }
    }

    bool haveBounds = false;
    for (const Instance& instance : instances_) {
        for (int primitiveIndex : meshes_[static_cast<size_t>(instance.mesh)].primitives) {
            const int vertexSet = primitives_[static_cast<size_t>(primitiveIndex)].vertexSet;
            const Vec3& lo = localMin[static_cast<size_t>(vertexSet)];
            const Vec3& hi = localMax[static_cast<size_t>(vertexSet)];
            for (int corner = 0; corner < 8; ++corner) {
                const Vec3 p((corner & 1) ? hi.x : lo.x,
                             (corner & 2) ? hi.y : lo.y,
                             (corner & 4) ? hi.z : lo.z);
                const Vec3 world = instance.world.TransformPoint(p);
                if (!haveBounds) { boundsMin_ = world; boundsMax_ = world; haveBounds = true; }
                else { boundsMin_ = Min(boundsMin_, world); boundsMax_ = Max(boundsMax_, world); }
            }
        }
    }

    return true;
}

} // namespace nawah
