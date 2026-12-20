#include "Water.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace nawah {

namespace {

// One plane, two triangles, in the XZ plane at y = 0. The scene sets where it
// sits; the surface itself has no opinion about height.
const float kPlane[] = {
    -0.5f, 0.0f, -0.5f,   0.5f, 0.0f, -0.5f,   0.5f, 0.0f, 0.5f,
    -0.5f, 0.0f, -0.5f,   0.5f, 0.0f,  0.5f,  -0.5f, 0.0f, 0.5f,
};

const char* kVertexShader = R"(#version 300 es
layout(location = 0) in vec3 aPosition;
uniform mat4 uViewProjection;
uniform mat4 uModel;
out vec3 vWorld;
void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    vWorld = world.xyz;
    gl_Position = uViewProjection * world;
}
)";

const char* kFragmentShader = R"(#version 300 es
precision highp float;
in vec3 vWorld;

uniform vec3 uCameraPos;
uniform vec3 uSunDirection;     // towards the sun
uniform vec3 uSunColor;
uniform vec3 uSkyColor;
uniform vec3 uShallowColor;
uniform vec3 uDeepColor;
uniform float uWaveStrength;
uniform float uTime;
uniform float uSpeed;
uniform float uNear;
uniform float uFar;

uniform sampler2D uRippleA;
uniform sampler2D uRippleB;
uniform sampler2D uSceneDepth;
uniform samplerCube uEnvCube;
uniform int uHasEnvCube;
uniform float uEnvMipCount;

out vec4 fragColor;

float LinearDepth(float depth) {
    float z = depth * 2.0 - 1.0;
    return (2.0 * uNear * uFar) / (uFar + uNear - z * (uFar - uNear));
}

void main() {
    // Two copies of the same tiling ripple map, scrolled at different speeds and
    // directions. Where one repeats, the other is somewhere else, so the pattern
    // never shows its tile.
    vec2 uvA = vWorld.xz * 0.055 + vec2(uTime * 0.013, uTime * 0.006) * uSpeed;
    vec2 uvB = vWorld.xz * 0.037 - vec2(uTime * 0.005, uTime * 0.011) * uSpeed;
    vec3 rippleA = texture(uRippleA, uvA).xyz * 2.0 - 1.0;
    vec3 rippleB = texture(uRippleB, uvB).xyz * 2.0 - 1.0;
    vec2 slope = (rippleA.xy + rippleB.xy) * 0.5 * uWaveStrength;
    vec3 normal = normalize(vec3(slope.x, 1.0, slope.y));

    vec3 viewDir = normalize(uCameraPos - vWorld);
    vec3 reflected = reflect(-viewDir, normal);
    reflected.y = abs(reflected.y);              // never look under the horizon

    // Schlick, with water's 2% reflectance at a head-on angle.
    float facing = max(dot(normal, viewDir), 0.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0);

    vec3 reflection = uSkyColor;
    if (uHasEnvCube == 1) {
        reflection = textureLod(uEnvCube, reflected, uEnvMipCount * 0.18).rgb;
    }

    // Depth: how far the ground is behind the surface, along the view ray. The
    // scene depth is a copy of the opaque pass; where nothing was drawn the
    // water is as deep as it gets.
    vec2 screenUv = gl_FragCoord.xy / vec2(textureSize(uSceneDepth, 0));
    float sceneDistance = LinearDepth(texture(uSceneDepth, screenUv).r);
    float surfaceDistance = LinearDepth(gl_FragCoord.z);
    float thickness = clamp(sceneDistance - surfaceDistance, 0.0, 60.0);
    if (texture(uSceneDepth, screenUv).r >= 0.9999) thickness = 60.0;
    vec3 body = mix(uShallowColor, uDeepColor, smoothstep(0.0, 14.0, thickness));

    // A tight sun glint on the ripple normals, not a broad highlight.
    vec3 halfVector = normalize(uSunDirection + viewDir);
    float specular = pow(max(dot(normal, halfVector), 0.0), 900.0) * 30.0;

    vec3 color = mix(body, reflection, fresnel) + uSunColor * specular * max(uSunDirection.y, 0.05);
    fragColor = vec4(color, clamp(0.52 + fresnel * 0.48, 0.0, 0.95));
}
)";

} // namespace

WaterSurface::~WaterSurface() { Shutdown(); }

bool WaterSurface::Init() {
    if (!shader_.Build(kVertexShader, kFragmentShader)) {
        std::fprintf(stderr, "water: shader build failed\n");
        return false;
    }
    if (!BuildPlane()) return false;
    if (!BuildRipples()) return false;
    return true;
}

bool WaterSurface::BuildPlane() {
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kPlane), kPlane, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, reinterpret_cast<void*>(0));
    glBindVertexArray(0);
    return true;
}

