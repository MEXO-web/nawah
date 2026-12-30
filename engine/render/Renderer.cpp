#include "Renderer.h"
#include "Quality.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

// A knob for the things that cost memory, so the cost of each one can be
// measured instead of argued about. Every one of these is a build-time default
// in production; the environment only exists so a number can be attributed.
// The same knob, for the settings that are not whole numbers: an exposure or a
// bloom strength is meaningless rounded to an int.
static float EnvFloat(const char* name, float fallback, float low, float high) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return fallback;
    const float parsed = static_cast<float>(std::atof(value));
    if (!(parsed >= low && parsed <= high)) return fallback;
    return parsed;
}

static int EnvInt(const char* name, int fallback, int low, int high) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return fallback;
    const int parsed = std::atoi(value);
    if (parsed < low || parsed > high) return fallback;
    return parsed;
}

namespace nawah {

// One copy, defined here because this file is always compiled into the engine.
QualitySettings g_quality;

namespace {

// GLSL ES 3.00: the first version worth writing an engine on.
const char* kMeshVertexShader = R"(#version 300 es
in vec3 aPos;
in vec3 aNormal;
in vec2 aUv;
in vec2 aUv1;

uniform mat4 uModel;
uniform mat4 uViewProjection;
uniform mat3 uNormalMatrix;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUv;
out vec2 vUv1;

void main() {
    vec4 world = uModel * vec4(aPos, 1.0);
    vWorldPos = world.xyz;
    vNormal = uNormalMatrix * aNormal;
    vUv = aUv;
    vUv1 = aUv1;
    gl_Position = uViewProjection * world;
}
)";

// Metallic-roughness shading with one directional light, a hemisphere ambient
// term and a shadow map. Not a full PBR pipeline yet: no image-based lighting
// and no normal maps. What is here decides whether a city reads as solid, and it
// is all in one place so the next step can extend it.
const char* kMeshFragmentShader = R"(#version 300 es
precision highp float;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUv;
in vec2 vUv1;

uniform vec3 uCameraPos;
uniform vec3 uLightDirection;    // surface -> light, normalised
uniform vec3 uLightColor;        // colour * intensity
uniform vec3 uSkyColor;
uniform vec3 uGroundColor;
uniform vec3 uNodeTint;    // the piece's own colour, or 1,1,1 when it has none
uniform float uNodeAlpha;  // 1 unless the piece is marked
// 1 when the colour above is the colour the person chose: it replaces the
// model's own albedo instead of tinting it. A field called colour that gives
// back a different colour is a lie, and a red car that stays red when you type
// grey is exactly that.
uniform int uNodeReplace;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uSkyAmbient;   // the sky's share of the light on a surface out of the sun

uniform sampler2D uAlbedo;
uniform bool uHasAlbedo;
uniform bool uUnlit;
uniform sampler2D uNormalMap;
uniform bool uHasNormalMap;
uniform float uNormalScale;
uniform sampler2D uMetalRough;
uniform bool uHasMetalRough;
uniform int uAlphaMode;
uniform float uAlphaCutoff;
uniform sampler2D uOcclusion;
uniform bool uHasOcclusion;
uniform float uOcclusionStrength;
uniform bool uUseUv1;
uniform vec4 uBaseColor;
uniform float uRoughness;
uniform float uMetallic;

// Surface detail: a photographed map repeats at whatever size it was authored
// at, and that repeat is what the eye catches. When a material is named in the
// scene, its albedo, normal and roughness maps are sampled twice, at different
// scales with the second rotated, and the result is tinted and given a
// roughness floor so a photographed road stops reading as a bright tiled image.
uniform int uDetailOn;
uniform float uDetailScaleA;
uniform float uDetailScaleB;
uniform float uDetailRotation;
uniform vec3 uDetailTint;
uniform float uDetailRoughnessFloor;

// Wear on a road surface, all of it procedural and all of it cheap: a slow
// tonal variation along the road, darker repair patches, and the two smoother
// bands per lane where the wheels actually run. Real asphalt is patchy from age
// and repairs, and the wheel tracks are what makes it look used.
uniform float uWearToneScale;      // metres per noise cell for the tonal variation
uniform float uWearToneAmount;     // how far the tone is allowed to fall
uniform float uWearPatchAmount;    // strength of the repair patches
uniform float uWearTrackOffset;    // metres from the centre line to a lane
uniform float uWearTrackWidth;     // metres across each track

float WearHash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float WearNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = WearHash(i);
    float b = WearHash(i + vec2(1.0, 0.0));
    float c = WearHash(i + vec2(0.0, 1.0));
    float d = WearHash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

uniform vec3 uEnvSh[9];
uniform bool uHasEnvironment;
uniform float uEnvIntensity;
uniform float uSpecularScale;
uniform sampler2D uAoMap;
uniform vec2 uFrameSize;
uniform float uAoStrength;
uniform int uHasAo;

uniform samplerCube uEnvCube;
uniform bool uHasEnvCube;
uniform float uEnvMipCount;
// The street itself, captured once from shopfront height. A pane in daylight
// reflects the street it stands in, not the sky above it, and the HDRI only
// ever had the sky to give it.
uniform samplerCube uProbeCube;
uniform bool uHasProbe;

// 1 when the frame is drawn into the scene target and finished by the post
// chain. The surface then writes the linear value it lit, and the tone curve
// and the gamma happen once, on the whole frame, instead of per pixel here.
uniform bool uLinearOut;

uniform sampler2D uShadowMap;
uniform mat4 uLightViewProjection;
uniform float uShadowTexelWorld;
uniform bool uShadowsOn;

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

vec3 ToneMap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

// Three by three taps. A city is full of long straight edges, and one tap makes
// them stair-step badly.
float ShadowFactor(vec3 worldPos, vec3 N) {
    // Move the lookup off the surface along the normal by a texel and a half:
    // that removes acne without a depth bias large enough to detach the shadow
    // from the wall that casts it.
    vec3 offsetPos = worldPos + N * uShadowTexelWorld * 1.5;
    vec4 lightSpace = uLightViewProjection * vec4(offsetPos, 1.0);
    vec3 proj = lightSpace.xyz / lightSpace.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z >= 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) return 1.0;

    vec2 texel = 1.0 / vec2(textureSize(uShadowMap, 0));
    // Slope-scaled bias. A flat bias big enough to clear acne on a surface the
    // sun rakes across has to be several hundred millimetres of depth, which
    // detaches every contact shadow in the scene. Scaling the bias by the slope
    // of the surface against the light leaves a wall square to the sun on a
    // hair of bias and only spends depth where the shadow map is ambiguous.
    float nDotL = max(dot(N, uLightDirection), 0.0);
    float slope = sqrt(max(1.0 - nDotL * nDotL, 0.0)) / max(nDotL, 0.15);
    float bias = 0.0004 + 0.0022 * slope;
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float depth = texture(uShadowMap, proj.xy + vec2(float(x), float(y)) * texel).r;
            lit += (proj.z - bias > depth) ? 0.0 : 1.0;
        }
    }
    return lit / 9.0;
}

// Diffuse irradiance from the environment's nine coefficients. The constants
// fold in the cosine-lobe convolution, so this is E(N) and the diffuse term is
// albedo * E / PI.
vec3 IrradianceSH(vec3 n) {
    return uEnvSh[0] * 0.886227
         + uEnvSh[1] * (1.023328 * n.y)
         + uEnvSh[2] * (1.023328 * n.z)
         + uEnvSh[3] * (1.023328 * n.x)
         + uEnvSh[4] * (0.858086 * n.x * n.y)
         + uEnvSh[5] * (0.858086 * n.y * n.z)
         + uEnvSh[6] * (0.247708 * (3.0 * n.z * n.z - 1.0))
         + uEnvSh[7] * (0.858086 * n.x * n.z)
         + uEnvSh[8] * (0.429043 * (n.x * n.x - n.y * n.y));
}

