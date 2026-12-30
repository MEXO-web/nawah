#pragma once
#include "Model.h"
#include "Shader.h"
#include "../math/Math.h"
#include "Camera.h"
#include "Environment.h"
#include "Water.h"

#include <vector>

namespace nawah {

// One sun. `direction` points from the world towards the light, which is the
// convention every shader here uses.
struct DirectionalLight {
    Vec3 direction = Vec3(-0.45f, -0.78f, -0.42f);
    Vec3 color = Vec3(1.0f, 0.96f, 0.88f);
    float intensity = 3.0f;
};

// The sky is the light: what the background looks like and what colour distant
// geometry fades into are the same values, so the horizon never shows a seam.
struct Sky {
    Vec3 zenith = Vec3(0.20f, 0.36f, 0.62f);
    Vec3 horizon = Vec3(0.72f, 0.78f, 0.86f);
    Vec3 ground = Vec3(0.16f, 0.15f, 0.14f);
    float fogDensity = 0.00016f;
    // How much of the sky colour a surface facing away from the sun still
    // receives, on a scene with no HDRI environment. The sun lights one side of
    // a building and the sky lights the rest; this is the sky's share, and it is
    // what decides whether a shadow reads as a shadow or as a pale smudge. Too
    // high and the shadow keeps almost all of the light it lost.
    float ambient = 0.40f;
    // An HDRI of a street is photographed from a real street, so its own
    // buildings sit at the horizon at their own scale. On an 11 m street that
    // backdrop dwarfs the row in front of it. The map still lights the scene;
    // this decides whether it is also the visible sky.
    bool envVisible = true;
};

// A per-material surface tweak, named in the scene. Photographed ground maps
// repeat at whatever size the photographer's tile was, and that repeat is what
// the eye catches, so the map is sampled twice at different scales with the
// second rotated, tinted down to a real road's darkness and given a roughness
// floor. It applies to the material whose name contains `nameMatch`.
struct MaterialDetail {
    bool enabled = false;
    std::string nameMatch = "asphalt";
    float repeatMetres = 7.0f;      // one texture repeat every N metres
    float rotationRadians = 0.45f;  // the angle of the second sample
    float secondScale = 0.37f;      // its scale relative to the first
    Vec3 tint = Vec3(0.62f, 0.61f, 0.59f);
    float roughnessFloor = 0.55f;

    // Wear: tonal variation along the road, repair patches, wheel tracks.
    float toneScaleMetres = 55.0f;
    float toneAmount = 0.12f;
    float patchAmount = 1.0f;
    float trackOffsetMetres = 1.75f;   // centre of each lane
    float trackWidthMetres = 0.40f;
};

// Owns the GPU side of a frame: the programs, the shadow map, the clear, the
// draw loop. It knows nothing about input or time.
class Renderer {
public:
    struct Stats {
        int drawCalls = 0;
        int triangles = 0;
        // Where the frame actually goes. One total is not enough to tell a
        // draw-call problem from a fill problem, and the two want opposite
        // fixes: batch the calls, or draw fewer pixels.
        int mainDraws = 0;
        int mainTriangles = 0;
        int shadowDraws = 0;
        int shadowTriangles = 0;
        int skyDraws = 0;
        int aoPasses = 0;
        int distantDraws = 0;   // draws that used the decimated level
        int culledDraws = 0;    // draws skipped because the model was too far to matter
    };

    Renderer() : emptyVao_(0), shadowFramebuffer_(0), shadowTexture_(0), shadowSize_(0),
                 shadowTexelWorld_(1.0f), probeFramebuffer_(0), probeTexture_(0), probeColor_(0), probeDepth_(0),
                 probeSize_(0), probeMips_(0), inProbe_(false), ready_(false) {}
    ~Renderer();

    bool Init();
    void Shutdown();

    void BeginFrame(int width, int height);
    void DrawSky(const Camera& camera, const Sky& sky, const DirectionalLight& light);

    // The shadow pass and the camera pass together: they share the light matrix
    // and neither is worth much alone.
    void DrawModels(const std::vector<Model*>& models, const Camera& camera, const DirectionalLight& light,
                    const Sky& sky, const Vec3& boundsMin, const Vec3& boundsMax);

