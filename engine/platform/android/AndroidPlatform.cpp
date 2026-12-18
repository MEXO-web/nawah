#include "AndroidPlatform.h"
#include "../Platform.h"

#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <GLES3/gl3.h>
#include <time.h>

#define LOG_TAG "Nawah"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace nawah {

AndroidPlatform::AndroidPlatform(android_app* app)
    : app_(app), window_(nullptr),
      display_(EGL_NO_DISPLAY), surface_(EGL_NO_SURFACE), context_(EGL_NO_CONTEXT),
      width_(0), height_(0) {}

AndroidPlatform::~AndroidPlatform() { Shutdown(); }

bool AndroidPlatform::Init() {
    if (app_ == nullptr) {
        LOGE("no android_app");
        return false;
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
        default:
            break;
    }
}

bool AndroidPlatform::PumpEvents() {
    if (app_ == nullptr) return false;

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
}

double AndroidPlatform::TimeSeconds() const {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

} // namespace nawah

// The Android entry point. android_native_app_glue starts a thread and calls this.
void android_main(struct android_app* app) {
    nawah::AndroidPlatform platform(app);
    RunEngine(platform);
}
