#include "Renderer.h"
#include <cstdio>

namespace nawah {

namespace {

// GLSL ES 3.00: the first version worth writing an engine on.
const char* kVertexShader = R"(#version 300 es
in vec3 aPos;
in vec3 aColor;
uniform mat4 uMvp;
out vec3 vColor;
void main() {
    vColor = aColor;
    gl_Position = uMvp * vec4(aPos, 1.0);
}
)";

const char* kFragmentShader = R"(#version 300 es
precision mediump float;
in vec3 vColor;
out vec4 fragColor;
void main() {
    fragColor = vec4(vColor, 1.0);
}
)";

// A unit cube, one colour per face, so the rotation is readable.
// 24 vertices rather than 8 because each face needs its own colour.
const float kCubeVertices[] = {
    // front  (+Z) red
    -0.5f, -0.5f,  0.5f,  1.00f, 0.35f, 0.30f,
     0.5f, -0.5f,  0.5f,  1.00f, 0.35f, 0.30f,
     0.5f,  0.5f,  0.5f,  1.00f, 0.35f, 0.30f,
    -0.5f,  0.5f,  0.5f,  1.00f, 0.35f, 0.30f,
    // back   (-Z) green
    -0.5f, -0.5f, -0.5f,  0.30f, 0.85f, 0.40f,
     0.5f, -0.5f, -0.5f,  0.30f, 0.85f, 0.40f,
     0.5f,  0.5f, -0.5f,  0.30f, 0.85f, 0.40f,
    -0.5f,  0.5f, -0.5f,  0.30f, 0.85f, 0.40f,
    // right  (+X) blue
     0.5f, -0.5f,  0.5f,  0.30f, 0.55f, 1.00f,
     0.5f, -0.5f, -0.5f,  0.30f, 0.55f, 1.00f,
     0.5f,  0.5f, -0.5f,  0.30f, 0.55f, 1.00f,
     0.5f,  0.5f,  0.5f,  0.30f, 0.55f, 1.00f,
    // left   (-X) yellow
    -0.5f, -0.5f, -0.5f,  1.00f, 0.85f, 0.30f,
    -0.5f, -0.5f,  0.5f,  1.00f, 0.85f, 0.30f,
    -0.5f,  0.5f,  0.5f,  1.00f, 0.85f, 0.30f,
    -0.5f,  0.5f, -0.5f,  1.00f, 0.85f, 0.30f,
    // top    (+Y) magenta
    -0.5f,  0.5f,  0.5f,  0.90f, 0.40f, 0.85f,
     0.5f,  0.5f,  0.5f,  0.90f, 0.40f, 0.85f,
     0.5f,  0.5f, -0.5f,  0.90f, 0.40f, 0.85f,
    -0.5f,  0.5f, -0.5f,  0.90f, 0.40f, 0.85f,
    // bottom (-Y) cyan
    -0.5f, -0.5f, -0.5f,  0.35f, 0.85f, 0.85f,
     0.5f, -0.5f, -0.5f,  0.35f, 0.85f, 0.85f,
     0.5f, -0.5f,  0.5f,  0.35f, 0.85f, 0.85f,
    -0.5f, -0.5f,  0.5f,  0.35f, 0.85f, 0.85f,
};

const unsigned short kCubeIndices[] = {
     0,  1,  2,   0,  2,  3,   // front
     4,  5,  6,   4,  6,  7,   // back
     8,  9, 10,   8, 10, 11,   // right
    12, 13, 14,  12, 14, 15,   // left
    16, 17, 18,  16, 18, 19,   // top
    20, 21, 22,  20, 22, 23    // bottom
};

} // namespace

Renderer::~Renderer() { Shutdown(); }

bool Renderer::Init() {
    if (!shader_.Build(kVertexShader, kFragmentShader)) {
        std::fprintf(stderr, "renderer: shader build failed\n");
        return false;
    }
    if (!cube_.Upload(kCubeVertices, 24, kCubeIndices, 36)) {
        std::fprintf(stderr, "renderer: cube upload failed\n");
        return false;
    }
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    ready_ = true;
    return true;
}

void Renderer::Shutdown() {
    if (!ready_) return;
    cube_.Destroy();
    shader_.Destroy();
    ready_ = false;
}

void Renderer::BeginFrame(int width, int height) {
    glViewport(0, 0, width, height);
    glClearColor(0.08f, 0.09f, 0.11f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::DrawCube(const Mat4& modelViewProjection) {
    shader_.Use();
    shader_.SetMat4("uMvp", modelViewProjection);
    cube_.Draw();
}

void Renderer::EndFrame() {
    glUseProgram(0);
}

} // namespace nawah
