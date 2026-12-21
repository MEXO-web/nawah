#pragma once
#include "../Platform.h"
#include <EGL/egl.h>
#include <atomic>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

struct android_app;
struct ANativeWindow;
struct AInputEvent;

namespace nawah {

// Android implementation: an EGL window surface over the native window that the
// activity hands us, an OpenGL ES 3 context on it, files read out of the APK's
// assets, and key and touch events turned into the same Input the browser fills.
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

    // The engine asks for "scenes/street-real.nawah" and "scenes/street/x.glb",
    // paths relative to the repo root. The APK carries the same tree under its
    // assets, so the path is the asset name.
    bool LoadFile(const char* path, std::vector<unsigned char>* out) override;

    // What the player wants this frame: keys and the touch screen folded into the
    // numbers the engine reads. Look deltas are handed out once and cleared,
    // exactly as the web layer does it.
    const Input& GetInput() const override;

    // Called by the app's callbacks for every command and every input event.
    void HandleCommand(int32_t cmd);
    void HandleInputEvent(AInputEvent* event);

    // A phone with no adb has no logcat to read, so a failure that would leave a
    // black screen says so out loud instead: an Android toast with the reason.
    // The first failure wins; the rest stay in the log.
    void NoteFailure(const char* format, ...);
    void WriteLastError(const char* message);
    const std::string& LastFailure() const { return lastFailure_; }

    // True until the first frame is swapped, so a slow load can say so.
    bool Loading() const { return loading_; }

    // Is this file inside the APK? Used to refuse a scene choice this build does
    // not carry, rather than opening it and drawing nothing.
    bool HasAsset(const char* path) const;
    int FilesRead() const { return filesRead_; }

private:
    bool CreateContext();
    void DestroyContext();
    void ReleaseSurface();
    bool CreateSurfaceForExistingContext();
    void UpdateSize();
    void ClearHeldInput();
    void HandleKey(int32_t action, int32_t keyCode);
    void HandleTouch(AInputEvent* event);

    android_app* app_;
    ANativeWindow* window_;
    EGLDisplay display_;
    EGLSurface surface_;
    EGLContext context_;
    int width_;
    int height_;

    // Input state. Only touched on the engine thread: the app's callbacks run
    // from PumpEvents, which is the same thread that draws.
    mutable Input input_;
    mutable Input frameInput_;
    std::set<int32_t> heldKeys_;

    // Touch: one finger looks, two fingers walk, as on the page.
    int32_t touchPointers_;
    float lastTouchX_;
    float lastTouchY_;
    float lastMiddleY_;
    float touchLookX_;
    float touchLookY_;
    mutable float touchForward_;

    std::string lastFailure_;
    std::atomic<int> filesRead_{0};
    std::atomic<bool> loading_{true};
    std::atomic<bool> paused_{false};
};

} // namespace nawah
