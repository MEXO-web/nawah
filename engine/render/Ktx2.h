#pragma once
#include <cstddef>
#include <string>

namespace nawah {

// KTX2, the container the GPU-compressed textures travel in.
//
// A PNG arrives as pixels and the driver has to be handed 4 bytes a pixel; a
// KTX2 arrives as blocks that are already compressed and go straight to the GPU
// at 4 or 8 bits a pixel. The payload here is Basis Universal, which means one
// file can be transcoded to whichever block format the device actually has:
// ASTC on a phone, BC7 or BC1 on a desktop. That choice is made once per process
// from the extensions the context reports, not guessed from the platform.
bool IsKtx2(const unsigned char* bytes, size_t size);

struct Ktx2Upload {
    unsigned int id = 0;    // GL texture name, 0 on failure
    int width = 0;
    int height = 0;
    int levels = 0;
    int glFormat = 0;       // the compressed GL format actually used
    long bytes = 0;         // resident bytes, mip chain included
};

// Uploads `bytes` as a compressed 2D texture. `srgb` picks the sRGB variant of
// the chosen format, so colour is linearised by the GPU exactly as the RGBA8
// path does. `maxSize` caps the dimension the way it does on the PNG path: the
// first mip that fits becomes level 0.
Ktx2Upload UploadKtx2(const unsigned char* bytes, size_t size, bool srgb, int maxSize, std::string* error);

} // namespace nawah
