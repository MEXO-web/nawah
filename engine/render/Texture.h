#pragma once
#include <cstddef>
#include <string>

#include <GLES3/gl3.h>

namespace nawah {

// A 2D texture built from bytes in memory. The bytes are a JPEG or PNG straight
// out of a glTF file, so the decoder lives behind this class and nothing else in
// the engine has to know what a JPEG is.
class Texture {
public:
    Texture() : id_(0), width_(0), height_(0), levels_(0), format_(0), bytes_(0) {}
    ~Texture();

    // A KTX2 (Basis) image is taken down the compressed path instead: the bytes
    // are blocks already, and the GPU keeps them compressed.
    //
    // `srgb` marks colour data: the GPU then hands the shader linear values, so
    // lighting maths is done in the space it is defined in.
    //
    // `maxSize` caps the dimension actually uploaded. A city at 8192 is six
    // 8192x8192 images, which is 1.6 GB of RGBA before mipmaps: more than this
    // machine has. Halving them on the way in makes the same scene renderable,
    // and at 720p the difference is not visible. Zero keeps the file's size.
    bool UploadFromMemory(const unsigned char* bytes, size_t size, bool srgb, int maxSize, std::string* error);
    void Destroy();

    void Bind(int unit) const;
    GLuint Id() const { return id_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    bool Valid() const { return id_ != 0; }

    // Bytes resident, mip chain included, which is the number that runs out.
    // A compressed texture is counted by its blocks, not by four bytes a pixel:
    // that difference is the reason the compressed path exists.
    long Bytes() const {
        if (bytes_ > 0) return bytes_;
        return static_cast<long>(width_) * height_ * 4 + static_cast<long>(width_) * height_ * 4 / 3;
    }

    // Non-zero when the texture is GPU-compressed; the GL format it was uploaded
    // as. Zero means RGBA8, the decoded path.
    int CompressedFormat() const { return format_; }

private:
    GLuint id_;
    int width_;
    int height_;
    int levels_;
    int format_;
    long bytes_;
};

// One upload per distinct image file, shared by every model that names it.
//
// Without this a street of two hundred buildings decodes the same dozen maps two
// hundred times: on this scene 204 models, 769 MB resident, seventy seconds of
// startup, and 1024 px textures unreachable because the copies fill the machine.
// The key is the file the image came from, not the material that uses it, so two
// materials naming one map still get one upload.
class TextureCache {
public:
    // Returns the shared texture for `key`, uploading it on first use. The cache
    // owns it for the life of the process; models hold the pointer and never
    // destroy it.
    static Texture* Acquire(const std::string& key, const unsigned char* bytes, size_t size,
                            bool srgb, int maxSize, std::string* error);
    static long Bytes();
    // How many times Acquire was called, so the difference between requests and
    // uploads is visible in the log rather than argued about.
    static long Requests();
    static int Count();
    static void Clear();
};

} // namespace nawah
