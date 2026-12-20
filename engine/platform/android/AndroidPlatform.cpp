#include "AndroidPlatform.h"
#include "../Platform.h"

#include <android/asset_manager.h>
#include <android/input.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <GLES3/gl3.h>
#include <time.h>

#define LOG_TAG "Nawah"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace nawah {

namespace {

// How far a finger has to travel, in pixels, for a drag to mean "walk forward":
// the same divisor the web build uses for its two-finger drag.
constexpr float kDragPerMetre = 0.06f;

float Clamp(float value, float low, float high) {
    return value < low ? low : (value > high ? high : value);
}

} // namespace

AndroidPlatform::AndroidPlatform(android_app* app)
    : app_(app), window_(nullptr),
      display_(EGL_NO_DISPLAY), surface_(EGL_NO_SURFACE), context_(EGL_NO_CONTEXT),
      assets_(nullptr), width_(0), height_(0),
      lastX_(0.0f), lastY_(0.0f), lastMiddleY_(0.0f), touches_(0) {}

AndroidPlatform::~AndroidPlatform() { Shutdown(); }

bool AndroidPlatform::Init() {
    if (app_ == nullptr) {
        LOGE("no android_app");
        return false;
    }

    // The asset manager is there as soon as the activity is, so it is taken
    // before anything that can fail: a build whose surface never comes up can
    // still be told why its files are unreadable.
    assets_ = app_->activity != nullptr ? app_->activity->assetManager : nullptr;
    if (assets_ == nullptr) {
        LOGE("no asset manager: the engine cannot read assets/");
    }

    // The window arrives through the event queue, so drain it until it is here.
    while (app_->window == nullptr) {
        if (!PumpEvents()) return false;
    }

    window_ = app_->window;
    if (!CreateContext()) return false;
    UpdateSize();
    LOGI("context ready, %dx%d", width_, height_);
    return true;
}

bool AndroidPlatform::CreateContext() {
    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_ == EGL_NO_DISPLAY) { LOGE("eglGetDisplay failed"); return false; }
    if (!eglInitialize(display_, nullptr, nullptr)) { LOGE("eglInitialize failed"); return false; }

    const EGLint configAttribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
        EGL_BLUE_SIZE,   8,
        EGL_GREEN_SIZE,  8,
        EGL_RED_SIZE,    8,
        EGL_DEPTH_SIZE,  24,
        EGL_NONE
    };
    EGLConfig config;
    EGLint numConfigs = 0;
    if (!eglChooseConfig(display_, configAttribs, &config, 1, &numConfigs) || numConfigs < 1) {
        LOGE("eglChooseConfig found no ES3 config");
        return false;
    }

    const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, contextAttribs);
    if (context_ == EGL_NO_CONTEXT) { LOGE("eglCreateContext failed"); return false; }

    surface_ = eglCreateWindowSurface(display_, config, window_, nullptr);
    if (surface_ == EGL_NO_SURFACE) { LOGE("eglCreateWindowSurface failed"); return false; }

    if (!eglMakeCurrent(display_, surface_, surface_, context_)) {
        LOGE("eglMakeCurrent failed");
        return false;
    }
    return true;
}

void AndroidPlatform::DestroyContext() {
    if (display_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
        eglTerminate(display_);
    }
    display_ = EGL_NO_DISPLAY;
    surface_ = EGL_NO_SURFACE;
    context_ = EGL_NO_CONTEXT;
}

void AndroidPlatform::UpdateSize() {
    width_  = ANativeWindow_getWidth(window_);
    height_ = ANativeWindow_getHeight(window_);
}

void AndroidPlatform::HandleCommand(int32_t cmd) {
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app_->window != nullptr && context_ == EGL_NO_CONTEXT) {
                window_ = app_->window;
                CreateContext();
                UpdateSize();
            }
            break;
        case APP_CMD_TERM_WINDOW:
            DestroyContext();
            window_ = nullptr;
            break;
        // A rotation or a keyboard sliding in changes the surface without a new
        // window, and the viewport has to follow it or every frame is drawn at
        // the old size.
        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONFIG_CHANGED:
            if (window_ != nullptr) UpdateSize();
            break;
        default:
            break;
    }
}

