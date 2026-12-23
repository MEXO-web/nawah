#include "Ktx2.h"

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

namespace nawah {

namespace {

// The KTX2 identifier, byte for byte. A file that starts with this is a KTX2 and
// nothing else has to be tried first.
const unsigned char kKtx2Magic[12] = {0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32,
                                      0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A};

// ASTC 4x4 is what an Android phone has and it keeps a facade sharp at 512 px;
// BC7 is the desktop equivalent; ETC2 covers phones that report ETC2 but not
// ASTC; BC1 is the floor, 4 bits a pixel and no alpha. The order matters: the
// first one the context reports wins.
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

const BlockChoice& DeviceBlocks() {
    static BlockChoice choice;
    static bool queried = false;
    if (queried) return choice;
    queried = true;
    const std::string extensions = ExtensionString();
    choice.astc = HasExtension(extensions, "WEBGL_compressed_texture_astc");
    choice.bc7 = HasExtension(extensions, "EXT_texture_compression_bptc");
    choice.etc2 = HasExtension(extensions, "WEBGL_compressed_texture_etc");
    choice.bc1 = HasExtension(extensions, "WEBGL_compressed_texture_s3tc");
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

Target ChooseTarget(bool srgb) {
    const BlockChoice& choice = DeviceBlocks();
    Target target;
    if (choice.astc) {
        target.format = basist::transcoder_texture_format::cTFASTC_4x4_RGBA;
        target.glFormat = srgb ? GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR : GL_COMPRESSED_RGBA_ASTC_4x4_KHR;
        target.bytesPerBlock = 16;
        target.valid = true;
        return target;
    }
    if (choice.bc7) {
        target.format = basist::transcoder_texture_format::cTFBC7_RGBA;
        target.glFormat = srgb ? GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM : GL_COMPRESSED_RGBA_BPTC_UNORM;
        target.bytesPerBlock = 16;
        target.valid = true;
        return target;
    }
    if (choice.etc2) {
        target.format = basist::transcoder_texture_format::cTFETC2_RGBA;
        target.glFormat = srgb ? 0x9279 /* SRGB8_ALPHA8_ETC2_EAC */ : 0x9278 /* RGBA8_ETC2_EAC */;
        target.bytesPerBlock = 16;
        target.valid = true;
        return target;
    }
    if (choice.bc1) {
        target.format = basist::transcoder_texture_format::cTFBC1_RGB;
        target.glFormat = srgb ? GL_COMPRESSED_SRGB_S3TC_DXT1_EXT : GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
        target.bytesPerBlock = 8;
        target.valid = true;
        return target;
    }
    return target;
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
    const Target target = ChooseTarget(srgb);
    if (!target.valid) {
        if (error) *error = "no compressed texture format this context accepts";
        return out;
    }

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
        glCompressedTexImage2D(GL_TEXTURE_2D, uploadLevel, target.glFormat, static_cast<GLsizei>(width),
                               static_cast<GLsizei>(height), 0, static_cast<GLsizei>(bufferSize), decoded.data());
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
