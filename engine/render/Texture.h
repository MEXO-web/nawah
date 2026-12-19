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
    Texture() : id_(0), width_(0), height_(0) {}
    ~Texture();

    // `srgb` marks colour data: the GPU then hands the shader linear values, so
    // lighting maths is done in the space it is defined in.
    bool UploadFromMemory(const unsigned char* bytes, size_t size, bool srgb, std::string* error);
    void Destroy();

    void Bind(int unit) const;
    GLuint Id() const { return id_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    bool Valid() const { return id_ != 0; }

private:
    GLuint id_;
    int width_;
    int height_;
};

} // namespace nawah
