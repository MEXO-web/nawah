#pragma once
#include "Model.h"
#include "Shader.h"
#include "../math/Math.h"
#include "Camera.h"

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
};

// Owns the GPU side of a frame: the programs, the clear, the draw loop. It knows
// nothing about input or time.
class Renderer {
public:
    struct Stats {
        int drawCalls = 0;
        int triangles = 0;
    };

    Renderer() : emptyVao_(0), ready_(false) {}
    ~Renderer();

    bool Init();
    void Shutdown();

    void BeginFrame(int width, int height);
    void DrawSky(const Camera& camera, const Sky& sky, const DirectionalLight& light);
    void DrawModel(const Model& model, const Camera& camera, const DirectionalLight& light, const Sky& sky);
    void EndFrame();

    const Stats& GetStats() const { return stats_; }

private:
    Shader meshShader_;
    Shader skyShader_;
    GLuint emptyVao_;
    bool ready_;
    Stats stats_;
};

} // namespace nawah