    // Capture the street into the reflection cube from one point, once. Six
    // faces of the built scene, lit by the sky, so a shopfront pane reflects the
    // street it stands in instead of an empty sky. Done at startup because the
    // camera moves and the street does not.
    void RenderProbe(const std::vector<Model*>& models, const Vec3& origin, const DirectionalLight& light,
                     const Sky& sky, const Vec3& boundsMin, const Vec3& boundsMax);
    void EndFrame();

    const Stats& GetStats() const { return stats_; }

    // The sky as light. Without one the shader falls back to a hemisphere
    // ambient; with one, ambient colour comes from the image.
    void SetEnvironment(const Environment& environment) { environment_ = environment; }
    void SetEnvironmentIntensity(float intensity) { environmentIntensity_ = intensity; }

    // A scene turns water on and gives it its numbers; the surface itself is
    // engine code, drawn after the opaque pass because it reads their depth.
    void SetWater(const WaterSettings& settings) { water_.SetSettings(settings); }
    const WaterSettings& GetWater() const { return water_.Settings(); }
    void SetTime(double seconds) { water_.SetTime(seconds); }

    void SetMaterialDetail(const MaterialDetail& detail) { materialDetail_ = detail; }
    const MaterialDetail& GetMaterialDetail() const { return materialDetail_; }
    // Distance LOD thresholds as a multiple of each model's own radius, so the
    // swap distance comes from how big the model is, not from one number chosen
    // for the whole scene. A model swaps to its decimated level past `near` and
    // is dropped entirely past `far`.
    void SetLodScales(float nearScale, float farScale) {
        lodNearScale_ = nearScale > 0.0f ? nearScale : lodNearScale_;
        lodFarScale_ = farScale > lodNearScale_ ? farScale : lodNearScale_ * 3.0f;
    }
    float LodNearScale() const { return lodNearScale_; }
    float LodFarScale() const { return lodFarScale_; }
    int ShadowMapSize() const { return shadowSize_; }
    // How much of the ambient light the occlusion term is allowed to remove.
    void SetAmbientOcclusion(float strength) { aoStrength_ = strength < 0.0f ? 0.0f : (strength > 1.0f ? 1.0f : strength); }

    // Ambient occlusion is a function of the camera and of where the geometry is,
    // and nothing else. A host that moves a node says so here; a host that moves
    // the camera is caught by the key. Everything else is a reuse.
    void BumpGeometryGeneration() { ++geometryGeneration_; }
    int AmbientOcclusionRebuilds() const { return aoRebuilds_; }
    int AmbientOcclusionReuses() const { return aoReuses_; }

private:
    bool InitShadowMap(int size);
    // Ambient occlusion from the depth buffer. A surface that cannot see much
    // of the sky is a surface the sky does not light, and that is the whole
    // point: it darkens the ambient term only, so the sun still reaches into a
    // corner the sky cannot. It is built from a depth prepass at half the
    // frame's resolution and applied during the main pass.
    bool InitAmbientOcclusion(int width, int height);
    void BuildAmbientOcclusion(const std::vector<Model*>& models, const Mat4& viewProjection, const Vec3& eye,
                               const Vec3& forward, const DirectionalLight& light, const Vec3& boundsMin,
                               const Vec3& boundsMax);
    bool InitProbe(int size);
    // The frame as a whole: a half-float scene target, the bloom that reads its
    // highlights, and one composite that puts the picture on the platform's
    // framebuffer through a filmic curve.
    bool InitPost();
    bool EnsureSceneTarget(int width, int height);
    bool EnsureBloomTarget(int width, int height);
    void RunPost();
    void RenderShadowMap(const std::vector<Model*>& models, const Vec3& viewer, const DirectionalLight& light,
                         const Vec3& boundsMin, const Vec3& boundsMax);
    // The draw loop with the camera taken out of it: a view-projection and an
    // eye point, which is what a cube face needs and what Camera cannot express
    // for a straight-up or straight-down view.
    void DrawModelsWithViewProjection(const std::vector<Model*>& models, const Mat4& viewProjection, const Vec3& eye,
                                      const Vec3& forward, const DirectionalLight& light, const Sky& sky,
                                      const Vec3& boundsMin, const Vec3& boundsMax, bool shadowPass);
    void DrawSkyWithViewProjection(const Mat4& viewProjection, const Vec3& eye, const Sky& sky,
                                   const DirectionalLight& light);
    int LevelFor(const Model& model, const Vec3& center, const Vec3& eye, float worldScale) const;

