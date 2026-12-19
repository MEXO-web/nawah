#include "Texture.h"

#include <cstdio>

// Public domain, single header, and it decodes both JPEG and PNG, which is what
// glTF exporters embed. Vendored rather than linked: see third_party/README.md.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "../third_party/stb_image.h"

namespace nawah {

Texture::~Texture() { Destroy(); }

bool Texture::UploadFromMemory(const unsigned char* bytes, size_t size, bool srgb, std::string* error) {
    int width = 0, height = 0, channels = 0;
    // Four channels always: the driver wants a byte-aligned row, and the alpha
    // channel costs nothing on a phone's tile memory.
    unsigned char* pixels = stbi_load_from_memory(bytes, static_cast<int>(size), &width, &height, &channels, 4);
    if (pixels == nullptr) {
        if (error) *error = std::string("image decode failed: ") + stbi_failure_reason();
        return false;
    }

    Destroy();
    glGenTextures(1, &id_);
    glBindTexture(GL_TEXTURE_2D, id_);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, width, height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);

    // City textures are seen at a grazing angle from above; mipmapping without
    // anisotropic filtering smears them along the street.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);

    stbi_image_free(pixels);

    width_ = width;
    height_ = height;
    return true;
}

void Texture::Destroy() {
    if (id_ != 0) {
        glDeleteTextures(1, &id_);
        id_ = 0;
    }
    width_ = height_ = 0;
}

void Texture::Bind(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, id_);
}

} // namespace nawah
