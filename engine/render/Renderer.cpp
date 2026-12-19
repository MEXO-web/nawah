#include "Renderer.h"
#include <cstdio>

namespace nawah {

namespace {

// GLSL ES 3.00: the first version worth writing an engine on.
const char* kMeshVertexShader = R"(#version 300 es
in vec3 aPos;
in vec3 aNormal;
in vec2 aUv;

uniform mat4 uModel;
uniform mat4 uViewProjection;
uniform mat3 uNormalMatrix;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUv;

void main() {
    vec4 world = uModel * vec4(aPos, 1.0);
    vWorldPos = world.xyz;
    vNormal = uNormalMatrix * aNormal;
    vUv = aUv;
    gl_Position = uViewProjection * world;
}
)";

// Metallic-roughness shading with one directional light and a hemisphere
// ambient term. Not a full PBR pipeline yet: no shadows, no image-based
// lighting, no normal maps. What is here is the part that decides whether a city
// reads as solid, and it is all in one place so the next step can extend it.
const char* kMeshFragmentShader = R"(#version 300 es
precision highp float;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUv;

uniform vec3 uCameraPos;
uniform vec3 uLightDirection;    // surface -> light, normalised
uniform vec3 uLightColor;        // colour * intensity
uniform vec3 uSkyColor;
uniform vec3 uGroundColor;
uniform vec3 uFogColor;
uniform float uFogDensity;

uniform sampler2D uAlbedo;
uniform bool uHasAlbedo;
uniform vec4 uBaseColor;
uniform float uRoughness;
uniform float uMetallic;

out vec4 fragColor;

const float PI = 3.14159265;

float DistributionGGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-6);
}

float GeometrySchlick(float NdotX, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotX / (NdotX * (1.0 - k) + k);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// ACES, fitted. Without a tone curve the sun clips every roof to white.
vec3 ToneMap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec4 base = uBaseColor;
    if (uHasAlbedo) base *= texture(uAlbedo, vUv);
    if (base.a < 0.35) discard;

    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 L = normalize(uLightDirection);
    vec3 H = normalize(V + L);

    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 1e-4);
    float NdotH = max(dot(N, H), 0.0);

    float roughness = clamp(uRoughness, 0.04, 1.0);
    vec3 F0 = mix(vec3(0.04), base.rgb, uMetallic);

    float D = DistributionGGX(NdotH, roughness);
    float G = GeometrySchlick(NdotV, roughness) * GeometrySchlick(NdotL, roughness);
    vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    vec3 diffuse = (vec3(1.0) - F) * (1.0 - uMetallic) * base.rgb / PI;

    vec3 direct = (diffuse + specular) * uLightColor * NdotL;

    // Hemisphere ambient: sky above, bounce off the street below. It is a
    // stand-in for image-based lighting until the real one lands.
    float upness = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 ambient = base.rgb * mix(uGroundColor, uSkyColor, upness) * 0.40;

    vec3 color = direct + ambient;

    // Distance haze. It also hides the far clip plane, which matters in a city
    // four kilometres across.
    float distance = length(uCameraPos - vWorldPos);
    float fog = 1.0 - exp(-distance * uFogDensity);
    color = mix(color, uFogColor, clamp(fog, 0.0, 1.0));

    color = pow(ToneMap(color), vec3(1.0 / 2.2));
    fragColor = vec4(color, 1.0);
}
)";

const char* kSkyVertexShader = R"(#version 300 es
out vec2 vNdc;
void main() {
    // One triangle that covers the screen; no vertex buffer needed.
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vNdc = p * 2.0 - 1.0;
    gl_Position = vec4(vNdc, 1.0, 1.0);
}
)";

const char* kSkyFragmentShader = R"(#version 300 es
precision highp float;

in vec2 vNdc;

uniform mat4 uInverseViewProjection;
uniform vec3 uCameraPos;
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform vec3 uGround;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;

out vec4 fragColor;

vec3 ToneMap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec4 near = uInverseViewProjection * vec4(vNdc, -1.0, 1.0);
    vec4 far = uInverseViewProjection * vec4(vNdc, 1.0, 1.0);
    vec3 direction = normalize(far.xyz / far.w - near.xyz / near.w);

    float height = direction.y;
    vec3 sky = mix(uHorizon, uZenith, clamp(pow(max(height, 0.0), 0.55), 0.0, 1.0));
    sky = mix(sky, uGround, clamp(-height * 2.5, 0.0, 1.0));

    // A sun disc plus a wide glow, so the light direction is readable.
    float sun = pow(max(dot(direction, uSunDirection), 0.0), 800.0);
    float glow = pow(max(dot(direction, uSunDirection), 0.0), 12.0);
    sky += uSunColor * (sun * 4.0 + glow * 0.35);

    fragColor = vec4(pow(ToneMap(sky), vec3(1.0 / 2.2)), 1.0);
}
)";

} // namespace