// The ripple map: a height field made of directional waves, turned into a normal
// map by finite differences. The wave numbers are whole numbers so the map tiles
// exactly; the directions come from a fixed table, not from a random source, so
// the same build always makes the same water.
bool WaterSurface::BuildRipples() {
    const int size = 256;
    std::vector<float> height(static_cast<size_t>(size) * size, 0.0f);

    struct Wave { float angle; int count; float amplitude; float phase; };
    static const Wave kWaves[] = {
        { 0.00f,  3, 1.00f, 0.0f },
        { 0.62f,  5, 0.62f, 1.7f },
        { 1.15f,  8, 0.38f, 3.1f },
        { 1.90f, 11, 0.26f, 0.6f },
        { 2.44f, 14, 0.18f, 2.2f },
        { 0.31f, 17, 0.14f, 4.4f },
        { 2.90f, 21, 0.10f, 1.1f },
        { 1.51f, 27, 0.08f, 5.3f },
        { 0.94f, 33, 0.06f, 2.9f },
        { 2.12f, 41, 0.045f, 0.2f },
    };
    const int waveCount = static_cast<int>(sizeof(kWaves) / sizeof(kWaves[0]));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            float h = 0.0f;
            for (int w = 0; w < waveCount; ++w) {
                const Wave& wave = kWaves[w];
                const float kx = std::cos(wave.angle) * static_cast<float>(wave.count);
                const float ky = std::sin(wave.angle) * static_cast<float>(wave.count);
                h += wave.amplitude * std::sin(6.2831853f * (kx * u + ky * v) + wave.phase);
            }
            height[static_cast<size_t>(y) * size + x] = h;
        }
    }

    std::vector<unsigned char> pixels(static_cast<size_t>(size) * size * 4);
    const float scale = 0.55f;   // how steep the ripples read as normals
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const int x0 = (x + size - 1) % size;
            const int x1 = (x + 1) % size;
            const int y0 = (y + size - 1) % size;
            const int y1 = (y + 1) % size;
            const float dx = height[static_cast<size_t>(y) * size + x1] - height[static_cast<size_t>(y) * size + x0];
            const float dy = height[static_cast<size_t>(y1) * size + x] - height[static_cast<size_t>(y0) * size + x];
            Vec3 normal = Normalize(Vec3(-dx * scale, 1.0f, -dy * scale));
            const size_t index = (static_cast<size_t>(y) * size + x) * 4;
            pixels[index + 0] = static_cast<unsigned char>((normal.x * 0.5f + 0.5f) * 255.0f);
            pixels[index + 1] = static_cast<unsigned char>((normal.y * 0.5f + 0.5f) * 255.0f);
            pixels[index + 2] = static_cast<unsigned char>((normal.z * 0.5f + 0.5f) * 255.0f);
            pixels[index + 3] = 255;
        }
    }

    glGenTextures(1, &normalTexture_);
    glBindTexture(GL_TEXTURE_2D, normalTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return true;
}

bool WaterSurface::CopySceneDepth(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    if (depthTexture_ == 0 || depthWidth_ != width || depthHeight_ != height) {
        if (depthTexture_ == 0) glGenTextures(1, &depthTexture_);
        glBindTexture(GL_TEXTURE_2D, depthTexture_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        depthWidth_ = width;
        depthHeight_ = height;
    }
    glBindTexture(GL_TEXTURE_2D, depthTexture_);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
    return true;
}

void WaterSurface::Draw(const Camera& camera, const Vec3& sunDirection, const Vec3& sunColor, const Vec3& skyHorizon,
                        const Environment& environment, float environmentIntensity, const Vec3& center, int width, int height) {
    if (!settings_.enabled) return;
    if (!CopySceneDepth(width, height)) return;

    shader_.Use();
    shader_.SetMat4("uViewProjection", camera.ViewProjection());
    Mat4 model = Mat4::Translation(Vec3(center.x, settings_.level, center.z)) *
                 Mat4::Scale(Vec3(settings_.size, 1.0f, settings_.size));
    shader_.SetMat4("uModel", model);
    shader_.SetVec3("uCameraPos", camera.Position());
    shader_.SetVec3("uSunDirection", sunDirection);
    shader_.SetVec3("uSunColor", sunColor * environmentIntensity);
    shader_.SetVec3("uSkyColor", skyHorizon);
    shader_.SetVec3("uShallowColor", settings_.shallowColor);
    shader_.SetVec3("uDeepColor", settings_.deepColor);
    shader_.SetFloat("uWaveStrength", settings_.waveStrength);
    shader_.SetFloat("uSpeed", settings_.speed);
    shader_.SetFloat("uTime", static_cast<float>(time_));
    shader_.SetFloat("uNear", camera.NearZ());
    shader_.SetFloat("uFar", camera.FarZ());

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, normalTexture_);
    shader_.SetInt("uRippleA", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, normalTexture_);
    shader_.SetInt("uRippleB", 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, depthTexture_);
    shader_.SetInt("uSceneDepth", 2);
    shader_.SetInt("uHasEnvCube", environment.Valid() ? 1 : 0);
    const int envMips = environment.Valid() ? environment.BindCube(3) : 0;
    shader_.SetInt("uEnvCube", 3);
    shader_.SetFloat("uEnvMipCount", envMips > 1 ? static_cast<float>(envMips - 1) : 1.0f);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
}

void WaterSurface::Shutdown() {
    if (vbo_ != 0) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (vao_ != 0) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (normalTexture_ != 0) { glDeleteTextures(1, &normalTexture_); normalTexture_ = 0; }
    if (depthTexture_ != 0) { glDeleteTextures(1, &depthTexture_); depthTexture_ = 0; }
}

} // namespace nawah