void main() {
    vec4 base = uBaseColor;
    vec2 detailUv = vUv;
    if (uDetailOn == 1) {
        // Two samples of the same map at different scales, the second rotated,
        // so the eye stops finding the repeat. The scales are set per draw from
        // the model's own uv density and the scene's repeat distance in metres.
        float c = cos(uDetailRotation);
        float s = sin(uDetailRotation);
        vec2 uvA = vUv * uDetailScaleA;
        vec2 uvB = mat2(c, -s, s, c) * (vUv * uDetailScaleB);
        if (uHasAlbedo) {
            vec3 a = texture(uAlbedo, uvA).rgb;
            vec3 b = texture(uAlbedo, uvB).rgb;
            base = vec4(mix(a, b, 0.5) * uDetailTint, 1.0) * uBaseColor;
        }
        // Wear, in world space so it does not travel with the texture repeat.
        vec2 ground = vWorldPos.xz;
        float tone = WearNoise(ground / uWearToneScale) * 0.65 + WearNoise(ground / (uWearToneScale * 0.37)) * 0.35;
        base.rgb *= mix(1.0 - uWearToneAmount, 1.0, tone);

        float patchNoise = WearNoise(ground / 6.5 + 11.3) * 0.6 + WearNoise(ground / 2.3 + 3.7) * 0.4;
        float repair = smoothstep(0.60, 0.68, patchNoise);
        base.rgb *= mix(1.0, 0.66, repair * uWearPatchAmount);

        float x = ground.x;
        float track = max(max(1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(x - (uWearTrackOffset - 0.8))),
                              1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(x - (uWearTrackOffset + 0.8)))),
                          max(1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(x + (uWearTrackOffset - 0.8))),
                              1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(x + (uWearTrackOffset + 0.8)))));
        base.rgb *= mix(1.0, 0.60, track);
        detailUv = uvA;
    } else if (uHasAlbedo) {
        base *= texture(uAlbedo, vUv);
    }

    // MASK is a hard cutout: leaf cards are either there or they are not, and a
    // discarded fragment writes no depth, so foliage sorts itself. BLEND mixes
    // in the main pass with depth writes off. OPAQUE ignores alpha.
    // The colour the person chose replaces the albedo here, after the texture,
    // the detail pass and the wear have all had their say. Putting it earlier
    // let the detail path overwrite it, which is why a grey car came back red.
    if (uNodeReplace == 1) base = vec4(uNodeTint, base.a);

    if (uAlphaMode == 1) {
        if (base.a < uAlphaCutoff) discard;
        base.a = 1.0;
    }

    // A scan that declares KHR_materials_unlit carries its lighting in the
    // photograph. Drawing it lit would darken it twice and flatten it, so it
    // goes straight out, with only the distance haze applied so it still sits
    // in the street's air.
    if (uUnlit) {
        float unlitDistance = length(uCameraPos - vWorldPos);
        float unlitFog = 1.0 - exp(-unlitDistance * uFogDensity);
        vec3 photographed = mix(base.rgb, uFogColor, clamp(unlitFog, 0.0, 1.0));
        fragColor = vec4(pow(photographed, vec3(1.0 / 2.2)), 1.0);
        return;
    }

    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;

    // Tangent-space normal map, with the tangent frame rebuilt from screen-space
    // derivatives. That costs a few instructions per pixel and saves the whole
    // library from needing TANGENT exported, which most of it does not have.
    if (uHasNormalMap) {
        vec3 dp1 = dFdx(vWorldPos);
        vec3 dp2 = dFdy(vWorldPos);
        vec2 duv1 = dFdx(vUv);
        vec2 duv2 = dFdy(vUv);
        vec3 dp2perp = cross(dp2, N);
        vec3 dp1perp = cross(N, dp1);
        vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
        vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
        float invMax = inversesqrt(max(max(dot(T, T), dot(B, B)), 1e-8));
        T *= invMax;
        B *= invMax;
        vec3 sampled = texture(uNormalMap, uDetailOn == 1 ? detailUv : vUv).xyz * 2.0 - 1.0;
        sampled.xy *= uNormalScale;
        vec3 bent = T * sampled.x + B * sampled.y + N * sampled.z;
        if (length(bent) > 1e-4) N = normalize(bent);
    }
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 L = normalize(uLightDirection);
    vec3 H = normalize(V + L);

    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 1e-4);
    float NdotH = max(dot(N, H), 0.0);

    float roughness = uRoughness;
    float metallic = uMetallic;
    if (uHasMetalRough) {
        // glTF packs both into one map: green is roughness, blue is metalness,
        // and the material's factors multiply them so a factor-only material is
        // unchanged.
        vec4 mr = texture(uMetalRough, uDetailOn == 1 ? detailUv : vUv);   // 'packed' is a GLSL reserved word
        roughness *= mr.g;
        metallic *= mr.b;
    }
    if (uDetailOn == 1) {
        roughness = max(roughness, uDetailRoughnessFloor);
        // The wheel tracks are polished by traffic, so they are smoother as well
        // as darker, which is what makes them read as tracks and not as stripes.
        float trackBand = max(max(1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(vWorldPos.x - (uWearTrackOffset - 0.8))),
                                  1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(vWorldPos.x - (uWearTrackOffset + 0.8)))),
                              max(1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(vWorldPos.x + (uWearTrackOffset - 0.8))),
                                  1.0 - smoothstep(uWearTrackWidth * 0.5, uWearTrackWidth * 0.5 + 0.22, abs(vWorldPos.x + (uWearTrackOffset + 0.8)))));
        roughness *= mix(1.0, 0.90, trackBand);
    }
    roughness = clamp(roughness, 0.04, 1.0);
    metallic = clamp(metallic, 0.0, 1.0);
    vec3 F0 = mix(vec3(0.04), base.rgb, metallic);

    float D = DistributionGGX(NdotH, roughness);
    float G = GeometrySchlick(NdotV, roughness) * GeometrySchlick(NdotL, roughness);
    vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    vec3 diffuse = (vec3(1.0) - F) * (1.0 - metallic) * base.rgb / PI;

    float shadow = uShadowsOn ? ShadowFactor(vWorldPos, N) : 1.0;
    vec3 direct = (diffuse + specular) * uLightColor * NdotL * shadow;

    // Ambient. With an HDRI this is image-based diffuse light: the same
    // coefficients everywhere, so a wall facing the bright part of the sky is
    // lit differently from one facing away. Without one, a hemisphere.
    // Shadowed ground still gets it, which keeps shadows blue rather than black.
    vec3 ambient;
    if (uHasEnvironment) {
        // A face turned away from the bright part of the sky reconstructs a
        // negative irradiance from nine coefficients, and clamping that takes
        // it to zero - so a wall out of the sun came out black, which does not
        // happen outdoors. Every surface facing out sees some of the sky, so
        // the ambient has a floor at a fraction of the environment's own
        // average: a face in shade keeps its own colour and loses contrast,
        // instead of losing its colour entirely.
        vec3 shIrradiance = max(IrradianceSH(N), vec3(0.0));
        vec3 shAverage = max(uEnvSh[0], vec3(0.0)) * 0.886227;
        ambient = base.rgb * max(shIrradiance, shAverage * 0.22) / PI * uEnvIntensity;
    } else {
        float upness = clamp(N.y * 0.5 + 0.5, 0.0, 1.0);
        ambient = base.rgb * mix(uGroundColor, uSkyColor, upness) * uSkyAmbient;
    }

    // Specular image-based lighting: the reflection direction samples the
    // prefiltered cube, and the mip is chosen by roughness, so a mirror takes
    // level 0 and a rough surface takes a blurred level. Karis' analytic fit
    // stands in for the split-sum BRDF lookup table.
    if (uHasEnvCube || uHasProbe) {
        vec3 R = reflect(-V, N);
        float lod = clamp(roughness, 0.0, 1.0) * uEnvMipCount;
        // The probe wins wherever it exists: it holds the street, and the HDRI
        // holds the sky. Diffuse stays on the HDRI's spherical harmonics, so
        // only the mirror changes.
        vec3 prefiltered = uHasProbe ? textureLod(uProbeCube, R, lod).rgb
                                     : textureLod(uEnvCube, R, lod).rgb;
        vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
        vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
        vec4 rr = roughness * c0 + c1;
        float a004 = min(rr.x * rr.x, exp2(-9.28 * NdotV)) * rr.x + rr.y;
        vec2 ab = vec2(-1.04, 1.04) * a004 + rr.zw;
        ambient += prefiltered * (F0 * ab.x + ab.y) * uEnvIntensity * uSpecularScale;
    }

    // Ambient occlusion darkens only the ambient light: the sun already knows
    // what it can see, and darkening direct light too would double-count.
    if (uHasOcclusion) {
        float ao = texture(uOcclusion, uUseUv1 ? vUv1 : vUv).r;
        ambient *= mix(1.0, ao, uOcclusionStrength);
    }

    // Ambient occlusion: what the sky cannot see, the sky does not light. It is
    // applied to the ambient term alone and never to `direct`, because the sun
    // already knows what it can reach through the shadow map, and darkening
    // both would double-count. The unlit materials returned long before this
    // line, so a shop interior keeps its own light.
    if (uHasAo == 1) {
        float occlusion = texture(uAoMap, gl_FragCoord.xy / uFrameSize).r;
        ambient *= mix(1.0, occlusion, uAoStrength);
    }

    vec3 color = direct + ambient;

    // Distance haze. It also hides the far clip plane, which matters in a city
    // four kilometres across.
    float distance = length(uCameraPos - vWorldPos);
    float fog = 1.0 - exp(-distance * uFogDensity);
    color = mix(color, uFogColor, clamp(fog, 0.0, 1.0));

    if (uLinearOut) {
        fragColor = vec4(color * uNodeTint, base.a * uNodeAlpha);
        return;
    }
    color = pow(ToneMap(color), vec3(1.0 / 2.2));
    // The material's alpha has to reach the blend. It did not: this was a
    // hard 1.0, so every BLEND material was drawn fully opaque and a glass pane
    // was a mirror with the room behind it invisible - and changing the alpha in
    // the model changed nothing, which is exactly what two identical frames
    // said.
    // A chosen colour has already replaced the albedo above; multiplying by it
    // again here would darken every piece that was given one.
    fragColor = vec4(color * (uNodeReplace == 1 ? vec3(1.0) : uNodeTint), base.a * uNodeAlpha);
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
uniform samplerCube uSkyEnv;
uniform bool uHasSkyEnv;
uniform float uSkyEnvStrength;
uniform bool uLinearOut;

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

    // With an HDRI loaded, the photographed sky is the visible sky: it has
    // cloud, a horizon and a real gradient, which a two-colour ramp cannot give.
    // Haze: the last few degrees above the horizon wash toward the fog colour,
    // so distance and sky meet without a seam.
    float haze = exp(-max(height, 0.0) * 9.0);
    sky = mix(sky, uHorizon * 1.10, haze * 0.55);

    if (uHasSkyEnv && uSkyEnvStrength > 0.0) {
        vec3 photo = texture(uSkyEnv, direction).rgb;
        sky = photo;
    }

    // A tight disc with a small glow. The glow used to fall off as the twelfth
    // power of the angle to the sun, which is wide enough to wash the whole
    // upper sky toward white: the gradient survived only in the corners of the
    // frame and the sun was a smear rather than a disc. The sun sits behind the
    // buildings on the right in this scene, so what is left is the glow that
    // reaches past the roof line, and the sky keeps its colour beside it.
    float sun = pow(max(dot(direction, uSunDirection), 0.0), 2400.0);
    float glow = pow(max(dot(direction, uSunDirection), 0.0), 120.0);
    sky += uSunColor * (sun * 8.0 + glow * 0.10);

    if (uLinearOut) {
        fragColor = vec4(sky, 1.0);
        return;
    }
    fragColor = vec4(pow(ToneMap(sky), vec3(1.0 / 2.2)), 1.0);
}
)";

// Depth only. Normals, colours and materials do not matter in the sun's pass,
// only where the geometry is.
const char* kShadowVertexShader = R"(#version 300 es
in vec3 aPos;
in vec2 aUv;
uniform mat4 uModel;
uniform mat4 uLightViewProjection;
out vec2 vUv;
void main() {
    vUv = aUv;
    gl_Position = uLightViewProjection * uModel * vec4(aPos, 1.0);
}
)";

// Depth into colour, packed into four bytes.
//
// glReadPixels of GL_DEPTH_COMPONENT from a framebuffer object is not
// dependable across GL ES drivers - on this one it came back as zeros, which
// reads as "every pixel is one centimetre from the eye" and quietly produced an
// occlusion map of pure white. Packing the distance into the colour buffer is
// portable, and it hands back metres from the eye, which is what the occlusion
// test wants anyway: the depth buffer is non-linear and comparing in its units
// needs a bias that changes with distance.
const char* kDepthVertexShader = R"(#version 300 es
in vec3 aPos;
uniform mat4 uModel;
uniform mat4 uViewProjection;
out float vDepth;
void main() {
    vec4 clip = uViewProjection * uModel * vec4(aPos, 1.0);
    gl_Position = clip;
    vDepth = clip.w;
}
)";

const char* kDepthFragmentShader = R"(#version 300 es
precision highp float;
in float vDepth;
out vec4 fragColor;
uniform float uDepthRange;
void main() {
    float d = clamp(vDepth / uDepthRange, 0.0, 1.0);
    vec4 enc = fract(vec4(1.0, 255.0, 65025.0, 16581375.0) * d);
    enc -= enc.yzww * vec4(1.0 / 255.0, 1.0 / 255.0, 1.0 / 255.0, 0.0);
    fragColor = enc;
}
)";

