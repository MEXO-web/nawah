#include "Texture.h"
#include <cstdlib>

#include <map>
#include <memory>
#include <vector>

#include <cstdio>
#include <vector>

// Public domain, single header, and it decodes JPEG, PNG and HDR. The
// implementation lives in third_party/stb_image_impl.cpp.
#include "../third_party/stb_image.h"

namespace nawah {
// City textures are seen at a grazing angle from above, and a plain mip chain
// answers that by collapsing to the average of the whole map: a pavement that is
// detailed at your feet is a flat wash three metres out. Anisotropic filtering is
// the sampler taking more than one sample along the direction the surface is
// foreshortened in, and it is the difference between a street with a surface and
// a street with a colour.
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

static float MaxAnisotropy() {
    static float cached = -1.0f;
    if (cached >= 0.0f) return cached;
    cached = 1.0f;
    if (const char* requested = std::getenv("NAWAH_ANISO")) {
        const int asked = std::atoi(requested);
        if (asked >= 1 && asked <= 16) {
            cached = static_cast<float>(asked);
            return cached;
        }
    }
    while (glGetError() != GL_NO_ERROR) { }
    GLfloat value = 1.0f;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &value);
    if (glGetError() == GL_NO_ERROR && value > 1.0f) {
        cached = value > 8.0f ? 8.0f : value;
    }
    return cached;
}



namespace {

// Halve an RGBA image by averaging 2x2 blocks. Averaging rather than dropping
// pixels keeps the mip chain from shimmering on a rooftop edge.
// A side of one pixel, or an odd side, cannot be halved evenly. Dropping the
// remainder would lose a row or a column of a texture, and refusing to halve at
// all would leave a 4096x1 strip at full width. Each sample clamps to the last
// row or column instead, so an odd side comes down too and a one-pixel side stays
// one pixel and repeats itself.
void HalveRgba(const unsigned char* source, int width, int height, std::vector<unsigned char>* out) {
    const int halfWidth = width > 1 ? width / 2 : 1;
    const int halfHeight = height > 1 ? height / 2 : 1;
    out->assign(static_cast<size_t>(halfWidth) * static_cast<size_t>(halfHeight) * 4, 0);
    for (int y = 0; y < halfHeight; ++y) {
        const int top = y * 2 < height ? y * 2 : height - 1;
        const int bottom = y * 2 + 1 < height ? y * 2 + 1 : height - 1;
        for (int x = 0; x < halfWidth; ++x) {
            const int left = x * 2 < width ? x * 2 : width - 1;
            const int right = x * 2 + 1 < width ? x * 2 + 1 : width - 1;
            for (int channel = 0; channel < 4; ++channel) {
                const int a = source[(static_cast<size_t>(top) * width + left) * 4 + channel];
                const int b = source[(static_cast<size_t>(top) * width + right) * 4 + channel];
                const int c = source[(static_cast<size_t>(bottom) * width + left) * 4 + channel];
                const int d = source[(static_cast<size_t>(bottom) * width + right) * 4 + channel];
                (*out)[(static_cast<size_t>(y) * halfWidth + x) * 4 + channel] =
                    static_cast<unsigned char>((a + b + c + d) / 4);
            }
        }
    }
}

} // namespace


// The largest decode allowed, from the environment so a machine with more memory
// can raise it without a rebuild.
int DecodeBudgetMb() {
    const char* text = std::getenv("NAWAH_TEXTURE_DECODE_MB");
    const int value = text != nullptr ? std::atoi(text) : 0;
    if (value >= 4 && value <= 4096) return value;
    return 96;
}

Texture::~Texture() { Destroy(); }

