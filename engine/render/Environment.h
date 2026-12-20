#pragma once
#include <string>

#include "../math/Math.h"

namespace nawah {

class Platform;
class Shader;

// The sky as light, taken from an HDRI.
//
// The image is an equirectangular radiance map. Instead of building a cubemap
// and a prefilter chain, its diffuse contribution is projected onto nine
// spherical-harmonic coefficients: that is a handful of numbers, it captures the
// whole hemisphere's colour and direction, and it evaluates in a shader with
// nine dot products. Ramamoorthi and Hanrahan showed that this is enough for
// diffuse light to within a percent, and it costs nothing per frame.
//
// Specular image-based lighting comes from a cubemap built from the same pixels:
// six faces, then a mip chain that stands in for a prefilter, so a rough surface
// samples a blurrier level and a mirror samples the sharpest one. It is an
// approximation of a GGX prefilter (box-filtered mips rather than importance
// sampling), and it is what makes metal read as metal.
class Environment {
public:
    bool LoadFromHdr(Platform& platform, const std::string& path, std::string* error);
    bool Valid() const { return valid_; }

    // Frees the cube texture. Called by the renderer that owns this copy; the
    // class deliberately has no destructor, because SetEnvironment copies one and
    // two destructors freeing one name is worse than a leak.
    void Destroy();
    const std::string& Path() const { return path_; }

    // Nine RGB coefficients, already scaled by the cosine-lobe convolution, so
    // the shader only has to evaluate the basis.
    const Vec3* Coefficients() const { return coefficients_; }

    // The average sky and ground colours, kept for the fog and as a fallback.
    Vec3 SkyColor() const { return skyColor_; }
    Vec3 GroundColor() const { return groundColor_; }

    // Where the brightest part of the image is: a sun direction when the HDRI
    // has a sun in it.
    Vec3 BrightestDirection() const { return brightest_; }
    float BrightestLuminance() const { return brightestLuminance_; }

    void ApplyTo(Shader& shader) const;

    // Binds the prefiltered environment cubemap and returns its mip count, or 0
    // when there is no environment.
    int BindCube(int unit) const;

    // CPU side: the equirect pixels are turned into six faces and their mips.
    void BuildCube(const float* pixels, int width, int height);
    int CubeSize() const { return cubeSize_; }

private:
    Vec3 coefficients_[9];
    Vec3 skyColor_ = Vec3(0.2f, 0.3f, 0.5f);
    Vec3 groundColor_ = Vec3(0.15f, 0.14f, 0.13f);
    Vec3 brightest_ = Vec3(0.0f, 1.0f, 0.0f);
    float brightestLuminance_ = 0.0f;
    std::string path_;
    bool valid_ = false;

    unsigned int cubeTexture_ = 0;
    int cubeSize_ = 0;
    int cubeMips_ = 0;
};

} // namespace nawah