const char* kShadowFragmentShader = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uAlbedo;
uniform bool uHasAlbedo;
uniform bool uUnlit;
uniform int uAlphaMode;
uniform float uAlphaCutoff;
void main() {
    // A leaf card has to punch its holes into the shadow map too, or a tree
    // casts a solid blob instead of dappled shade.
    if (uAlphaMode == 1 && uHasAlbedo) {
        if (texture(uAlbedo, vUv).a < uAlphaCutoff) discard;
    }
}
)";


// ---------------------------------------------------------------------------
// The frame as a whole: the scene is drawn into a half-float target, the
// highlights are pulled out and blurred, and one composite puts the picture on
// the platform's framebuffer through a filmic curve. Everything the surface
// shaders used to do per pixel - the tone curve and the gamma - happens here
// once, which is also what makes a bloom possible at all: there is no
// highlight to bloom until the frame is allowed to hold one.
// ---------------------------------------------------------------------------

const char* kPostVertexShader = R"(#version 300 es
out vec2 vUv;
void main() {
    // One triangle that covers the screen; the uv runs 0..2 so the edge of the
    // triangle sits outside the frame and no seam shows along the diagonal.
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 1.0, 1.0);
}
)";

const char* kBrightFragmentShader = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uScene;
uniform float uThreshold;
uniform float uKnee;
out vec4 fragColor;
void main() {
    vec3 c = texture(uScene, vUv).rgb;
    float brightness = max(c.r, max(c.g, c.b));
    // A hard cut makes the edge of a highlight pop as the camera moves. The
    // knee ramps the contribution in over a short range instead, so a bright
    // wall does not switch its glow on and off.
    float soft = clamp(brightness - uThreshold + uKnee, 0.0, 2.0 * uKnee);
    soft = soft * soft / (4.0 * uKnee + 1e-4);
    float contribution = max(soft, brightness - uThreshold) / max(brightness, 1e-4);
    fragColor = vec4(c * contribution, 1.0);
}
)";

const char* kBlurFragmentShader = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uSource;
uniform vec2 uDirection;
out vec4 fragColor;
void main() {
    // Nine taps. At quarter resolution the blur is already wide enough that a
    // wider kernel would cost fill and buy nothing visible.
    float w0 = 0.227027;
    float w1 = 0.1945946;
    float w2 = 0.1216216;
    float w3 = 0.054054;
    float w4 = 0.016216;
    vec3 sum = texture(uSource, vUv).rgb * w0;
    sum += texture(uSource, vUv + uDirection).rgb * w1;
    sum += texture(uSource, vUv - uDirection).rgb * w1;
    sum += texture(uSource, vUv + uDirection * 2.0).rgb * w2;
    sum += texture(uSource, vUv - uDirection * 2.0).rgb * w2;
    sum += texture(uSource, vUv + uDirection * 3.0).rgb * w3;
    sum += texture(uSource, vUv - uDirection * 3.0).rgb * w3;
    sum += texture(uSource, vUv + uDirection * 4.0).rgb * w4;
    sum += texture(uSource, vUv - uDirection * 4.0).rgb * w4;
    fragColor = vec4(sum, 1.0);
}
)";

const char* kPostFragmentShader = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform vec2 uInvResolution;
uniform float uExposure;
uniform float uBloomStrength;
uniform float uVignette;
uniform float uSaturation;
uniform float uContrast;
uniform float uGamma;
uniform int uFxaa;
uniform int uGrade;
uniform vec3 uGradeLift;
uniform vec3 uGradeGain;
out vec4 fragColor;

float Luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// ACES, the Narkowicz fit. The curve bends a highlight towards white instead of
// clipping it flat, which is the difference between a sun and a white square.
vec3 AcesToneMap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec3 color = texture(uScene, vUv).rgb;

    // Edge-aware blend: where a neighbour differs sharply in luma, the centre
    // is pulled part of the way towards the average of its four neighbours.
    // A city is full of long straight edges, and this is the cheap fix for the
    // stair-step along them without a second full-resolution pass.
    if (uFxaa == 1) {
        vec3 north = texture(uScene, vUv + vec2(0.0, uInvResolution.y)).rgb;
        vec3 south = texture(uScene, vUv - vec2(0.0, uInvResolution.y)).rgb;
        vec3 east  = texture(uScene, vUv + vec2(uInvResolution.x, 0.0)).rgb;
        vec3 west  = texture(uScene, vUv - vec2(uInvResolution.x, 0.0)).rgb;
        float center = Luma(color);
        float lo = min(center, min(min(Luma(north), Luma(south)), min(Luma(east), Luma(west))));
        float hi = max(center, max(max(Luma(north), Luma(south)), max(Luma(east), Luma(west))));
        float edge = (hi - lo) / max(hi, 0.05);
        float blend = clamp((edge - 0.12) * 2.5, 0.0, 0.35);
        color = mix(color, (north + south + east + west) * 0.25, blend);
    }

    color += texture(uBloom, vUv).rgb * uBloomStrength;
    color *= uExposure;
    color = AcesToneMap(color);

    if (uGrade == 1) {
        // Lift and gain, then saturation and contrast: what a LUT does first,
        // and it is four multiplies. Cool in the shadows, warm in the
        // highlights, which is the look the reference frames have.
        color = color * uGradeGain + uGradeLift * (1.0 - color);
        float l = Luma(color);
        color = mix(vec3(l), color, uSaturation);
        color = clamp((color - 0.5) * uContrast + 0.5, 0.0, 1.0);
    }

    color = pow(max(color, vec3(0.0)), vec3(1.0 / uGamma));

    // Vignette on the squared distance from the centre, so the corners fall
    // away without a ring where the falloff starts.
    vec2 d = vUv - 0.5;
    color *= clamp(1.0 - uVignette * dot(d, d) * 1.6, 0.0, 1.0);

    fragColor = vec4(color, 1.0);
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
    if (!depthShader_.Build(kDepthVertexShader, kDepthFragmentShader)) {
        std::fprintf(stderr, "renderer: depth shader build failed\n");
        return false;
    }
    if (!shadowShader_.Build(kShadowVertexShader, kShadowFragmentShader)) {
        std::fprintf(stderr, "renderer: shadow shader build failed\n");
        return false;
    }
    if (!InitShadowMap(EnvInt("NAWAH_SHADOW", g_quality.shadowSize, 256, 8192))) {
        std::fprintf(stderr, "renderer: shadow map could not be created\n");
        return false;
    }

    // The post chain is optional: a device that cannot render to a half-float
    // target, or a build that turns it off, keeps drawing straight to the
    // framebuffer exactly as before.
    InitPost();

    // The sky draws from gl_VertexID alone; GL ES 3 still wants a bound array
    // object for the draw call to be legal.
    glGenVertexArrays(1, &emptyVao_);
    if (!water_.Init()) std::fprintf(stderr, "renderer: water surface could not be created\n");

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    ready_ = true;
    return true;
}

bool Renderer::InitShadowMap(int size) {
    shadowSize_ = size;

    // Whatever the platform has bound is where the frame goes; this function
    // must not leave it pointing somewhere else.
    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);

    glGenTextures(1, &shadowTexture_);
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenFramebuffers(1, &shadowFramebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTexture_, 0);
    // A depth-only target still has to say so, or the driver waits for a colour
    // attachment that will never come.
    GLenum drawBuffers[] = { GL_NONE };
    glDrawBuffers(1, drawBuffers);

    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    glBindTexture(GL_TEXTURE_2D, 0);
    return complete;
}

void Renderer::Shutdown() {
    shadowValid_ = false;
    if (!ready_) return;
    if (emptyVao_ != 0) { glDeleteVertexArrays(1, &emptyVao_); emptyVao_ = 0; }
    if (shadowFramebuffer_ != 0) { glDeleteFramebuffers(1, &shadowFramebuffer_); shadowFramebuffer_ = 0; }
    if (shadowTexture_ != 0) { glDeleteTextures(1, &shadowTexture_); shadowTexture_ = 0; }
    // The occlusion buffer and the reflection probe own GL objects too, and they
    // were the two that Shutdown forgot.
    if (aoFramebuffer_ != 0) { glDeleteFramebuffers(1, &aoFramebuffer_); aoFramebuffer_ = 0; }
    if (aoTexture_ != 0) { glDeleteTextures(1, &aoTexture_); aoTexture_ = 0; }
    if (aoDepthTexture_ != 0) { glDeleteTextures(1, &aoDepthTexture_); aoDepthTexture_ = 0; }
    if (probeFramebuffer_ != 0) { glDeleteFramebuffers(1, &probeFramebuffer_); probeFramebuffer_ = 0; }
    if (probeTexture_ != 0) { glDeleteTextures(1, &probeTexture_); probeTexture_ = 0; }
    // probeColor_ is a texture (glGenTextures + glFramebufferTexture2D), not a
    // renderbuffer. Deleting it as one is a no-op that leaves the texture alive,
    // which is the second of the two a create/destroy cycle was leaking.
    if (probeColor_ != 0) { glDeleteTextures(1, &probeColor_); probeColor_ = 0; }
    if (probeDepth_ != 0) { glDeleteRenderbuffers(1, &probeDepth_); probeDepth_ = 0; }
    // The environment owns a cube texture that nothing else frees: Environment has
    // no destructor, and a destructor would double-free as soon as SetEnvironment
    // copied one. So the renderer releases it explicitly.
    environment_.Destroy();
    if (sceneFramebuffer_ != 0) { glDeleteFramebuffers(1, &sceneFramebuffer_); sceneFramebuffer_ = 0; }
    if (sceneColor_ != 0) { glDeleteTextures(1, &sceneColor_); sceneColor_ = 0; }
    if (sceneDepth_ != 0) { glDeleteRenderbuffers(1, &sceneDepth_); sceneDepth_ = 0; }
    if (bloomFramebuffer_ != 0) { glDeleteFramebuffers(1, &bloomFramebuffer_); bloomFramebuffer_ = 0; }
    for (int i = 0; i < 2; ++i) {
        if (bloomTexture_[i] != 0) { glDeleteTextures(1, &bloomTexture_[i]); bloomTexture_[i] = 0; }
    }
    sceneWidth_ = 0;
    sceneHeight_ = 0;
    bloomWidth_ = 0;
    bloomHeight_ = 0;
    postReady_ = false;
    brightShader_.Destroy();
    blurShader_.Destroy();
    postShader_.Destroy();
    aoKeyValid_ = false;
    meshShader_.Destroy();
    skyShader_.Destroy();
    shadowShader_.Destroy();
    depthShader_.Destroy();
    water_.Shutdown();
    ready_ = false;
}

