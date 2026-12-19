// One translation unit owns the stb_image implementation, so the JPEG, PNG and
// HDR decoders are compiled once and every other file just includes the header.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_HDR
#include "stb_image.h"
