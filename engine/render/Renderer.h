#pragma once
#include "Shader.h"
#include "Mesh.h"
#include "../math/Math.h"

namespace nawah {

// Owns the GPU side of a frame: the shader program, the cube mesh, the clear.
// It knows nothing about time, input, or what is being drawn beyond "a cube".
class Renderer {
public:
    Renderer() : ready_(false) {}
    ~Renderer();

    bool Init();
    void Shutdown();

    void BeginFrame(int width, int height);
    void DrawCube(const Mat4& modelViewProjection);
    void EndFrame();

private:
    Shader shader_;
    Mesh cube_;
    bool ready_;
};

} // namespace nawah