void Renderer::BeginFrame(int width, int height) {
    frameWidth_ = width;
    frameHeight_ = height;
    // Where the finished frame goes. On the offscreen platform this is the
    // platform's own framebuffer, not zero, so it has to be read before the
    // renderer binds anything of its own.
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &targetFramebuffer_);
    if (postEnabled_ && postReady_) {
        if (!EnsureSceneTarget(width, height) || !EnsureBloomTarget(width, height)) {
            std::fprintf(stderr, "nawah: post target could not be created, drawing straight to the framebuffer\n");
            postReady_ = false;
            glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(targetFramebuffer_));
        } else {
            glBindFramebuffer(GL_FRAMEBUFFER, sceneFramebuffer_);
        }
    }
    glViewport(0, 0, width, height);
    glClearColor(0.05f, 0.06f, 0.08f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    stats_.drawCalls = 0;
    stats_.triangles = 0;
    stats_.distantDraws = 0;
    stats_.culledDraws = 0;
    stats_.mainDraws = 0;
    stats_.mainTriangles = 0;
    stats_.shadowDraws = 0;
    stats_.shadowTriangles = 0;
    stats_.skyDraws = 0;
    stats_.aoPasses = 0;
}

void Renderer::RenderShadowMap(const std::vector<Model*>& models, const Vec3& viewer, const DirectionalLight& light,
                               const Vec3& boundsMin, const Vec3& boundsMax) {
    // The shadow volume only has to cover what the camera can see and what can
    // cast into it. Fitting it to the whole scene put a 0.082 m texel on a
    // street three hundred metres long, and a texel that size, projected onto
    // ground seen at eye level from a low sun, is a parallelogram wide enough
    // to read as a grid: the edge of a building shadow came out as blocks and
    // stripes instead of a line. A sphere around the viewer gives a 0.032 m
    // texel for the part of the street that is actually in the frame.
    static const bool fitToViewer = EnvInt("NAWAH_SHADOW_FIT", 1, 0, 1) != 0;
    Vec3 center = (boundsMin + boundsMax) * 0.5f;
    float radius = Length((boundsMax - boundsMin) * 0.5f);
    if (fitToViewer) {
        center = viewer;
        radius = static_cast<float>(EnvInt("NAWAH_SHADOW_RADIUS", 45, 10, 400));
    }

    // Nothing moved and the light has not turned: the map on the GPU is still the
    // right one. Walking changes the centre, so this saves the pass only while the
    // camera holds still or drifts less than two metres.
    if (shadowValid_ && geometryGeneration_ == shadowGeneration_ &&
        Length(center - shadowCenter_) < 2.0f &&
        Length(light.direction - shadowLight_) < 1.0e-4f) {
        ++shadowReuses_;
        return;
    }

    ++shadowRebuilds_;
    std::fprintf(stderr,
                 "nawah: shadow map rebuilt (#%d, %d reuse(s)): generation %llu, centre moved %.2f m, light moved %.5f\n",
                 shadowRebuilds_, shadowReuses_, geometryGeneration_,
                 static_cast<double>(Length(center - shadowCenter_)),
                 static_cast<double>(Length(light.direction - shadowLight_)));

    const Vec3 toLight = Normalize(-light.direction);      // from the world towards the sun
    const Vec3 eye = center + toLight * (radius * 2.0f);

    // An up vector that is never parallel to the light, or the look-at matrix
    // collapses on a noon sun.
    const Vec3 up = std::fabs(toLight.y) > 0.95f ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(0.0f, 1.0f, 0.0f);

    const Mat4 view = Mat4::LookAt(eye, center, up);
    const Mat4 projection = Mat4::Orthographic(-radius, radius, -radius, radius, 0.1f, radius * 4.0f);
    lightViewProjection_ = projection * view;
    shadowTexelWorld_ = (2.0f * radius) / static_cast<float>(shadowSize_);

    // Draw into the depth map, then put the caller's framebuffer back: on the
    // offscreen platform the "default" framebuffer is not where the frame goes.
    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
    GLint previousViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, previousViewport);

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer_);
    glViewport(0, 0, shadowSize_, shadowSize_);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);

    shadowShader_.Use();
    shadowShader_.SetMat4("uLightViewProjection", lightViewProjection_);

    for (const Model* model : models) {
        if (model == nullptr) continue;
        // A see-through piece is a ghost: nothing it does should reach the
        // ground, and a shadow is the ground being told it is there.
        if (model->Alpha() < 0.999f) continue;
        for (const DrawCall& call : model->DrawCalls()) {
            const Mat4 world = model->Placement() * call.world;

            // The shadow map follows the camera's level choice: a tree 200 m out
            // casts the shadow of its decimated mesh, and one past the far
            // distance casts none.
            const Vec3 center = world.TransformPoint(model->LocalCenter());
            const float worldScale = Length(Vec3(world.m[0], world.m[1], world.m[2]));
            const int level = LevelFor(*model, center, viewer, worldScale);
            if (level == 2) continue;

            const Material* material = (call.material >= 0 && static_cast<size_t>(call.material) < model->Materials().size())
                                     ? &model->Materials()[static_cast<size_t>(call.material)] : nullptr;
            const int textureIndex = material != nullptr ? material->baseColorTexture : -1;
            const bool hasTexture = textureIndex >= 0 && static_cast<size_t>(textureIndex) < model->Textures().size() &&
                                    model->Textures()[static_cast<size_t>(textureIndex)] != nullptr && model->Textures()[static_cast<size_t>(textureIndex)]->Valid();
            if (hasTexture) model->Textures()[static_cast<size_t>(textureIndex)]->Bind(0);
            shadowShader_.SetInt("uAlbedo", 0);
            shadowShader_.SetInt("uHasAlbedo", hasTexture ? 1 : 0);
            shadowShader_.SetInt("uAlphaMode", material != nullptr ? material->alphaMode : 0);
            shadowShader_.SetFloat("uAlphaCutoff", material != nullptr ? material->alphaCutoff : 0.5f);

            shadowShader_.SetMat4("uModel", world);
            const Mesh& shadowMesh = model->MeshAt(call.mesh, level);
            shadowMesh.Draw();
            stats_.shadowDraws += 1;
            stats_.shadowTriangles += static_cast<int>(shadowMesh.Count() / 3);
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    glViewport(previousViewport[0], previousViewport[1], previousViewport[2], previousViewport[3]);
    shadowCenter_ = center;
    shadowLight_ = light.direction;
    shadowGeneration_ = geometryGeneration_;
    shadowValid_ = true;
}

bool Renderer::InitAmbientOcclusion(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    aoWidth_ = width;
    aoHeight_ = height;

    if (aoDepthTexture_ == 0) glGenTextures(1, &aoDepthTexture_);
    glBindTexture(GL_TEXTURE_2D, aoDepthTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    if (aoTexture_ == 0) glGenTextures(1, &aoTexture_);
    glBindTexture(GL_TEXTURE_2D, aoTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    if (aoFramebuffer_ == 0) glGenFramebuffers(1, &aoFramebuffer_);
    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, aoFramebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, aoDepthTexture_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, aoTexture_, 0);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    aoReady_ = complete;
    if (!complete) std::fprintf(stderr, "renderer: ambient occlusion buffer could not be created\n");
    return complete;
}

bool Renderer::AmbientOcclusionKey::operator==(const AmbientOcclusionKey& other) const {
    // Only what the pass itself is made of: the viewport and the geometry. The
    // camera is compared against its own thresholds below, because a camera that
    // moved a centimetre reads the same occlusion, and treating it as a change
    // rebuilt the whole pass every frame the person walked.
    return width == other.width && height == other.height && generation == other.generation;
}

void Renderer::BuildAmbientOcclusion(const std::vector<Model*>& models, const Mat4& viewProjection, const Vec3& eye,
                                     const Vec3& forward, const DirectionalLight& light, const Vec3& boundsMin,
                                     const Vec3& boundsMax) {
    // Half the frame's resolution, which is where a soft term belongs: at full
    // resolution it costs four times as much to compute a value that gets
    // bilinearly filtered anyway.
    const int wantedWidth = frameWidth_ > 1 ? frameWidth_ / 2 : 0;
    const int wantedHeight = frameHeight_ > 1 ? frameHeight_ / 2 : 0;
    if (wantedWidth <= 0 || wantedHeight <= 0) return;
    if (!aoReady_ || aoWidth_ != wantedWidth || aoHeight_ != wantedHeight) {
        if (!InitAmbientOcclusion(wantedWidth, wantedHeight)) return;
        aoKeyValid_ = false;
    }

    // Rebuild only when the geometry changed, the viewport changed, or the
    // camera has moved or turned far enough for the occlusion to look different.
    AmbientOcclusionKey key;
    key.eye[0] = eye.x;
    key.eye[1] = eye.y;
    key.eye[2] = eye.z;
    key.forward[0] = forward.x;
    key.forward[1] = forward.y;
    key.forward[2] = forward.z;
    key.width = aoWidth_;
    key.height = aoHeight_;
    key.generation = geometryGeneration_;
    bool same = aoKeyValid_ && aoKey_ == key;
    if (same) {
        const Vec3 lastEye(aoKey_.eye[0], aoKey_.eye[1], aoKey_.eye[2]);
        const Vec3 lastForward(aoKey_.forward[0], aoKey_.forward[1], aoKey_.forward[2]);
        const float moved = Length(eye - lastEye);
        float turn = 0.0f;
        const float dot = lastForward.x * forward.x + lastForward.y * forward.y + lastForward.z * forward.z;
        if (dot < 0.999999f) turn = std::acos(dot < -1.0f ? -1.0f : dot) * 57.2957795f;
        if (moved > aoMoveMetres_ || turn > aoTurnDegrees_) same = false;
    }
    if (same) {
        ++aoReuses_;
        if (!aoReuseReported_) {
            aoReuseReported_ = true;
            std::fprintf(stderr, "nawah: ambient occlusion reused (%d rebuild(s), %d reuse(s) so far)\n",
                         aoRebuilds_, aoReuses_);
        }
        return;
    }
    aoKey_ = key;
    aoKeyValid_ = true;
    aoReuseReported_ = false;
    ++aoRebuilds_;
    stats_.aoPasses += 1;
    std::fprintf(stderr, "nawah: ambient occlusion rebuilt (#%d): %dx%d, generation %llu\n",
                 aoRebuilds_, aoWidth_, aoHeight_, geometryGeneration_);

    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
    GLint previousViewport[4];
    glGetIntegerv(GL_VIEWPORT, previousViewport);

    // Depth only: the same geometry, from the camera, with colour writes off.
    glBindFramebuffer(GL_FRAMEBUFFER, aoFramebuffer_);
    glViewport(0, 0, aoWidth_, aoHeight_);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    depthShader_.Use();
    depthShader_.SetMat4("uViewProjection", viewProjection);
    depthShader_.SetFloat("uDepthRange", 400.0f);
    for (const Model* modelPtr : models) {
        if (modelPtr == nullptr) continue;
        const Model& model = *modelPtr;
        for (const DrawCall& call : model.DrawCalls()) {
            const Mat4 world = model.Placement() * call.world;
            const Vec3 center = world.TransformPoint(model.LocalCenter());
            const float worldScale = Length(Vec3(world.m[0], world.m[1], world.m[2]));
            if (LevelFor(model, center, eye, worldScale) == 2) continue;
            depthShader_.SetMat4("uModel", world);
            model.MeshAt(call.mesh, 0).Draw();
        }
    }
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    std::vector<unsigned char> packed(static_cast<size_t>(aoWidth_) * static_cast<size_t>(aoHeight_) * 4u, 0u);
    glReadPixels(0, 0, aoWidth_, aoHeight_, GL_RGBA, GL_UNSIGNED_BYTE, packed.data());
    std::vector<float> depth(static_cast<size_t>(aoWidth_) * static_cast<size_t>(aoHeight_), 0.0f);
    for (size_t i = 0; i < depth.size(); ++i) {
        const float r = packed[i * 4u + 0u] / 255.0f;
        const float g = packed[i * 4u + 1u] / 255.0f;
        const float b = packed[i * 4u + 2u] / 255.0f;
        const float a = packed[i * 4u + 3u] / 255.0f;
        depth[i] = (r + g / 255.0f + b / 65025.0f + a / 16581375.0f) * 400.0f;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    glViewport(previousViewport[0], previousViewport[1], previousViewport[2], previousViewport[3]);

    // World position per pixel, so a sample can be compared against what is
    // actually stored there. The depth buffer is non-linear, so everything here
    // is done in metres from the eye instead of in depth units.
    const Mat4 inverseViewProjection = Inverse(viewProjection);
    const int count = aoWidth_ * aoHeight_;
    std::vector<float> position(static_cast<size_t>(count) * 3u, 0.0f);
    std::vector<float> distance(static_cast<size_t>(count), 0.0f);
    for (int y = 0; y < aoHeight_; ++y) {
        for (int x = 0; x < aoWidth_; ++x) {
            const int i = y * aoWidth_ + x;
            const float d = depth[static_cast<size_t>(i)];
            if (d <= 0.0f) { distance[static_cast<size_t>(i)] = -1.0f; continue; }   // nothing drawn
            const float ndcZ = -1.0f;
            const Vec3 ndc((static_cast<float>(x) + 0.5f) / aoWidth_ * 2.0f - 1.0f,
                           (static_cast<float>(y) + 0.5f) / aoHeight_ * 2.0f - 1.0f, ndcZ);
            const float w[4] = {inverseViewProjection.m[3] * ndc.x + inverseViewProjection.m[7] * ndc.y + inverseViewProjection.m[11] * ndc.z + inverseViewProjection.m[15], 0.0f, 0.0f, 0.0f};
            const float px = inverseViewProjection.m[0] * ndc.x + inverseViewProjection.m[4] * ndc.y + inverseViewProjection.m[8] * ndc.z + inverseViewProjection.m[12];
            const float py = inverseViewProjection.m[1] * ndc.x + inverseViewProjection.m[5] * ndc.y + inverseViewProjection.m[9] * ndc.z + inverseViewProjection.m[13];
            const float pz = inverseViewProjection.m[2] * ndc.x + inverseViewProjection.m[6] * ndc.y + inverseViewProjection.m[10] * ndc.z + inverseViewProjection.m[14];
            const float iw = (w[0] != 0.0f) ? 1.0f / w[0] : 1.0f;
            // The near plane's world point is the ray; step `d` metres down it.
            const Vec3 rayDir = Normalize(Vec3(px * iw, py * iw, pz * iw) - eye);
            const Vec3 worldPoint = eye + rayDir * d;
            position[static_cast<size_t>(i) * 3u + 0u] = worldPoint.x;
            position[static_cast<size_t>(i) * 3u + 1u] = worldPoint.y;
            position[static_cast<size_t>(i) * 3u + 2u] = worldPoint.z;
            distance[static_cast<size_t>(i)] = Length(worldPoint - eye);
        }
    }

    const Vec3 taps[8] = {
        Vec3(0.42f, 0.05f, 0.28f), Vec3(-0.35f, 0.30f, 0.41f), Vec3(0.10f, -0.44f, 0.33f),
        Vec3(-0.28f, -0.12f, -0.45f), Vec3(0.38f, 0.36f, -0.22f), Vec3(-0.44f, 0.18f, -0.15f),
        Vec3(0.16f, 0.46f, 0.12f), Vec3(-0.12f, -0.40f, -0.28f)
    };

    std::vector<unsigned char> ao(static_cast<size_t>(count) * 4u, 255u);
    const float radius = 0.55f;
    for (int y = 0; y < aoHeight_; ++y) {
        for (int x = 0; x < aoWidth_; ++x) {
            const int i = y * aoWidth_ + x;
            if (distance[static_cast<size_t>(i)] < 0.0f) continue;      // sky: no occlusion
            const Vec3 p(position[static_cast<size_t>(i) * 3u + 0u],
                         position[static_cast<size_t>(i) * 3u + 1u],
                         position[static_cast<size_t>(i) * 3u + 2u]);
            // A normal from the neighbours' world positions. Depth alone gives
            // it: three points that are not collinear define the surface.
            const int xl = (x > 0) ? i - 1 : i, xr = (x + 1 < aoWidth_) ? i + 1 : i;
            const int yd = (y > 0) ? i - aoWidth_ : i, yu = (y + 1 < aoHeight_) ? i + aoWidth_ : i;
            const Vec3 left(position[static_cast<size_t>(xl) * 3u + 0u], position[static_cast<size_t>(xl) * 3u + 1u], position[static_cast<size_t>(xl) * 3u + 2u]);
            const Vec3 right(position[static_cast<size_t>(xr) * 3u + 0u], position[static_cast<size_t>(xr) * 3u + 1u], position[static_cast<size_t>(xr) * 3u + 2u]);
            const Vec3 down(position[static_cast<size_t>(yd) * 3u + 0u], position[static_cast<size_t>(yd) * 3u + 1u], position[static_cast<size_t>(yd) * 3u + 2u]);
            const Vec3 up(position[static_cast<size_t>(yu) * 3u + 0u], position[static_cast<size_t>(yu) * 3u + 1u], position[static_cast<size_t>(yu) * 3u + 2u]);
            Vec3 normal = Normalize(Cross(right - left, up - down));
            if (Length(normal) < 0.5f) normal = Normalize(eye - p);
            if (Dot(normal, eye - p) < 0.0f) normal = -normal;

            // A basis around the normal, rotated per pixel so eight samples
            // read as a surface rather than as eight dots.
            const Vec3 helper = (normal.y > 0.9f || normal.y < -0.9f) ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
            const Vec3 tangent = Normalize(Cross(helper, normal));
            const Vec3 bitangent = Cross(normal, tangent);
            const float spin = static_cast<float>((x * 37 + y * 17) % 16) * (6.2831853f / 16.0f);
            const float c = std::cos(spin), s2 = std::sin(spin);

            int occluded = 0;
            for (int k = 0; k < 8; ++k) {
                const Vec3& t = taps[k];
                const Vec3 dir = Normalize(tangent * (t.x * c - t.z * s2) + bitangent * (t.x * s2 + t.z * c) + normal * std::fabs(t.y));
                const Vec3 q = p + dir * radius;
                const float qx = viewProjection.m[0] * q.x + viewProjection.m[4] * q.y + viewProjection.m[8] * q.z + viewProjection.m[12];
                const float qy = viewProjection.m[1] * q.x + viewProjection.m[5] * q.y + viewProjection.m[9] * q.z + viewProjection.m[13];
                const float qz = viewProjection.m[2] * q.x + viewProjection.m[6] * q.y + viewProjection.m[10] * q.z + viewProjection.m[14];
                const float qw = viewProjection.m[3] * q.x + viewProjection.m[7] * q.y + viewProjection.m[11] * q.z + viewProjection.m[15];
                if (qw <= 0.0001f) continue;
                const float ndcX = qx / qw, ndcY = qy / qw, ndcZ = qz / qw;
                if (ndcX < -1.0f || ndcX > 1.0f || ndcY < -1.0f || ndcY > 1.0f || ndcZ > 1.0f) continue;
                const int sx = static_cast<int>((ndcX * 0.5f + 0.5f) * aoWidth_);
                const int sy = static_cast<int>((ndcY * 0.5f + 0.5f) * aoHeight_);
                if (sx < 0 || sy < 0 || sx >= aoWidth_ || sy >= aoHeight_) continue;
                const float stored = distance[static_cast<size_t>(sy * aoWidth_ + sx)];
                if (stored < 0.0f) continue;                                  // sky is not an occluder
                // In metres from the eye, with a bias that grows with distance:
                // the same surface must not occlude itself.
                const float bias = 0.035f + Length(q - eye) * 0.02f;
                if (stored < Length(q - eye) - bias) occluded += 1;
            }
            const float value = 1.0f - (static_cast<float>(occluded) / 8.0f) * 0.9f;
            const unsigned char byte = static_cast<unsigned char>(Clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
            ao[static_cast<size_t>(i) * 4u + 0u] = byte;
            ao[static_cast<size_t>(i) * 4u + 1u] = byte;
            ao[static_cast<size_t>(i) * 4u + 2u] = byte;
            ao[static_cast<size_t>(i) * 4u + 3u] = 255u;
        }
    }

    glBindTexture(GL_TEXTURE_2D, aoTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, aoWidth_, aoHeight_, 0, GL_RGBA, GL_UNSIGNED_BYTE, ao.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    {
        int geometryPixels = 0;
        double sum = 0.0;
        for (int i = 0; i < count; ++i) {
            if (distance[static_cast<size_t>(i)] < 0.0f) continue;
            geometryPixels += 1;
            sum += ao[static_cast<size_t>(i) * 4u];
        }
        static bool reported = false;
        if (!reported) {
            reported = true;
            std::fprintf(stderr, "nawah: ambient occlusion %dx%d, %d px with geometry, mean %.1f\n",
                         aoWidth_, aoHeight_, geometryPixels, geometryPixels > 0 ? sum / geometryPixels : 0.0);
        }
    }
}

void Renderer::DrawSky(const Camera& camera, const Sky& sky, const DirectionalLight& light) {
    DrawSkyWithViewProjection(camera.ViewProjection(), camera.Position(), sky, light);
}

void Renderer::DrawSkyWithViewProjection(const Mat4& viewProjection, const Vec3& eye, const Sky& sky,
                                         const DirectionalLight& light) {
    glDepthMask(GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    skyShader_.Use();
    const Mat4 inverseViewProjection = Inverse(viewProjection);
    skyShader_.SetMat4("uInverseViewProjection", inverseViewProjection);
    skyShader_.SetVec3("uCameraPos", eye);
    skyShader_.SetVec3("uZenith", sky.zenith);
    skyShader_.SetVec3("uHorizon", sky.horizon);
    skyShader_.SetVec3("uGround", sky.ground);
    skyShader_.SetVec3("uSunDirection", Normalize(-light.direction));
    skyShader_.SetVec3("uSunColor", light.color * (light.intensity * 0.25f));
    const int skyEnvMips = environment_.Valid() ? environment_.BindCube(3) : 0;
    skyShader_.SetInt("uSkyEnv", 3);
    skyShader_.SetInt("uHasSkyEnv", skyEnvMips > 0 ? 1 : 0);
    skyShader_.SetFloat("uSkyEnvStrength", sky.envVisible ? 1.0f : 0.0f);
    skyShader_.SetInt("uLinearOut", (postEnabled_ && postReady_ && !inProbe_) ? 1 : 0);

    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    stats_.skyDraws += 1;
    glBindVertexArray(0);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
}

int Renderer::LevelFor(const Model& model, const Vec3& center, const Vec3& eye, float worldScale) const {
    if (model.Levels() < 2) return 0;   // one level: nothing to swap to
    // What matters is the size on screen, so a tree the scene scaled up swaps
    // later than the same tree at unit scale.
    const float radius = model.Radius() * (worldScale > 0.0f ? worldScale : 1.0f);
    const float distance = Length(center - eye);
    // A distance taken straight from the radius makes small things vanish: a
    // 0.3 m drain would be culled at 6 m. The floors keep a prop visible until
    // it is genuinely far away, so detail still falls with distance but nothing
    // disappears in front of the camera.
    const float nearDistance = radius * lodNearScale_ > lodNearMetres_ ? radius * lodNearScale_ : lodNearMetres_;
    const float farDistance = radius * lodFarScale_ > lodFarMetres_ ? radius * lodFarScale_ : lodFarMetres_;
    if (distance > farDistance) return 2;
    return distance > nearDistance ? 1 : 0;
}

void Renderer::DrawModels(const std::vector<Model*>& models, const Camera& camera, const DirectionalLight& light,
                          const Sky& sky, const Vec3& boundsMin, const Vec3& boundsMax) {
    DrawModelsWithViewProjection(models, camera.ViewProjection(), camera.Position(), camera.Forward(), light, sky,
                                 boundsMin, boundsMax, true);
    // Water reads the camera's own matrices, so it stays on the camera path and
    // out of the probe's.
    if (water_.Enabled()) {
        const Vec3 center = (boundsMin + boundsMax) * 0.5f;
        water_.Draw(camera, Normalize(-light.direction), light.color * light.intensity, sky.horizon,
                    environment_, environmentIntensity_, center, frameWidth_, frameHeight_);
        stats_.drawCalls += 1;
    }
}

void Renderer::DrawModelsWithViewProjection(const std::vector<Model*>& models, const Mat4& viewProjection,
                                            const Vec3& eye, const Vec3& forward, const DirectionalLight& light,
                                            const Sky& sky, const Vec3& boundsMin, const Vec3& boundsMax,
                                            bool shadowPass) {
    bool anyGeometry = false;
    for (const Model* model : models) {
        if (model != nullptr && !model->DrawCalls().empty()) { anyGeometry = true; break; }
    }
    if (!anyGeometry) return;

    // Measurement switches, not settings: each one removes exactly one pass so
    // its share of the frame can be read from the difference rather than
    // guessed. NAWAH_PASS_TIMES prints the split per frame.
    static const bool skipShadow = std::getenv("NAWAH_NO_SHADOW") != nullptr;
    static const bool skipAo = std::getenv("NAWAH_NO_AO") != nullptr;
    static const bool passTimes = std::getenv("NAWAH_PASS_TIMES") != nullptr;
    const std::chrono::steady_clock::time_point tStart = std::chrono::steady_clock::now();

    if (shadowPass && !skipShadow) RenderShadowMap(models, eye, light, boundsMin, boundsMax);
    const std::chrono::steady_clock::time_point tAfterShadow = std::chrono::steady_clock::now();
    if (shadowPass && !inProbe_ && aoStrength_ > 0.0f && !skipAo) {
        BuildAmbientOcclusion(models, viewProjection, eye, forward, light, boundsMin, boundsMax);
    }
    const std::chrono::steady_clock::time_point tAfterAo = std::chrono::steady_clock::now();

    meshShader_.Use();
    meshShader_.SetMat4("uViewProjection", viewProjection);
    meshShader_.SetVec3("uCameraPos", eye);
    meshShader_.SetVec3("uLightDirection", Normalize(-light.direction));
    meshShader_.SetVec3("uLightColor", light.color * light.intensity);
    meshShader_.SetVec3("uSkyColor", sky.zenith);
    meshShader_.SetVec3("uGroundColor", sky.ground);
    meshShader_.SetVec3("uFogColor", sky.horizon);
    meshShader_.SetFloat("uFogDensity", sky.fogDensity);
    meshShader_.SetFloat("uSkyAmbient", sky.ambient);
    meshShader_.SetInt("uAlbedo", 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, shadowTexture_);
    meshShader_.SetInt("uShadowMap", 1);
    meshShader_.SetMat4("uLightViewProjection", lightViewProjection_);
    meshShader_.SetFloat("uShadowTexelWorld", shadowTexelWorld_);
    meshShader_.SetInt("uShadowsOn", 1);
    meshShader_.SetInt("uHasEnvironment", environment_.Valid() ? 1 : 0);
    meshShader_.SetFloat("uEnvIntensity", environmentIntensity_);
    meshShader_.SetInt("uHasAo", aoReady_ ? 1 : 0);
    // Linear out unless this is a cube face of the reflection probe, which is
    // read back as a finished colour and must keep the curve it was written
    // with.
    meshShader_.SetInt("uLinearOut", (postEnabled_ && postReady_ && !inProbe_) ? 1 : 0);
    meshShader_.SetFloat("uAoStrength", aoStrength_);
    meshShader_.SetVec2("uFrameSize", static_cast<float>(frameWidth_ > 0 ? frameWidth_ : 1),
                        static_cast<float>(frameHeight_ > 0 ? frameHeight_ : 1));
    if (aoReady_) {
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_2D, aoTexture_);
        meshShader_.SetInt("uAoMap", 7);
    }
    if (environment_.Valid()) environment_.ApplyTo(meshShader_);
    const int envMips = environment_.Valid() ? environment_.BindCube(4) : 0;
    meshShader_.SetInt("uEnvCube", 4);
    meshShader_.SetInt("uHasEnvCube", envMips > 0 ? 1 : 0);
    meshShader_.SetFloat("uEnvMipCount", envMips > 1 ? static_cast<float>(envMips - 1) : 1.0f);
    // The probe is never bound while it is being rendered, or the pass would
    // read the face it is writing.
    const bool useProbe = probeTexture_ != 0 && !inProbe_;
    if (useProbe) {
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_CUBE_MAP, probeTexture_);
        meshShader_.SetInt("uProbeCube", 6);
        meshShader_.SetFloat("uEnvMipCount", probeMips_ > 1 ? static_cast<float>(probeMips_ - 1) : 1.0f);
    }
    meshShader_.SetInt("uHasProbe", useProbe ? 1 : 0);
    // A sampler uniform that is never set defaults to unit 0, the same unit as
    // the albedo map. Two samplers of the same type on one unit is an invalid
    // draw on GLES, and an invalid draw writes nothing at all.
    // Unit 7 is the ambient occlusion map. Pointing the unused probe sampler at
    // 7 put a cube sampler and a 2D sampler on the same unit, which is an invalid
    // draw on GLES and writes nothing. Unit 8 is not used by anything here.
    if (!useProbe) meshShader_.SetInt("uProbeCube", 8);
    glActiveTexture(GL_TEXTURE0);

    for (const Model* modelPtr : models) {
    if (modelPtr == nullptr) continue;
    const Model& model = *modelPtr;
    for (const DrawCall& call : model.DrawCalls()) {
        const Mat4 world = model.Placement() * call.world;

        // Pick the level from this draw's own distance to the camera. The model
        // carries the size, so each one gets its own swap distances.
        const Vec3 center = world.TransformPoint(model.LocalCenter());
        const float worldScale = Length(Vec3(world.m[0], world.m[1], world.m[2]));
        const int level = LevelFor(model, center, eye, worldScale);
        if (level == 2) {
            stats_.culledDraws += 1;
            continue;
        }
        if (level == 1) stats_.distantDraws += 1;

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
                                model.Textures()[static_cast<size_t>(textureIndex)] != nullptr && model.Textures()[static_cast<size_t>(textureIndex)]->Valid();
        if (hasTexture) model.Textures()[static_cast<size_t>(textureIndex)]->Bind(0);

        const int normalIndex = material != nullptr ? material->normalTexture : -1;
        const bool hasNormalMap = normalIndex >= 0 && static_cast<size_t>(normalIndex) < model.Textures().size() &&
                                  model.Textures()[static_cast<size_t>(normalIndex)] != nullptr && model.Textures()[static_cast<size_t>(normalIndex)]->Valid();
        if (hasNormalMap) model.Textures()[static_cast<size_t>(normalIndex)]->Bind(2);

        meshShader_.SetVec4("uBaseColor", baseColor);
        meshShader_.SetFloat("uRoughness", roughness);
        // How much of the environment this surface reflects, per material. It
        // has to be set inside the draw loop: setting it once per frame leaves
        // the uniform at whatever the last material asked for.
        meshShader_.SetFloat("uSpecularScale", material != nullptr ? material->specularScale : 1.0f);
        meshShader_.SetFloat("uMetallic", metallic);
        meshShader_.SetInt("uHasAlbedo", hasTexture ? 1 : 0);
        const int metalRoughIndex = material != nullptr ? material->metallicRoughnessTexture : -1;
        const bool hasMetalRough = metalRoughIndex >= 0 && static_cast<size_t>(metalRoughIndex) < model.Textures().size() &&
                                   model.Textures()[static_cast<size_t>(metalRoughIndex)] != nullptr && model.Textures()[static_cast<size_t>(metalRoughIndex)]->Valid();
        if (hasMetalRough) model.Textures()[static_cast<size_t>(metalRoughIndex)]->Bind(3);

        meshShader_.SetInt("uNormalMap", 2);
        meshShader_.SetInt("uHasNormalMap", hasNormalMap ? 1 : 0);
        meshShader_.SetInt("uMetalRough", 3);
        meshShader_.SetInt("uHasMetalRough", hasMetalRough ? 1 : 0);

        const int occlusionIndex = material != nullptr ? material->occlusionTexture : -1;
        const bool hasOcclusion = occlusionIndex >= 0 && static_cast<size_t>(occlusionIndex) < model.Textures().size() &&
                                  model.Textures()[static_cast<size_t>(occlusionIndex)] != nullptr && model.Textures()[static_cast<size_t>(occlusionIndex)]->Valid();
        if (hasOcclusion) model.Textures()[static_cast<size_t>(occlusionIndex)]->Bind(5);
        meshShader_.SetInt("uOcclusion", 5);
        meshShader_.SetInt("uHasOcclusion", hasOcclusion ? 1 : 0);
        meshShader_.SetFloat("uOcclusionStrength", material != nullptr ? material->occlusionStrength : 1.0f);
        const bool detail = materialDetail_.enabled && material != nullptr &&
                            material->name.find(materialDetail_.nameMatch) != std::string::npos;
        meshShader_.SetInt("uDetailOn", detail ? 1 : 0);
        if (detail) {
            const float scaleA = model.UvPerMetre() * materialDetail_.repeatMetres;
            meshShader_.SetFloat("uDetailScaleA", scaleA);
            meshShader_.SetFloat("uDetailScaleB", scaleA * materialDetail_.secondScale);
            meshShader_.SetFloat("uDetailRotation", materialDetail_.rotationRadians);
            meshShader_.SetVec3("uDetailTint", materialDetail_.tint);
            meshShader_.SetFloat("uDetailRoughnessFloor", materialDetail_.roughnessFloor);
            meshShader_.SetFloat("uWearToneScale", materialDetail_.toneScaleMetres);
            meshShader_.SetFloat("uWearToneAmount", materialDetail_.toneAmount);
            meshShader_.SetFloat("uWearPatchAmount", materialDetail_.patchAmount);
            meshShader_.SetFloat("uWearTrackOffset", materialDetail_.trackOffsetMetres);
            meshShader_.SetFloat("uWearTrackWidth", materialDetail_.trackWidthMetres);
        }

        // How this instance is marked, if it is marked at all.
        meshShader_.SetVec3("uNodeTint", model.Tint());
        meshShader_.SetFloat("uNodeAlpha", model.Alpha());
        meshShader_.SetInt("uNodeReplace", model.ReplaceColour() ? 1 : 0);
        const bool seeThrough = model.Alpha() < 0.999f;
        if (seeThrough) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
        }

        const int alphaMode = material != nullptr ? material->alphaMode : 0;
        meshShader_.SetInt("uUnlit", material != nullptr && material->unlit ? 1 : 0);
        meshShader_.SetInt("uAlphaMode", alphaMode);
        meshShader_.SetFloat("uAlphaCutoff", material != nullptr ? material->alphaCutoff : 0.5f);
        if (alphaMode == 2) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
        }
        meshShader_.SetFloat("uNormalScale", material != nullptr ? material->normalScale : 1.0f);
        meshShader_.SetMat4("uModel", world);
        meshShader_.SetMat3("uNormalMatrix", Mat3::FromMat4Normal(world));

        const Mesh& mesh = model.MeshAt(call.mesh, level);
        meshShader_.SetInt("uUseUv1", mesh.HasUv1() ? 1 : 0);
        if (doubleSided) glDisable(GL_CULL_FACE);
        mesh.Draw();
        if (doubleSided) glEnable(GL_CULL_FACE);
        if (alphaMode == 2 || seeThrough) {
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
        }

        stats_.drawCalls += 1;
        stats_.triangles += static_cast<int>(mesh.Count() / 3);
        stats_.mainDraws += 1;
        stats_.mainTriangles += static_cast<int>(mesh.Count() / 3);
    }
    }

    if (passTimes && shadowPass && !inProbe_) {
        // glFinish before reading the clock: the driver is free to queue the
        // work, and a pass timed without waiting reports the cost of the calls,
        // not of the work.
        glFinish();
        const std::chrono::steady_clock::time_point tEnd = std::chrono::steady_clock::now();
        const auto ms = [](std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) {
            return std::chrono::duration<double, std::milli>(b - a).count();
        };
        std::fprintf(stderr, "nawah: pass times: shadow %.1f ms, occlusion %.1f ms, main %.1f ms\n",
                     ms(tStart, tAfterShadow), ms(tAfterShadow, tAfterAo), ms(tAfterAo, tEnd));
    }

}

bool Renderer::InitProbe(int size) {
    probeSize_ = size;
    int mips = 0;
    for (int step = size; step >= 1; step >>= 1) ++mips;
    probeMips_ = mips;

    if (probeTexture_ == 0) glGenTextures(1, &probeTexture_);
    glBindTexture(GL_TEXTURE_CUBE_MAP, probeTexture_);
    for (int face = 0; face < 6; ++face) {
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGBA16F, size, size, 0, GL_RGBA, GL_FLOAT, nullptr);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    // Each face is drawn into an ordinary 2D colour target and copied into the
    // cube afterwards. Attaching a cube face as a colour target is legal and
    // reported complete here, and the draws silently went nowhere; a plain 2D
    // target is the shape every driver gets right, and a probe is captured once
    // so the copy costs nothing.
    if (probeFramebuffer_ == 0) glGenFramebuffers(1, &probeFramebuffer_);
    if (probeColor_ == 0) glGenTextures(1, &probeColor_);
    glBindTexture(GL_TEXTURE_2D, probeColor_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, size, size, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (probeDepth_ == 0) {
        glGenRenderbuffers(1, &probeDepth_);
        glBindRenderbuffer(GL_RENDERBUFFER, probeDepth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, size, size);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }
    return probeTexture_ != 0 && probeFramebuffer_ != 0 && probeColor_ != 0;
}

void Renderer::RenderProbe(const std::vector<Model*>& models, const Vec3& origin, const DirectionalLight& light,
                           const Sky& sky, const Vec3& boundsMin, const Vec3& boundsMax) {
    if (!ready_) return;
    if (probeTexture_ == 0 && !InitProbe(EnvInt("NAWAH_PROBE", 256, 8, 1024))) return;

    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
    GLint previousViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, previousViewport);

    glBindFramebuffer(GL_FRAMEBUFFER, probeFramebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, probeColor_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, probeDepth_);
    glViewport(0, 0, probeSize_, probeSize_);

    // The six faces are built here rather than through a Camera. A straight-up
    // or straight-down view has no up vector to cross with, so Camera's
    // yaw/pitch parameterisation cannot express those two faces at all; the
    // matrices are the honest way to say it.
    const Vec3 directions[6] = {Vec3(1, 0, 0), Vec3(-1, 0, 0), Vec3(0, 1, 0),
                                Vec3(0, -1, 0), Vec3(0, 0, 1), Vec3(0, 0, -1)};
    const Vec3 ups[6] = {Vec3(0, -1, 0), Vec3(0, -1, 0), Vec3(0, 0, 1),
                         Vec3(0, 0, -1), Vec3(0, -1, 0), Vec3(0, -1, 0)};
    const Mat4 projection = Mat4::Perspective(1.5707963f, 1.0f, 0.1f, 800.0f);

    const char* dumpPrefix = std::getenv("NAWAH_PROBE_DUMP");
    std::vector<float> pixels(static_cast<size_t>(probeSize_) * probeSize_ * 4);

    inProbe_ = true;
    for (int face = 0; face < 6; ++face) {
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glEnable(GL_CULL_FACE);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        const Mat4 view = Mat4::LookAt(origin, origin + directions[face], ups[face]);
        const Mat4 viewProjection = projection * view;
        DrawSkyWithViewProjection(viewProjection, origin, sky, light);
        DrawModelsWithViewProjection(models, viewProjection, origin, directions[face], light, sky, boundsMin, boundsMax,
                                     face == 0);

        glReadPixels(0, 0, probeSize_, probeSize_, GL_RGBA, GL_FLOAT, pixels.data());
        if (dumpPrefix != nullptr && *dumpPrefix != '\0') {
            char path[512];
            std::snprintf(path, sizeof(path), "%s-%d.ppm", dumpPrefix, face);
            if (FILE* file = std::fopen(path, "wb")) {
                std::fprintf(file, "P6\n%d %d\n255\n", probeSize_, probeSize_);
                std::vector<unsigned char> row(static_cast<size_t>(probeSize_) * 3);
                for (int y = probeSize_ - 1; y >= 0; --y) {
                    for (int x = 0; x < probeSize_; ++x) {
                        const size_t src = (static_cast<size_t>(y) * probeSize_ + x) * 4;
                        for (int c = 0; c < 3; ++c) {
                            float v = pixels[src + static_cast<size_t>(c)];
                            v = v < 0.0f ? 0.0f : v / (1.0f + v);
                            row[static_cast<size_t>(x) * 3 + static_cast<size_t>(c)] =
                                static_cast<unsigned char>(std::pow(v, 1.0f / 2.2f) * 255.0f + 0.5f);
                        }
                    }
                    std::fwrite(row.data(), 1, row.size(), file);
                }
                std::fclose(file);
            }
        }
        glBindTexture(GL_TEXTURE_CUBE_MAP, probeTexture_);
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGBA16F, probeSize_, probeSize_, 0,
                     GL_RGBA, GL_FLOAT, pixels.data());
    }
    inProbe_ = false;

    // The probe pass runs with GL_LESS so each face's own depth test is a plain
    // "nearer wins". The rest of the engine draws with GL_LEQUAL, because the road
    // markings sit exactly on the road and a strict test throws them away. Leaving
    // the probe's setting behind changed the main pass for the rest of the
    // session, and the only visible symptom was markings flickering.
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    glBindTexture(GL_TEXTURE_CUBE_MAP, probeTexture_);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    glViewport(previousViewport[0], previousViewport[1], previousViewport[2], previousViewport[3]);
    std::fprintf(stderr, "nawah: reflection probe captured at (%.2f %.2f %.2f), %d px faces\n",
                 origin.x, origin.y, origin.z, probeSize_);
}

void Renderer::EndFrame() {
    if (postEnabled_ && postReady_ && sceneFramebuffer_ != 0 && sceneColor_ != 0) {
        RunPost();
    }
    glUseProgram(0);
}

// The knobs, read once. Every one of them is a build-time default in
// production; the environment exists so a number can be attributed.
bool Renderer::InitPost() {
    postTimed_ = EnvInt("NAWAH_POST_TIMES", 0, 0, 1) == 1;
    postEnabled_ = EnvInt("NAWAH_NO_POST", 0, 0, 1) == 0;
    postExposure_ = EnvFloat("NAWAH_POST_EXPOSURE", 1.10f, 0.05f, 8.0f);
    postBloom_ = EnvInt("NAWAH_NO_BLOOM", 0, 0, 1) != 0 ? 0.0f : EnvFloat("NAWAH_BLOOM", 0.80f, 0.0f, 4.0f);
    postVignette_ = EnvInt("NAWAH_NO_VIGNETTE", 0, 0, 1) != 0 ? 0.0f : EnvFloat("NAWAH_VIGNETTE", 0.30f, 0.0f, 1.0f);
    postFxaa_ = EnvInt("NAWAH_NO_FXAA", 0, 0, 1) == 0;
    postGrade_ = EnvInt("NAWAH_NO_GRADE", 0, 0, 1) == 0;
    postSaturation_ = EnvFloat("NAWAH_SATURATION", 1.12f, 0.0f, 3.0f);
    postContrast_ = EnvFloat("NAWAH_CONTRAST", 1.05f, 0.5f, 2.0f);
    if (!postEnabled_) {
        postReady_ = false;
        std::fprintf(stderr, "nawah: post: off (NAWAH_NO_POST)\n");
        return false;
    }
    if (!brightShader_.Build(kPostVertexShader, kBrightFragmentShader) ||
        !blurShader_.Build(kPostVertexShader, kBlurFragmentShader) ||
        !postShader_.Build(kPostVertexShader, kPostFragmentShader)) {
        std::fprintf(stderr, "nawah: post shaders could not be built, drawing straight to the framebuffer\n");
        postReady_ = false;
        return false;
    }
    postReady_ = true;
    std::fprintf(stderr,
                 "nawah: post: aces tone map, exposure %.2f, bloom %.2f, grade %d, fxaa %d, vignette %.2f\n",
                 postExposure_, postBloom_, postGrade_ ? 1 : 0, postFxaa_ ? 1 : 0, postVignette_);
    return true;
}

bool Renderer::EnsureSceneTarget(int width, int height) {
    if (sceneFramebuffer_ != 0 && sceneWidth_ == width && sceneHeight_ == height) return true;
    if (sceneFramebuffer_ != 0) { glDeleteFramebuffers(1, &sceneFramebuffer_); sceneFramebuffer_ = 0; }
    if (sceneColor_ != 0) { glDeleteTextures(1, &sceneColor_); sceneColor_ = 0; }
    if (sceneDepth_ != 0) { glDeleteRenderbuffers(1, &sceneDepth_); sceneDepth_ = 0; }

    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);

    glGenFramebuffers(1, &sceneFramebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneFramebuffer_);

    // Half float first: an 8-bit target has already clipped the sun before the
    // tone curve sees it, and a bloom pass can only read what survived. Where
    // the device cannot render to RGBA16F the target falls back to 8 bits and
    // the frame keeps its old range.
    const GLenum formats[2] = { GL_RGBA16F, GL_RGBA8 };
    bool complete = false;
    for (int attempt = 0; attempt < 2 && !complete; ++attempt) {
        sceneHdr_ = attempt == 0;
        glGenTextures(1, &sceneColor_);
        glBindTexture(GL_TEXTURE_2D, sceneColor_);
        glTexImage2D(GL_TEXTURE_2D, 0, formats[attempt], width, height, 0, GL_RGBA,
                     sceneHdr_ ? GL_FLOAT : GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColor_, 0);
        complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!complete) { glDeleteTextures(1, &sceneColor_); sceneColor_ = 0; }
    }
    if (complete) {
        glGenRenderbuffers(1, &sceneDepth_);
        glBindRenderbuffer(GL_RENDERBUFFER, sceneDepth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sceneDepth_);
        complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    if (!complete) {
        if (sceneFramebuffer_ != 0) { glDeleteFramebuffers(1, &sceneFramebuffer_); sceneFramebuffer_ = 0; }
        if (sceneColor_ != 0) { glDeleteTextures(1, &sceneColor_); sceneColor_ = 0; }
        if (sceneDepth_ != 0) { glDeleteRenderbuffers(1, &sceneDepth_); sceneDepth_ = 0; }
        return false;
    }
    sceneWidth_ = width;
    sceneHeight_ = height;
    std::fprintf(stderr, "nawah: post target %dx%d, %s, %.1f MB with depth\n", width, height,
                 sceneHdr_ ? "RGBA16F" : "RGBA8",
                 (static_cast<double>(width) * height * (sceneHdr_ ? 8.0 : 4.0) + width * height * 4.0) / (1024.0 * 1024.0));
    return true;
}