    Shader meshShader_;
    Shader skyShader_;
    Shader shadowShader_;
    Shader depthShader_;
    GLuint emptyVao_;
    GLuint shadowFramebuffer_;
    GLuint shadowTexture_;
    GLuint aoFramebuffer_ = 0;
    GLuint aoDepthTexture_ = 0;
    GLuint aoTexture_ = 0;
    int aoWidth_ = 0;
    int aoHeight_ = 0;

    // The key the cached occlusion buffer was built from. The transform
    // generation is the part that makes this correct rather than hopeful: a node
    // that moves without the camera moving still has to rebuild.
    struct AmbientOcclusionKey {
        float eye[3] = {0.0f, 0.0f, 0.0f};
        float forward[3] = {0.0f, 0.0f, -1.0f};
        int width = 0;
        int height = 0;
        unsigned long long generation = 0;
        bool operator==(const AmbientOcclusionKey& other) const;
    };
    AmbientOcclusionKey aoKey_;
    bool aoKeyValid_ = false;
    // How far the camera may move, and how far it may turn, before the
    // occlusion is rebuilt. Occlusion is a low-frequency term - the sky being
    // blocked by a wall, not a highlight that follows the eye - so rebuilding
    // it per frame bought nothing and cost a depth pass, a readback and a CPU
    // loop every frame the camera moved at all.
    float aoMoveMetres_ = 1.5f;
    float aoTurnDegrees_ = 4.0f;
    unsigned long long geometryGeneration_ = 0;
    int aoRebuilds_ = 0;
    int aoReuses_ = 0;
    bool aoReuseReported_ = false;
    bool aoReady_ = false;
    float aoStrength_ = 0.85f;
    GLuint probeFramebuffer_;
    GLuint probeTexture_;
    GLuint probeColor_;
    GLuint probeDepth_;
    int probeSize_;
    int probeMips_;
    bool inProbe_;
    int shadowSize_;
    Mat4 lightViewProjection_;
    float shadowTexelWorld_;
    WaterSurface water_;
    MaterialDetail materialDetail_;
    int frameWidth_ = 0;
    int frameHeight_ = 0;
    Environment environment_;
    float environmentIntensity_ = 1.0f;
    float lodNearScale_ = 6.0f;
    float lodFarScale_ = 20.0f;
    // Floors in metres, so a small prop is not culled a few paces away.
    float lodNearMetres_ = 40.0f;
    float lodFarMetres_ = 220.0f;
    bool ready_;
    // The shadow map is a second copy of the whole draw list. It only has to be
    // redrawn when the shadow volume or the light actually moved.
    Vec3 shadowCenter_;
    Vec3 shadowLight_;
    bool shadowValid_ = false;
    // The generation the shadow map was drawn from. A piece placed while the
    // camera holds still changes the geometry but not the centre or the light,
    // and the map used to be kept: the new piece stood there casting nothing.
    int shadowGeneration_ = -1;
    // How many times the map has actually been redrawn, and how many frames
    // reused it. The two numbers together are the proof of which behaviour the
    // frame loop has, which a draw count in the pass summary cannot show.
    int shadowRebuilds_ = 0;
    int shadowReuses_ = 0;
    Stats stats_;
    // Post chain. Every object here is created on demand and freed in Shutdown;
    // a device that cannot hold the targets turns the chain off and the frame
    // is drawn exactly as it was before.
    Shader brightShader_;
    Shader blurShader_;
    Shader postShader_;
    GLuint sceneFramebuffer_ = 0;
    GLuint sceneColor_ = 0;
    GLuint sceneDepth_ = 0;
    int sceneWidth_ = 0;
    int sceneHeight_ = 0;
    bool sceneHdr_ = true;
    GLuint bloomFramebuffer_ = 0;
    GLuint bloomTexture_[2] = {0, 0};
    int bloomWidth_ = 0;
    int bloomHeight_ = 0;
    GLint targetFramebuffer_ = 0;
    bool postReady_ = false;
    bool postEnabled_ = true;
    bool postTimed_ = false;
    bool postFxaa_ = true;
    bool postGrade_ = true;
    float postExposure_ = 1.10f;
    float postBloom_ = 0.80f;
    float postVignette_ = 0.30f;
    float postSaturation_ = 1.12f;
    float postContrast_ = 1.05f;
};

} // namespace nawah
