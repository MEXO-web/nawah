#pragma once
#include <vector>

#include "../Platform.h"

namespace nawah {

// Windows desktop: a Win32 window, and an OpenGL ES 3 context from ANGLE.
//
// ANGLE is why this layer is thin. Every shader in the renderer is "#version 300
// es" and every GL call is GL ES 3, and Windows ships no GL ES driver of its
// own: ANGLE translates those calls onto Direct3D 11, so the renderer, the
// scene format and the shaders are the same bytes the web build runs. Nothing
// above this file knows the target is Windows.
//
// The program is console-subsystem on purpose. The engine reports what it loaded
// and what it could not on stderr, and on a machine nobody is watching that
// report is the only way to tell a missing model from a broken shader.
//
// Environment:
//   NAWAH_WIDTH, NAWAH_HEIGHT   client size in pixels (default 1280x720)
//   NAWAH_MSAA                  samples per pixel, 0 for none (default 4)
//   NAWAH_ANGLE_WARP            1 forces ANGLE's software D3D11 device
//   NAWAH_SCENE                 the scene to open; read by the engine, not here
// A .nawah path on the command line is the scene, and wins over NAWAH_SCENE.
class WindowsPlatform : public Platform {
public:
    WindowsPlatform();
    ~WindowsPlatform() override;

    bool Init() override;
    void Shutdown() override;
    bool PumpEvents() override;
    void SwapBuffers() override;

    int Width() const override { return width_; }
    int Height() const override { return height_; }
    double TimeSeconds() const override;
    bool LoadFile(const char* path, std::vector<unsigned char>* out) override;

    // A look delta is what happened since the last frame, not a state. It is
    // handed out once and cleared, or the camera keeps turning after the mouse
    // has stopped and stays turned after one recentre.
    const Input& GetInput() const override;

    // The window procedure is a plain C function and reaches the instance
    // through GWLP_USERDATA, so these are public rather than private.
    void OnClose();
    void OnResize(int width, int height);
    void OnKey(int virtualKey, bool down);
    void OnMouseMove(int x, int y);
    void OnMouseButton(bool down);
    void OnFocusLost();

private:
    bool CreateWindowForClient(int width, int height);
    bool CreateContext(bool warp);
    void ReleaseContext();
    void ApplySceneFromCommandLine();

    void* instance_;   // HINSTANCE
    void* window_;     // HWND
    void* display_;    // EGLDisplay
    void* surface_;    // EGLSurface
    void* context_;    // EGLContext

    int width_;
    int height_;
    bool running_;
    bool looking_;     // the left button is held: the mouse turns the camera
    int lastMouseX_;
    int lastMouseY_;

    bool keyForward_;
    bool keyBack_;
    bool keyLeft_;
    bool keyRight_;
    bool keyUp_;
    bool keyDown_;
    bool keySprint_;

    mutable Input input_;
    mutable Input frameInput_;
};

} // namespace nawah
