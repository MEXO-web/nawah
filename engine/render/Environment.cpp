#include "Environment.h"

#include <cmath>
#include <vector>

#include "../platform/Platform.h"
#include "Shader.h"

// The image decoder is compiled once, in third_party/stb_image_impl.cpp.
#include "../third_party/stb_image.h"

namespace nawah {

namespace {

// Real spherical harmonics up to l = 2, in the order the shader expects:
// 0: Y00, 1: Y1-1(y), 2: Y10(z), 3: Y11(x), 4: Y2-2(xy), 5: Y2-1(yz),
// 6: Y20, 7: Y21(xz), 8: Y22.
void EvaluateBasis(const Vec3& d, float* y) {
    y[0] = 0.282095f;
    y[1] = 0.488603f * d.y;
    y[2] = 0.488603f * d.z;
    y[3] = 0.488603f * d.x;
    y[4] = 1.092548f * d.x * d.y;
    y[5] = 1.092548f * d.y * d.z;
    y[6] = 0.315392f * (3.0f * d.z * d.z - 1.0f);
    y[7] = 1.092548f * d.x * d.z;
    y[8] = 0.546274f * (d.x * d.x - d.y * d.y);
}

} // namespace

bool Environment::LoadFromHdr(Platform& platform, const std::string& path, std::string* error) {
    std::vector<unsigned char> bytes;
    if (!platform.LoadFile(path.c_str(), &bytes)) {
        if (error) *error = "could not read the environment '" + path + "'";
        return false;
    }

    int width = 0, height = 0, channels = 0;
    float* pixels = stbi_loadf_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 3);
    if (pixels == nullptr) {
        if (error) *error = std::string("could not decode the HDR image: ") + stbi_failure_reason();
        return false;
    }

    for (int i = 0; i < 9; ++i) coefficients_[i] = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 sky(0.0f, 0.0f, 0.0f), ground(0.0f, 0.0f, 0.0f);
    double skyWeight = 0.0, groundWeight = 0.0;
    brightestLuminance_ = 0.0f;

    // Equirectangular: u runs around, v from the zenith down. The solid angle of
    // a texel is not uniform, which is what the sin(theta) term corrects.
    const float twoPi = 2.0f * kPi;
    for (int y = 0; y < height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
        const float theta = v * kPi;
        const float sinTheta = std::sin(theta);
        const float cosTheta = std::cos(theta);
        const float solidAngle = (twoPi / static_cast<float>(width)) * (kPi / static_cast<float>(height)) * sinTheta;

        for (int x = 0; x < width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
            const float phi = u * twoPi;

            const Vec3 direction(sinTheta * std::cos(phi), cosTheta, sinTheta * std::sin(phi));
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 3;
            const Vec3 radiance(pixels[index], pixels[index + 1], pixels[index + 2]);

            float basis[9];
            EvaluateBasis(direction, basis);
            for (int i = 0; i < 9; ++i) coefficients_[i] += radiance * (basis[i] * solidAngle);

            const float luminance = 0.2126f * radiance.x + 0.7152f * radiance.y + 0.0722f * radiance.z;
            if (luminance > brightestLuminance_) {
                brightestLuminance_ = luminance;
                brightest_ = direction;
            }

            if (direction.y >= 0.0f) { sky += radiance * solidAngle; skyWeight += solidAngle; }
            else { ground += radiance * solidAngle; groundWeight += solidAngle; }
        }
    }

    stbi_image_free(pixels);

    if (skyWeight > 0.0) skyColor_ = sky / static_cast<float>(skyWeight);
    if (groundWeight > 0.0) groundColor_ = ground / static_cast<float>(groundWeight);

    // Normalise to the image's own average brightness, so `environment.intensity`
    // in the scene means something on every HDRI: 1.0 is "a sky as bright as this
    // one on average", not "whatever numbers this file happens to contain".
    const double totalWeight = skyWeight + groundWeight;
    if (totalWeight > 0.0) {
        const Vec3 average = (sky * static_cast<float>(skyWeight) + ground * static_cast<float>(groundWeight)) / static_cast<float>(totalWeight);
        const float meanLuminance = 0.2126f * average.x + 0.7152f * average.y + 0.0722f * average.z;
        if (meanLuminance > 1e-4f) {
            const float scale = 1.0f / meanLuminance;
            for (int i = 0; i < 9; ++i) coefficients_[i] *= scale;
            skyColor_ *= scale;
            groundColor_ *= scale;
        }
    }

    // Fold in the cosine-lobe convolution: a constant, a linear and a quadratic
    // term. After this the shader evaluates the basis and multiplies by albedo.
    const float a0 = kPi;
    const float a1 = 2.0f * kPi / 3.0f;
    const float a2 = kPi / 4.0f;
    coefficients_[0] *= a0;
    for (int i = 1; i <= 3; ++i) coefficients_[i] *= a1;
    for (int i = 4; i <= 8; ++i) coefficients_[i] *= a2;

    path_ = path;
    valid_ = true;
    return true;
}

void Environment::ApplyTo(Shader& shader) const {
    if (!valid_) return;
    for (int i = 0; i < 9; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "uEnvSh[%d]", i);
        shader.SetVec3(name, coefficients_[i]);
    }
    shader.SetInt("uHasEnvironment", 1);
}

} // namespace nawah
