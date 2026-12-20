#pragma once
#include <string>

#include <emscripten/html5.h>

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

    bool LoadFile(const char* path, std::vector<unsigned char>* out) override;
    // Look deltas and the recentre flag are events, not states: they describe what
    // happened since the last frame. Handing them out without clearing them makes
    // the camera keep turning after the mouse stops, and pins it to the scene's
    // position forever after one recentre.
    const Input& GetInput() const override;

    // Called from the page's own event listeners (see shell.html). Keeping the
    // DOM work in the page and the state here means the input rules live in one
    // place per language instead of being split across both.
    void PushLook(float deltaX, float deltaY);
    void PushMove(float forward, float right, float up, bool sprint);
    void PushRecenter();

private:
    void ResizeIfNeeded();

    int width_;
    int height_;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_;
    mutable Input input_;
    mutable Input frameInput_;
};

} // namespace nawah