Renderer::~Renderer() { Shutdown(); }

bool Renderer::Init() {
    if (!meshShader_.Build(kMeshVertexShader, kMeshFragmentShader)) {
        std::fprintf(stderr, "renderer: mesh shader build failed\n");
        return false;
    }
    if (!skyShader_.Build(kSkyVertexShader, kSkyFragmentShader)) {
        std::fprintf(stderr, "renderer: sky shader build failed\n");
        return false;
    }

    // The sky draws from gl_VertexID alone; GL ES 3 still wants a bound array
    // object for the draw call to be legal.
    glGenVertexArrays(1, &emptyVao_);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    ready_ = true;
    return true;
}

void Renderer::Shutdown() {
    if (!ready_) return;
    if (emptyVao_ != 0) { glDeleteVertexArrays(1, &emptyVao_); emptyVao_ = 0; }
    meshShader_.Destroy();
    skyShader_.Destroy();
    ready_ = false;
}

void Renderer::BeginFrame(int width, int height) {
    glViewport(0, 0, width, height);
    glClearColor(0.05f, 0.06f, 0.08f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    stats_.drawCalls = 0;
    stats_.triangles = 0;
}

void Renderer::DrawSky(const Camera& camera, const Sky& sky, const DirectionalLight& light) {
    glDepthMask(GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    skyShader_.Use();
    const Mat4 inverseViewProjection = Inverse(camera.ViewProjection());
    skyShader_.SetMat4("uInverseViewProjection", inverseViewProjection);
    skyShader_.SetVec3("uCameraPos", camera.Position());
    skyShader_.SetVec3("uZenith", sky.zenith);
    skyShader_.SetVec3("uHorizon", sky.horizon);
    skyShader_.SetVec3("uGround", sky.ground);
    skyShader_.SetVec3("uSunDirection", Normalize(-light.direction));
    skyShader_.SetVec3("uSunColor", light.color * (light.intensity * 0.25f));

    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
}

void Renderer::DrawModel(const Model& model, const Camera& camera, const DirectionalLight& light, const Sky& sky) {
    if (model.DrawCalls().empty()) return;

    meshShader_.Use();
    const Mat4 viewProjection = camera.ViewProjection();
    meshShader_.SetMat4("uViewProjection", viewProjection);
    meshShader_.SetVec3("uCameraPos", camera.Position());
    meshShader_.SetVec3("uLightDirection", Normalize(-light.direction));
    meshShader_.SetVec3("uLightColor", light.color * light.intensity);
    meshShader_.SetVec3("uSkyColor", sky.zenith);
    meshShader_.SetVec3("uGroundColor", sky.ground);
    meshShader_.SetVec3("uFogColor", sky.horizon);
    meshShader_.SetFloat("uFogDensity", sky.fogDensity);
    meshShader_.SetInt("uAlbedo", 0);

    for (const DrawCall& call : model.DrawCalls()) {
        const Material* material = (call.material >= 0 && static_cast<size_t>(call.material) < model.Materials().size())
                                 ? &model.Materials()[static_cast<size_t>(call.material)] : nullptr;

        Vec4 baseColor(1.0f, 1.0f, 1.0f, 1.0f);
        float roughness = 0.85f;
        float metallic = 0.0f;
        int textureIndex = -1;
        bool doubleSided = false;
        if (material != nullptr) {
            baseColor = material->baseColorFactor;
            roughness = material->roughnessFactor;
            metallic = material->metallicFactor;
            textureIndex = material->baseColorTexture;
            doubleSided = material->doubleSided;
        }

        const bool hasTexture = textureIndex >= 0 && static_cast<size_t>(textureIndex) < model.Textures().size() &&
                                model.Textures()[static_cast<size_t>(textureIndex)].Valid();
        if (hasTexture) model.Textures()[static_cast<size_t>(textureIndex)].Bind(0);

        meshShader_.SetVec4("uBaseColor", baseColor);
        meshShader_.SetFloat("uRoughness", roughness);
        meshShader_.SetFloat("uMetallic", metallic);
        meshShader_.SetInt("uHasAlbedo", hasTexture ? 1 : 0);
        meshShader_.SetMat4("uModel", call.world);
        meshShader_.SetMat3("uNormalMatrix", Mat3::FromMat4Normal(call.world));

        if (doubleSided) glDisable(GL_CULL_FACE);
        const Mesh& mesh = model.MeshAt(call.mesh);
        mesh.Draw();
        if (doubleSided) glEnable(GL_CULL_FACE);

        stats_.drawCalls += 1;
        stats_.triangles += static_cast<int>(mesh.Count() / 3);
    }
}

void Renderer::EndFrame() {
    glUseProgram(0);
}

} // namespace nawah
