#include "Environment.h"

#include <cmath>
#include <vector>

#include "../platform/Platform.h"
#include "Shader.h"

// The image decoder is compiled once, in third_party/stb_image_impl.cpp.
#include "../third_party/stb_image.h"

namespace nawah {

namespace {

// Bilinear read of the equirectangular image in the direction of `d`.
Vec3 SampleEquirect(const float* pixels, int width, int height, const Vec3& d) {
    const float twoPi = 2.0f * kPi;
    float u = std::atan2(d.z, d.x) / twoPi + 0.5f;
    float v = std::acos(d.y > 1.0f ? 1.0f : (d.y < -1.0f ? -1.0f : d.y)) / kPi;
    u = u - std::floor(u);
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;

    const float fx = u * static_cast<float>(width) - 0.5f;
    const float fy = v * static_cast<float>(height) - 0.5f;
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    Vec3 result(0.0f, 0.0f, 0.0f);
    for (int j = 0; j < 2; ++j) {
        const int y = (y0 + j) < 0 ? 0 : ((y0 + j) >= height ? height - 1 : (y0 + j));
        for (int i = 0; i < 2; ++i) {
            int x = (x0 + i) % width;
            if (x < 0) x += width;
            const size_t index = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 3;
            const float weight = (i == 0 ? 1.0f - tx : tx) * (j == 0 ? 1.0f - ty : ty);
            result += Vec3(pixels[index], pixels[index + 1], pixels[index + 2]) * weight;
        }
    }
    return result;
}

// Direction of a cube texel. s and t run -1..1 across the face with t pointing
// down, which is the layout GL_TEXTURE_CUBE_MAP expects.
// One row per cube face, in the order GL_TEXTURE_CUBE_MAP_POSITIVE_X + face:
// the face normal, and the axes s and t run along with their signs. A table
// rather than a switch, so the six faces sit next to each other and an
// asymmetry between them is visible.
struct CubeFace {
    Vec3 normal;
    Vec3 sAxis;
    Vec3 tAxis;
};

const CubeFace kCubeFaces[6] = {
    {Vec3(1.0f, 0.0f, 0.0f),  Vec3(0.0f, 0.0f, -1.0f), Vec3(0.0f, -1.0f, 0.0f)},
    {Vec3(-1.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 1.0f),  Vec3(0.0f, -1.0f, 0.0f)},
    {Vec3(0.0f, 1.0f, 0.0f),  Vec3(1.0f, 0.0f, 0.0f),  Vec3(0.0f, 0.0f, 1.0f)},
    {Vec3(0.0f, -1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),  Vec3(0.0f, 0.0f, -1.0f)},
    {Vec3(0.0f, 0.0f, 1.0f),  Vec3(1.0f, 0.0f, 0.0f),  Vec3(0.0f, -1.0f, 0.0f)},
    {Vec3(0.0f, 0.0f, -1.0f), Vec3(-1.0f, 0.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f)},
};

Vec3 CubeDirection(int face, float s, float t) {
    if (face < 0 || face > 5) face = 5;
    const CubeFace& f = kCubeFaces[face];
    return Vec3(f.normal.x + f.sAxis.x * s + f.tAxis.x * t,
                f.normal.y + f.sAxis.y * s + f.tAxis.y * t,
                f.normal.z + f.sAxis.z * s + f.tAxis.z * t);
}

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

void Environment::Destroy() {
    if (cubeTexture_ != 0) {
        glDeleteTextures(1, &cubeTexture_);
        cubeTexture_ = 0;
    }
    valid_ = false;
}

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

    BuildCube(pixels, width, height);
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

// Six faces of the equirect image, then a mip chain that blurs as it shrinks.
// A box-filtered chain is not a true GGX prefilter, but it is monotonic in
// roughness, it costs one pass at load time instead of a shader per mip, and a
// mirror still samples level 0 exactly.
void Environment::BuildCube(const float* pixels, int width, int height) {
    // A mirror samples level 0 of this cube directly, so its resolution is the
    // resolution of every reflection in the scene. At 128 a window mirrors a
    // 128-pixel picture of the whole street: magnified across a pane at a
    // grazing angle it turns into blocks and stripes that look like a rendering
    // bug rather than a reflection. 512 is sixteen times the samples and still
    // builds in well under a second at load.
    cubeSize_ = 512;
    int mips = 0;
    for (int size = cubeSize_; size >= 1; size >>= 1) ++mips;
    cubeMips_ = mips;

    if (cubeTexture_ == 0) glGenTextures(1, &cubeTexture_);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubeTexture_);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    std::vector<std::vector<float>> faces(6);
    int size = cubeSize_;
    for (int face = 0; face < 6; ++face) {
        std::vector<float>& data = faces[static_cast<size_t>(face)];
        data.resize(static_cast<size_t>(size) * size * 3);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const float s = (static_cast<float>(x) + 0.5f) / size * 2.0f - 1.0f;
                const float t = (static_cast<float>(y) + 0.5f) / size * 2.0f - 1.0f;
                const Vec3 value = SampleEquirect(pixels, width, height, Normalize(CubeDirection(face, s, t)));
                const size_t index = (static_cast<size_t>(y) * size + x) * 3;
                data[index] = value.x;
                data[index + 1] = value.y;
                data[index + 2] = value.z;
            }
        }
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGB16F, size, size, 0, GL_RGB, GL_FLOAT, data.data());
    }

    for (int level = 1; level < cubeMips_; ++level) {
        const int next = size >> 1;
        if (next < 1) break;
        for (int face = 0; face < 6; ++face) {
            const std::vector<float>& source = faces[static_cast<size_t>(face)];
            std::vector<float> down(static_cast<size_t>(next) * next * 3);
            for (int y = 0; y < next; ++y) {
                for (int x = 0; x < next; ++x) {
                    Vec3 sum(0.0f, 0.0f, 0.0f);
                    for (int dy = 0; dy < 2; ++dy) {
                        for (int dx = 0; dx < 2; ++dx) {
                            const size_t index = (static_cast<size_t>(y * 2 + dy) * size + (x * 2 + dx)) * 3;
                            sum += Vec3(source[index], source[index + 1], source[index + 2]);
                        }
                    }
                    sum = sum * 0.25f;
                    const size_t index = (static_cast<size_t>(y) * next + x) * 3;
                    down[index] = sum.x;
                    down[index + 1] = sum.y;
                    down[index + 2] = sum.z;
                }
            }
            faces[static_cast<size_t>(face)] = down;
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, GL_RGB16F, next, next, 0, GL_RGB, GL_FLOAT, down.data());
        }
        size = next;
    }

    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
}

int Environment::BindCube(int unit) const {
    if (!valid_ || cubeTexture_ == 0) return 0;
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubeTexture_);
    return cubeMips_;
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