bool Renderer::EnsureBloomTarget(int width, int height) {
    const int w = width / 4 > 1 ? width / 4 : 1;
    const int h = height / 4 > 1 ? height / 4 : 1;
    if (bloomFramebuffer_ != 0 && bloomWidth_ == w && bloomHeight_ == h) return true;
    if (bloomFramebuffer_ != 0) { glDeleteFramebuffers(1, &bloomFramebuffer_); bloomFramebuffer_ = 0; }
    for (int i = 0; i < 2; ++i) {
        if (bloomTexture_[i] != 0) { glDeleteTextures(1, &bloomTexture_[i]); bloomTexture_[i] = 0; }
    }

    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
    glGenFramebuffers(1, &bloomFramebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, bloomFramebuffer_);

    // Quarter resolution, same format as the scene: the blur is a wide, soft
    // thing, and doing it at a quarter of the pixels is what keeps it close to
    // free on a phone.
    const GLenum formats[2] = { GL_RGBA16F, GL_RGBA8 };
    bool complete = false;
    for (int attempt = 0; attempt < 2 && !complete; ++attempt) {
        for (int i = 0; i < 2; ++i) {
            glGenTextures(1, &bloomTexture_[i]);
            glBindTexture(GL_TEXTURE_2D, bloomTexture_[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, formats[attempt], w, h, 0, GL_RGBA,
                         attempt == 0 ? GL_FLOAT : GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        glBindTexture(GL_TEXTURE_2D, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTexture_[0], 0);
        complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!complete) {
            for (int i = 0; i < 2; ++i) {
                if (bloomTexture_[i] != 0) { glDeleteTextures(1, &bloomTexture_[i]); bloomTexture_[i] = 0; }
            }
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    if (!complete) {
        if (bloomFramebuffer_ != 0) { glDeleteFramebuffers(1, &bloomFramebuffer_); bloomFramebuffer_ = 0; }
        return false;
    }
    bloomWidth_ = w;
    bloomHeight_ = h;
    return true;
}

// Wall clock for the pass timings below. The numbers are only ever printed when
// a measurement is asked for: a frame in production pays nothing for them.
static double NowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) * 1000.0 + static_cast<double>(ts.tv_nsec) / 1.0e6;
}

void Renderer::RunPost() {
    const double startMs = postTimed_ ? (glFinish(), NowMs()) : 0.0;
    double afterBright = 0.0;
    double afterBlur = 0.0;
    GLint previousViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, previousViewport);

    // Nothing in the chain wants depth, culling or blending: it draws one
    // triangle over every pixel and writes it.
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glBindVertexArray(emptyVao_);

    if (postBloom_ > 0.0f && bloomFramebuffer_ != 0 && bloomTexture_[0] != 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFramebuffer_);
        glViewport(0, 0, bloomWidth_, bloomHeight_);

        // 1. Bright pass: what is above the threshold, and only that.
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTexture_[0], 0);
        brightShader_.Use();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneColor_);
        brightShader_.SetInt("uScene", 0);
        brightShader_.SetFloat("uThreshold", 1.0f);
        brightShader_.SetFloat("uKnee", 0.6f);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        if (postTimed_) { glFinish(); afterBright = NowMs(); }

        // 2. Blur along x into the second target, then along y back into the
        // first. Two separable passes instead of one wide kernel.
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTexture_[1], 0);
        blurShader_.Use();
        blurShader_.SetInt("uSource", 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, bloomTexture_[0]);
        blurShader_.SetVec2("uDirection", 1.0f / static_cast<float>(bloomWidth_), 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTexture_[0], 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, bloomTexture_[1]);
        blurShader_.SetVec2("uDirection", 0.0f, 1.0f / static_cast<float>(bloomHeight_));
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    if (postTimed_) { glFinish(); afterBlur = NowMs(); }

    // 3. Composite: the frame on the platform's framebuffer, through the curve.
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(targetFramebuffer_));
    glViewport(0, 0, frameWidth_, frameHeight_);
    postShader_.Use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneColor_);
    postShader_.SetInt("uScene", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, (postBloom_ > 0.0f && bloomTexture_[0] != 0) ? bloomTexture_[0] : sceneColor_);
    postShader_.SetInt("uBloom", 1);
    postShader_.SetFloat("uBloomStrength", postBloom_ > 0.0f && bloomTexture_[0] != 0 ? postBloom_ : 0.0f);
    postShader_.SetVec2("uInvResolution", 1.0f / static_cast<float>(frameWidth_ > 0 ? frameWidth_ : 1),
                        1.0f / static_cast<float>(frameHeight_ > 0 ? frameHeight_ : 1));
    postShader_.SetFloat("uExposure", postExposure_);
    postShader_.SetFloat("uVignette", postVignette_);
    postShader_.SetFloat("uSaturation", postSaturation_);
    postShader_.SetFloat("uContrast", postContrast_);
    postShader_.SetFloat("uGamma", 2.2f);
    postShader_.SetInt("uFxaa", postFxaa_ ? 1 : 0);
    postShader_.SetInt("uGrade", postGrade_ ? 1 : 0);
    // Cool shadows, warm highlights: the smallest colour decision that makes a
    // flat frame read as photographed rather than computed.
    postShader_.SetVec3("uGradeLift", Vec3(0.012f, 0.016f, 0.028f));
    postShader_.SetVec3("uGradeGain", Vec3(1.03f, 1.0f, 0.965f));
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glViewport(previousViewport[0], previousViewport[1], previousViewport[2], previousViewport[3]);
    if (postTimed_) {
        glFinish();
        const double endMs = NowMs();
        std::fprintf(stderr,
                     "nawah: post times: bright %.1f ms, blur %.1f ms, composite %.1f ms, chain %.1f ms "
                     "(%dx%d scene, %dx%d bloom)\n",
                     afterBright - startMs, afterBlur - afterBright, endMs - afterBlur, endMs - startMs,
                     sceneWidth_, sceneHeight_, bloomWidth_, bloomHeight_);
    }
}

} // namespace nawah