bool Texture::UploadFromMemory(const unsigned char* bytes, size_t size, bool srgb, int maxSize, std::string* error) {
    int width = 0, height = 0, channels = 0;
    // What the decode will cost, read from the header before a byte of pixels is
    // allocated. stb decodes at full size and only then does this file halve the
    // image down, so an 8192x8192 map asks for 268 MB in one allocation before
    // any cap is applied - on a phone that is the whole heap, and it happens
    // inside the frame. The budget is the largest decode allowed; a map over it
    // is refused by name so the person can downscale it, rather than taking the
    // page down with it.
    const int kDecodeBudgetMb = DecodeBudgetMb();
    if (stbi_info_from_memory(bytes, static_cast<int>(size), &width, &height, &channels)) {
        const long long decodedBytes = static_cast<long long>(width) * height * 4;
        if (decodedBytes > static_cast<long long>(kDecodeBudgetMb) * 1024 * 1024) {
            if (error) {
                *error = "image is " + std::to_string(width) + "x" + std::to_string(height) +
                         ", which decodes to " + std::to_string(decodedBytes / (1024 * 1024)) +
                         " MB; the budget is " + std::to_string(kDecodeBudgetMb) +
                         " MB (NAWAH_TEXTURE_DECODE_MB)";
            }
            return false;
        }
    }
    // Four channels always: the driver wants a byte-aligned row, and the alpha
    // channel costs nothing on a phone's tile memory.
    unsigned char* pixels = stbi_load_from_memory(bytes, static_cast<int>(size), &width, &height, &channels, 4);
    if (pixels == nullptr) {
        if (error) *error = std::string("image decode failed: ") + stbi_failure_reason();
        return false;
    }

    const unsigned char* upload = pixels;
    int uploadWidth = width;
    int uploadHeight = height;

    // Downsample through two alternating buffers, so a 8192 image is never
    // decoded, halved and kept all at once.
    std::vector<unsigned char> bufferA;
    std::vector<unsigned char> bufferB;
    bool usingA = true;
    if (maxSize > 0) {
        // Either side over the cap means the image is over the cap. Requiring
        // both meant a 4096x512 strip was never reduced at all, because its
        // height already fitted.
        // Either side over the cap means the image is over the cap, and an odd
        // side no longer stops the descent: the halving clamps, so a 4097x2048
        // image keeps coming down and a 4096x1 strip loses only its width.
        while ((uploadWidth > maxSize || uploadHeight > maxSize) &&
               (uploadWidth > 1 || uploadHeight > 1)) {
            std::vector<unsigned char>& destination = usingA ? bufferA : bufferB;
            HalveRgba(upload, uploadWidth, uploadHeight, &destination);
            uploadWidth = uploadWidth > 1 ? uploadWidth / 2 : 1;
            uploadHeight = uploadHeight > 1 ? uploadHeight / 2 : 1;
            upload = destination.data();
            usingA = !usingA;
        }
    }

    Destroy();
    glGenTextures(1, &id_);
    glBindTexture(GL_TEXTURE_2D, id_);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, uploadWidth, uploadHeight, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, upload);
    glGenerateMipmap(GL_TEXTURE_2D);

    // City textures are seen at a grazing angle from above; mipmapping without
    // anisotropic filtering smears them along the street.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    const float anisotropy = MaxAnisotropy();
    if (anisotropy > 1.0f) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, anisotropy);
    glBindTexture(GL_TEXTURE_2D, 0);

    stbi_image_free(pixels);
    bufferA.clear(); bufferA.shrink_to_fit();
    bufferB.clear(); bufferB.shrink_to_fit();

    width_ = uploadWidth;
    height_ = uploadHeight;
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

namespace nawah {

namespace {
long& RequestCount() {
    static long count = 0;
    return count;
}

std::map<std::string, std::unique_ptr<Texture>>& CacheStore() {
    static std::map<std::string, std::unique_ptr<Texture>> store;
    return store;
}
} // namespace

Texture* TextureCache::Acquire(const std::string& key, const unsigned char* bytes, size_t size,
                               bool srgb, int maxSize, std::string* error) {
    ++RequestCount();
    auto& store = CacheStore();
    auto found = store.find(key);
    if (found != store.end()) return found->second.get();

    std::unique_ptr<Texture> texture(new Texture());
    if (!texture->UploadFromMemory(bytes, size, srgb, maxSize, error)) return nullptr;
    Texture* raw = texture.get();
    store[key] = std::move(texture);
    return raw;
}

long TextureCache::Bytes() {
    long total = 0;
    for (const auto& entry : CacheStore()) total += entry.second->Bytes();
    return total;
}

int TextureCache::Count() { return static_cast<int>(CacheStore().size()); }

long TextureCache::Requests() { return RequestCount(); }

void TextureCache::Clear() {
    for (auto& entry : CacheStore()) entry.second->Destroy();
    CacheStore().clear();
}

} // namespace nawah
