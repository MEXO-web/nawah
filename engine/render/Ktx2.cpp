#include "Ktx2.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <GLES3/gl3.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/html5_webgl.h>
#endif

#include "../third_party/basisu/basisu_transcoder.h"

// The GLES3 headers the engine builds against carry no desktop block formats:
// S3TC, BPTC and the ASTC 4x4 pair are extensions, so their enums are written out
// here with the values from the extension specifications.
#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#endif
#ifndef GL_COMPRESSED_SRGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_SRGB_S3TC_DXT1_EXT 0x8C4C
#endif
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM 0x8E8C
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM
#define GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM 0x8E8D
#endif
#ifndef GL_COMPRESSED_RGBA_ASTC_4x4_KHR
#define GL_COMPRESSED_RGBA_ASTC_4x4_KHR 0x93B0
#endif
#ifndef GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR
#define GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR 0x93D0
#endif
#ifndef GL_COMPRESSED_RGBA8_ETC2_EAC
#define GL_COMPRESSED_RGBA8_ETC2_EAC 0x9278
#endif
#ifndef GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC
#define GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC 0x9279
#endif

namespace nawah {

namespace {

// The KTX2 identifier, byte for byte. A file that starts with this is a KTX2 and
// nothing else has to be tried first.
const unsigned char kKtx2Magic[12] = {0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32,
                                      0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A};

// What the context says it can take. Filled once per process, because the answer
// cannot change while the context lives.
struct BlockChoice {
    bool astc = false;
    bool bc7 = false;
    bool etc2 = false;
    bool bc1 = false;
};

std::string ExtensionString() {
#ifdef __EMSCRIPTEN__
    // In WebGL2 glGetString(GL_EXTENSIONS) is null: the list lives on the
    // context object, and Emscripten exposes it here. The string is owned by the
    // runtime and stays valid while the context lives, so it is copied, not freed.
    const char* extensions = emscripten_webgl_get_supported_extensions();
    return extensions != nullptr ? std::string(extensions) : std::string();
#else
    const char* extensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    return extensions != nullptr ? std::string(extensions) : std::string();
#endif
}

bool HasExtension(const std::string& list, const char* name) {
    return list.find(name) != std::string::npos;
}

// A context reports the same block format under a WebGL name and a GL name: the
// ones that matter here are WEBGL_compressed_texture_* on the WebGL2 side and
// GL_*_EXT/KHR/ARB on desktop GL. Only the WebGL spelling was tested for, so a
// native GL context matched almost nothing and fell through to the format that
// happened to share a name with it.
bool HasAnyExtension(const std::string& list, const char* const* names, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (HasExtension(list, names[i])) return true;
    }
    return false;
}

const BlockChoice& DeviceBlocks() {
    static BlockChoice choice;
    static bool queried = false;
    if (queried) return choice;
    queried = true;
    const std::string extensions = ExtensionString();
    static const char* const kAstc[] = {"WEBGL_compressed_texture_astc", "KHR_texture_compression_astc_ldr",
                                        "OES_texture_compression_astc"};
    static const char* const kBc7[] = {"EXT_texture_compression_bptc", "ARB_texture_compression_bptc"};
    static const char* const kEtc2[] = {"WEBGL_compressed_texture_etc", "ARB_ES3_compatibility",
                                        "OES_compressed_ETC2_RGBA8_texture"};
    static const char* const kBc1[] = {"WEBGL_compressed_texture_s3tc", "EXT_texture_compression_s3tc"};
    choice.astc = HasAnyExtension(extensions, kAstc, sizeof(kAstc) / sizeof(kAstc[0]));
    choice.bc7 = HasAnyExtension(extensions, kBc7, sizeof(kBc7) / sizeof(kBc7[0]));
    choice.etc2 = HasAnyExtension(extensions, kEtc2, sizeof(kEtc2) / sizeof(kEtc2[0]));
    choice.bc1 = HasAnyExtension(extensions, kBc1, sizeof(kBc1) / sizeof(kBc1[0]));
    return choice;
}

// The GL format and the transcoder target travel together: transcoding to BC7
// and uploading as BC1 would hand the driver blocks it cannot read.
struct Target {
    basist::transcoder_texture_format format = basist::transcoder_texture_format::cTFBC1_RGB;
    GLenum glFormat = GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
    int bytesPerBlock = 8;
    bool valid = false;
};

Target MakeTarget(const char* family, bool srgb) {
    Target target;
    if (std::strcmp(family, "astc") == 0) {
        target.format = basist::transcoder_texture_format::cTFASTC_4x4_RGBA;
        target.glFormat = srgb ? GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR : GL_COMPRESSED_RGBA_ASTC_4x4_KHR;
        target.bytesPerBlock = 16;
        target.valid = true;
    } else if (std::strcmp(family, "bc7") == 0) {
        // BC7 has no opaque variant: the format always carries four channels.
        target.format = basist::transcoder_texture_format::cTFBC7_RGBA;
        target.glFormat = srgb ? GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM : GL_COMPRESSED_RGBA_BPTC_UNORM;
        target.bytesPerBlock = 16;
        target.valid = true;
    } else if (std::strcmp(family, "etc2") == 0) {
        // The transcoder offers ETC2 as RGBA only; ETC1 RGB blocks are a subset
        // and uploading them as ETC2 is not worth the risk of a driver that
        // reads them differently.
        target.format = basist::transcoder_texture_format::cTFETC2_RGBA;
        target.glFormat = srgb ? GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC : GL_COMPRESSED_RGBA8_ETC2_EAC;
        target.bytesPerBlock = 16;
        target.valid = true;
    } else if (std::strcmp(family, "bc1") == 0) {
        target.format = basist::transcoder_texture_format::cTFBC1_RGB;
        target.glFormat = srgb ? GL_COMPRESSED_SRGB_S3TC_DXT1_EXT : GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
        target.bytesPerBlock = 8;
        target.valid = true;
    }
    return target;
}

// The first format the context reports wins. ASTC 4x4 is what an Android phone
// has and it keeps a facade sharp at 512 px; BC7 is the desktop equivalent; ETC2
// covers phones that report ETC2 but not ASTC; BC1 is the floor, four bits a
// pixel.
Target ChooseTarget(bool srgb) {
    const BlockChoice& choice = DeviceBlocks();
    // A pinned format, for checking one device's path on another: the extension
    // list a phone reports is not the one a desktop context reports.
    if (const char* forced = std::getenv("NAWAH_KTX2_FORMAT")) {
        if (forced[0] != '\0') {
            const Target target = MakeTarget(forced, srgb);
            if (target.valid) return target;
        }
    }
    if (choice.astc) return MakeTarget("astc", srgb);
    if (choice.bc7) return MakeTarget("bc7", srgb);
    if (choice.etc2) return MakeTarget("etc2", srgb);
    if (choice.bc1) return MakeTarget("bc1", srgb);
    return Target();
}

long ResidentBytes(int width, int height, int levels, int bytesPerBlock) {
    long total = 0;
    int w = width;
    int h = height;
    for (int level = 0; level < levels; ++level) {
        const long blocks = static_cast<long>((w + 3) / 4) * static_cast<long>((h + 3) / 4);
        total += blocks * bytesPerBlock;
        if (w == 1 && h == 1) break;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    return total;
}

} // namespace

bool IsKtx2(const unsigned char* bytes, size_t size) {
    return bytes != nullptr && size >= sizeof(kKtx2Magic) &&
           std::memcmp(bytes, kKtx2Magic, sizeof(kKtx2Magic)) == 0;
}

Ktx2Upload UploadKtx2(const unsigned char* bytes, size_t size, bool srgb, int maxSize, std::string* error) {
    Ktx2Upload out;

    // ktx2_transcoder, not basisu_transcoder: this is the container reader, and
    // it is the one that knows about levels, layers and faces. The tables the
    // transcode path indexes into are built once per process.
    static bool initialized = false;
    if (!initialized) { basist::basisu_transcoder_init(); initialized = true; }

    basist::ktx2_transcoder transcoder;
    if (!transcoder.init(bytes, static_cast<uint32_t>(size))) {
        if (error) *error = "the KTX2 header did not parse";
        return out;
    }
    if (transcoder.get_layers() > 1 || transcoder.get_faces() > 1) {
        if (error) *error = "array and cubemap KTX2 textures are not supported";
        return out;
    }
    if (!transcoder.start_transcoding()) {
        if (error) *error = "the KTX2 payload did not start transcoding";
        return out;
    }

    const Target target = ChooseTarget(srgb);
    if (!target.valid) {
        if (error) *error = "no compressed texture format this context accepts";
        return out;
    }
    const uint32_t levelCount = transcoder.get_levels();
    if (levelCount == 0) {
        if (error) *error = "the KTX2 file has no readable mip levels";
        return out;
    }

    // maxSize caps what reaches the GPU, the same way it does on the PNG path:
    // skip the levels above the cap instead of decoding and halving them, which
    // on a compressed texture would mean decoding to RGBA and re-encoding.
    uint32_t firstLevel = 0;
    if (maxSize > 0) {
        for (uint32_t level = 0; level < levelCount; ++level) {
            basist::ktx2_image_level_info info;
            if (!transcoder.get_image_level_info(info, level, 0, 0)) break;
            if (static_cast<int>(info.m_width) <= maxSize && static_cast<int>(info.m_height) <= maxSize) { firstLevel = level; break; }
            firstLevel = level;
        }
    }

    GLuint id = 0;
    glGenTextures(1, &id);
    if (id == 0) {
        if (error) *error = "the driver would not make a texture";
        return out;
    }
    glBindTexture(GL_TEXTURE_2D, id);

    int uploadedLevels = 0;
    int baseWidth = 0, baseHeight = 0;
    for (uint32_t level = firstLevel; level < levelCount; ++level) {
        basist::ktx2_image_level_info info;
        if (!transcoder.get_image_level_info(info, level, 0, 0)) break;
        const uint32_t width = info.m_width;
        const uint32_t height = info.m_height;
        const uint32_t blocks = info.m_total_blocks;
        const uint32_t bufferSize = blocks * static_cast<uint32_t>(target.bytesPerBlock);
        std::vector<unsigned char> decoded(bufferSize);
        if (!transcoder.transcode_image_level(level, 0, 0, decoded.data(), blocks, target.format)) {
            glDeleteTextures(1, &id);
            if (error) *error = "a KTX2 mip level did not transcode";
            return out;
        }
        const GLsizei uploadLevel = static_cast<GLsizei>(level - firstLevel);
        // The size the chain requires, not the size the container reports: a
        // block format pads the last levels up to the block size, so a 512
        // chain's 2x2 and 1x1 levels both come back as 4x4. A level that does
        // not halve the way the chain expects leaves the texture incomplete, and
        // a driver that finds it incomplete samples the whole texture as black -
        // which is what a street of brick walls turned into.
        const uint32_t levelWidth =
            uploadLevel == 0 ? width : std::max(1u, static_cast<uint32_t>(baseWidth) >> uploadLevel);
        const uint32_t levelHeight =
            uploadLevel == 0 ? height : std::max(1u, static_cast<uint32_t>(baseHeight) >> uploadLevel);
        glCompressedTexImage2D(GL_TEXTURE_2D, uploadLevel, target.glFormat, static_cast<GLsizei>(levelWidth),
                               static_cast<GLsizei>(levelHeight), 0, static_cast<GLsizei>(bufferSize), decoded.data());
        if (uploadedLevels == 0) { baseWidth = static_cast<int>(width); baseHeight = static_cast<int>(height); }
        ++uploadedLevels;
    }
    if (uploadedLevels == 0) {
        glDeleteTextures(1, &id);
        if (error) *error = "no mip level reached the GPU";
        return out;
    }

    // No glGenerateMipmap here: the chain came with the file, and asking the
    // driver to rebuild it would replace real mips with generated ones.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, uploadedLevels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);

    out.id = id;
    out.width = baseWidth;
    out.height = baseHeight;
    out.levels = uploadedLevels;
    out.glFormat = static_cast<int>(target.glFormat);
    out.bytes = ResidentBytes(baseWidth, baseHeight, uploadedLevels, target.bytesPerBlock);
    return out;
}

} // namespace nawah
