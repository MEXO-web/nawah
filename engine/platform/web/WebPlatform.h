#pragma once
#include "../Platform.h"

namespace nawah {

// Browser implementation: an Emscripten canvas with a WebGL2 context.
// WebGL2 is the browser's OpenGL ES 3, so the renderer and the scene need no
// changes at all: the same GLES3 calls, the same GLSL ES 3.00 shaders.
class WebPlatform : public Platform {
public:
    WebPlatform();

    bool Init() override;
    void Shutdown() override;
    bool PumpEvents() override;
    void SwapBuffers() override;

    int Width() const override { return width_; }
    int Height() const override { return height_; }
    double TimeSeconds() const override;

private:
    void ReadCanvasSize();

    int width_;
    int height_;
};

} // namespace nawah
