#pragma once
// A water surface: one plane, its own material, and the ripples it needs.
//
// It is engine functionality, not a scene: a scene turns it on and sets its
// height, size, wave strength and speed, and every scene that asks for it gets
// the same material. The ripples are generated here at load time from a fixed
// set of directional waves rather than read from a texture, because a tileable
// water normal map is not something the asset library has, and a fixed seed
// means two runs of the same build produce the same sea.
//
// What the material does, in order: two scrolling copies of the ripple map
// blended into one normal, a reflection sampled from the environment cube, a
// Fresnel term between the water body colour and that reflection, a depth term
// that darkens the water as the ground below it drops away (read from a copy of
// the scene depth), and a tight specular glint from the sun.

#include <GLES3/gl3.h>

#include "Shader.h"
#include "Camera.h"
#include "Environment.h"

namespace nawah {

struct WaterSettings {
    bool enabled = false;
    float level = 0.0f;        // world y of the surface
    float size = 400.0f;       // metres across, centred on the scene
    float waveStrength = 1.0f; // how far the ripples bend the normal
    float speed = 1.0f;        // ripple scroll speed multiplier
    Vec3 shallowColor = Vec3(0.07f, 0.26f, 0.28f);
    Vec3 deepColor = Vec3(0.008f, 0.035f, 0.075f);
};

class WaterSurface {
public:
    WaterSurface() : vao_(0), vbo_(0), normalTexture_(0), depthTexture_(0), depthWidth_(0), depthHeight_(0), time_(0.0) {}
    ~WaterSurface();

    bool Init();
    void Shutdown();

    void SetSettings(const WaterSettings& settings) { settings_ = settings; }
    const WaterSettings& Settings() const { return settings_; }
    bool Enabled() const { return settings_.enabled; }

    void SetTime(double seconds) { time_ = seconds; }

    // Draws the surface into the frame that is already there: it reads the depth
    // the opaque pass left behind, so it has to run after it.
    void Draw(const Camera& camera, const Vec3& sunDirection, const Vec3& sunColor, const Vec3& skyHorizon,
              const Environment& environment, float environmentIntensity, const Vec3& center, int width, int height);

private:
    bool BuildPlane();
    bool BuildRipples();
    bool CopySceneDepth(int width, int height);

    Shader shader_;
    GLuint vao_;
    GLuint vbo_;
    GLuint normalTexture_;
    GLuint depthTexture_;
    int depthWidth_;
    int depthHeight_;
    WaterSettings settings_;
    double time_;
};

} // namespace nawah
