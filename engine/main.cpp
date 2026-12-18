#include <cstdio>

#include "platform/Platform.h"
#include "render/Camera.h"
#include "render/Renderer.h"
#include "scene/Scene.h"

// The frame loop. It owns nothing: the platform supplies time and a surface, the
// renderer draws, the scene decides what moves. Everything else grows from here.
int RunEngine(nawah::Platform& platform) {
    if (!platform.Init()) {
        std::fprintf(stderr, "engine: platform init failed\n");
        return 1;
    }

    nawah::Renderer renderer;
    if (!renderer.Init()) {
        std::fprintf(stderr, "engine: renderer init failed\n");
        platform.Shutdown();
        return 1;
    }

    nawah::Camera camera;
    nawah::Scene scene;

    std::fprintf(stderr, "nawah: viewport %dx%d\n", platform.Width(), platform.Height());

    double previous = platform.TimeSeconds();

    while (platform.PumpEvents()) {
        const double now = platform.TimeSeconds();
        double dt = now - previous;
        previous = now;

        // A phone that was in the background can hand back a huge delta.
        // Clamping keeps the cube from spinning wildly on resume.
        if (dt > 0.1) dt = 0.1;

        scene.Update(dt);

        const int width = platform.Width();
        const int height = platform.Height();
        camera.SetAspect(height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f);

        renderer.BeginFrame(width, height);

        const nawah::Mat4 mvp = camera.Projection() * camera.View() * scene.CubeMatrix();
        renderer.DrawCube(mvp);

        renderer.EndFrame();
        platform.SwapBuffers();
    }

    renderer.Shutdown();
    platform.Shutdown();
    return 0;
}

#if !defined(__ANDROID__)
// Desktop entry point. It exists so the engine core can be compiled and checked
// without the Android toolchain. It has no window yet, so it exits immediately.
int main() {
    nawah::Platform* platform = nawah::CreatePlatform();
    const int result = RunEngine(*platform);
    delete platform;
    return result;
}
#endif