void AndroidPlatform::HandleInput(AInputEvent* event) {
    if (event == nullptr) return;
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) return;

    const int32_t action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
    const size_t pointers = AMotionEvent_getPointerCount(event);

    switch (action) {
        case AMOTION_EVENT_ACTION_DOWN: {
            touches_ = 1;
            lastX_ = AMotionEvent_getX(event, 0);
            lastY_ = AMotionEvent_getY(event, 0);
            break;
        }
        case AMOTION_EVENT_ACTION_POINTER_DOWN: {
            // The second finger starts driving; the look delta stops until one
            // finger is left again, so the camera does not jump as the hand
            // changes shape.
            touches_ = static_cast<int>(pointers);
            if (pointers >= 2) {
                lastMiddleY_ = (AMotionEvent_getY(event, 0) + AMotionEvent_getY(event, 1)) * 0.5f;
                input_.moveForward = 0.0f;
            }
            break;
        }
        case AMOTION_EVENT_ACTION_MOVE: {
            if (pointers >= 2) {
                const float middleY = (AMotionEvent_getY(event, 0) + AMotionEvent_getY(event, 1)) * 0.5f;
                const float delta = middleY - lastMiddleY_;
                lastMiddleY_ = middleY;
                input_.moveForward = Clamp(-delta * kDragPerMetre, -1.0f, 1.0f);
            } else if (pointers == 1) {
                const float x = AMotionEvent_getX(event, 0);
                const float y = AMotionEvent_getY(event, 0);
                input_.lookDeltaX += x - lastX_;
                input_.lookDeltaY += y - lastY_;
                lastX_ = x;
                lastY_ = y;
            }
            break;
        }
        case AMOTION_EVENT_ACTION_POINTER_UP: {
            // One finger of two lifted: walking stops there and then, and the
            // finger still down takes over the look from where it is, so the
            // camera does not spin with the gap left behind.
            input_.moveForward = 0.0f;
            const int index = (AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK)
                              >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
            const int remaining = static_cast<int>(pointers) - 1;
            if (remaining == 1) {
                const size_t other = (index == 0) ? 1 : 0;
                lastX_ = AMotionEvent_getX(event, other);
                lastY_ = AMotionEvent_getY(event, other);
            }
            touches_ = remaining;
            break;
        }
        case AMOTION_EVENT_ACTION_UP:
        case AMOTION_EVENT_ACTION_CANCEL: {
            input_.moveForward = 0.0f;
            touches_ = 0;
            break;
        }
        default:
            break;
    }
}

const Input& AndroidPlatform::GetInput() const {
    frameInput_ = input_;
    input_.lookDeltaX = 0.0f;
    input_.lookDeltaY = 0.0f;
    input_.recenter = false;
    return frameInput_;
}

bool AndroidPlatform::PumpEvents() {
    if (app_ == nullptr) return false;

    // The glue calls these two for every command and every input event; without
    // them the window never reaches the platform and the touch screen is dead.
    app_->userData = this;
    app_->onAppCmd = [](android_app* app, int32_t cmd) {
        static_cast<AndroidPlatform*>(app->userData)->HandleCommand(cmd);
    };
    app_->onInputEvent = [](android_app* app, AInputEvent* event) -> int32_t {
        static_cast<AndroidPlatform*>(app->userData)->HandleInput(event);
        return 1;
    };

    int events = 0;
    android_poll_source* source = nullptr;
    while (ALooper_pollOnce(0, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
        if (source != nullptr) source->process(app_, source);
        if (app_->destroyRequested != 0) return false;
    }
    return app_->destroyRequested == 0;
}

void AndroidPlatform::SwapBuffers() {
    if (display_ != EGL_NO_DISPLAY && surface_ != EGL_NO_SURFACE)
        eglSwapBuffers(display_, surface_);
}

void AndroidPlatform::Shutdown() {
    DestroyContext();
    app_ = nullptr;
    assets_ = nullptr;
}

double AndroidPlatform::TimeSeconds() const {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

bool AndroidPlatform::LoadFile(const char* path, std::vector<unsigned char>* out) {
    if (path == nullptr || out == nullptr) return false;
    if (assets_ == nullptr) {
        LOGE("cannot read '%s': no asset manager", path);
        return false;
    }

    // The scene names its files the way every other platform names them, so a
    // path may arrive with or without the assets/ prefix.
    const char* name = path;
    if (std::strncmp(name, "assets/", 7) == 0) name += 7;

    AAsset* asset = AAssetManager_open(assets_, name, AASSET_MODE_BUFFER);
    if (asset == nullptr) {
        // Only a file that is really not there reaches this line.
        LOGE("cannot read '%s': no such asset", name);
        return false;
    }

    const off64_t length = AAsset_getLength64(asset);
    if (length <= 0) {
        AAsset_close(asset);
        out->clear();
        return true;
    }
    out->resize(static_cast<size_t>(length));
    const int read = AAsset_read(asset, out->data(), static_cast<size_t>(length));
    AAsset_close(asset);
    if (read != static_cast<int>(length)) {
        LOGE("'%s': read %d of %lld bytes", name, read, static_cast<long long>(length));
        out->clear();
        return false;
    }
    return true;
}

} // namespace nawah

// The Android entry point. android_native_app_glue starts a thread and calls this.
void android_main(struct android_app* app) {
    nawah::AndroidPlatform platform(app);
    RunEngine(platform);
}
