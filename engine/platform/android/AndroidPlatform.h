#pragma once
#include "../Platform.h"
#include <EGL/egl.h>
#include <cstdint>

struct android_app;
struct ANativeWindow;

namespace nawah {

// Android implementation: an EGL window surface over the native window that the
// activity hands us, and an OpenGL ES 3 context on it.
class AndroidPlatform : public Platform {
public:
    explicit AndroidPlatform(android_app* app);
    ~AndroidPlatform() override;

    bool Init() override;
    void Shutdown() override;
    bool PumpEvents() override;
    void SwapBuffers() override;

    int Width() const override { return width_; }
    int Height() const override { return height_; }
    double TimeSeconds() const override;

private:
    bool CreateContext();
    void DestroyContext();
    void HandleCommand(int32_t cmd);
    void UpdateSize();

    android_app* app_;
    ANativeWindow* window_;
    EGLDisplay display_;
    EGLSurface surface_;
    EGLContext context_;
    int width_;
    int height_;
};

} // namespace nawah
