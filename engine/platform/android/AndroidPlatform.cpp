#include "AndroidPlatform.h"
#include "../Platform.h"

#include <android/asset_manager.h>
#include <android/input.h>
#include <android/keycodes.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <GLES3/gl3.h>
#include <time.h>

#include <jni.h>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#define LOG_TAG "Nawah"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace nawah {

namespace {

// Two fingers dragged up or down walk. The number is the browser's own: the
// touch handler in shell.html turns a vertical drag into a forward axis with
// -dy * 0.06, so a finger on a phone and a finger on the page move the camera at
// the same speed.
constexpr float kTouchDragPerPixel = 0.06f;

float ClampAxis(float value) {
    if (value < -1.0f) return -1.0f;
    if (value > 1.0f) return 1.0f;
    return value;
}

// Calls a method on the activity that hosts this engine. JNI calls are only
// legal from a thread that is attached to the VM, and the engine thread the glue
// started is not, so it is attached here and detached again when it was not
// already. A missing method is a no-op, not a crash: the message is still in the
// log.
void CallActivity(const android_app* app, const char* method, const char* text) {
    if (app == nullptr || app->activity == nullptr || app->activity->vm == nullptr ||
        app->activity->clazz == nullptr || method == nullptr) {
        return;
    }
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
        attached = true;
    }
    if (env != nullptr) {
        jobject activity = app->activity->clazz;
        jclass cls = env->GetObjectClass(activity);
        if (cls != nullptr) {
            jmethodID id = env->GetMethodID(cls, method, "(Ljava/lang/String;)V");
            if (id != nullptr) {
                jstring arg = text != nullptr ? env->NewStringUTF(text) : nullptr;
                env->CallVoidMethod(activity, id, arg);
                if (arg != nullptr) env->DeleteLocalRef(arg);
            }
            if (env->ExceptionCheck()) env->ExceptionClear();
            env->DeleteLocalRef(cls);
        }
    }
    if (attached) vm->DetachCurrentThread();
}

// A toast is the only thing this layer can put on a phone's screen: the engine
// draws through the renderer, and a build that fails before the first frame has
// no renderer to draw with. Best effort: if the toast cannot be raised, the
// reason is still in logcat and in the log file.
void ShowToast(android_app* app, const char* message) {
    // A Toast built on a thread with no Looper throws, and a swallowed exception
    // looks exactly like a toast that never appeared. The activity has a UI
    // thread, so the toast is raised there instead.
    CallActivity(app, "showToast", message);
}

// What the app opens on: the editor's own floor, not a list of scenes and not
// the street. A project starts on a plain light surface to build on, so the
// scene the phone starts with is that surface.
constexpr const char* kDefaultScene = "scenes/empty.nawah";

} // namespace

AndroidPlatform::AndroidPlatform(android_app* app)
    : app_(app), window_(nullptr),
      display_(EGL_NO_DISPLAY), surface_(EGL_NO_SURFACE), context_(EGL_NO_CONTEXT),
      width_(0), height_(0),
      touchPointers_(0), lastTouchX_(0.0f), lastTouchY_(0.0f),
      lastMiddleY_(0.0f), touchLookX_(0.0f), touchLookY_(0.0f), touchForward_(0.0f) {}

AndroidPlatform::~AndroidPlatform() { Shutdown(); }

bool AndroidPlatform::Init() {
    if (app_ == nullptr) {
        LOGE("no android_app");
        return false;
    }

    // Files are the first thing the engine asks for, so say up front whether the
    // asset manager is there: without it every load fails and the reason is not
    // the scene.
    AAssetManager* assets = app_->activity != nullptr ? app_->activity->assetManager : nullptr;
    LOGI("asset manager: %s", assets != nullptr ? "ready" : "MISSING");
    if (assets == nullptr) NoteFailure("Nawah: no asset manager, nothing to load");

    // The window arrives through the event queue, so drain it until it is here.
    const double deadline = TimeSeconds() + 10.0;
    while (app_->window == nullptr) {
        if (!PumpEvents()) return false;
        if (TimeSeconds() > deadline) {
            NoteFailure("Nawah: no window after 10 seconds");
            return false;
        }
    }

    window_ = app_->window;
    // The command loop can already have made the context when the window arrived
    // (APP_CMD_INIT_WINDOW runs from PumpEvents above). Making a second one on the
    // same window is what fails: the first surface has connected the window's
    // buffer producer, and a second eglCreateWindowSurface on it comes back
    // EGL_BAD_ALLOC. So only make one if there is not one already.
    if (context_ == EGL_NO_CONTEXT && !CreateContext()) {
        return false;   // NoteFailure has already put the reason on the screen
    }
    UpdateSize();
    LOGI("context ready, %dx%d", width_, height_);
    return true;
}

bool AndroidPlatform::CreateContext() {
    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_ == EGL_NO_DISPLAY) { LOGE("eglGetDisplay failed"); return false; }
    EGLint major = 0, minor = 0;
    if (!eglInitialize(display_, &major, &minor)) {
        NoteFailure("Nawah: no EGL display (0x%x)", eglGetError());
        return false;
    }
    LOGI("EGL %d.%d", major, minor);

    // Not every config a driver advertises can actually back a window: a device
    // or an emulator's software renderer refuses some of them at
    // eglCreateWindowSurface with EGL_BAD_ALLOC, and which one fails is not the
    // same everywhere. So take the configs that are ES3 and window-capable and
    // use the first that gives both a surface and a context, logging the one
    // that worked and each one that did not.
    EGLint configCount = 0;
    if (!eglGetConfigs(display_, nullptr, 0, &configCount) || configCount < 1) {
        LOGE("eglGetConfigs found nothing: 0x%x", eglGetError());
        return false;
    }
    std::vector<EGLConfig> configs(static_cast<size_t>(configCount));
    eglGetConfigs(display_, configs.data(), configCount, &configCount);

    const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLint lastError = EGL_SUCCESS;
    int tried = 0;

    for (int pass = 0; pass < 3; ++pass) {
        // First pass prefers a depth buffer, which the renderer needs. Second
        // pass takes anything ES3 and window-capable, in case depth is what the
        // driver cannot allocate. Third pass takes any window-capable config at
        // all: a few drivers do not advertise EGL_OPENGL_ES3_BIT on the configs
        // they will happily make an ES3 context from, and asking for the context
        // is the real test.
        for (EGLint i = 0; i < configCount; ++i) {
            const EGLConfig config = configs[static_cast<size_t>(i)];

            EGLint renderable = 0, surfaceType = 0, depth = 0;
            EGLint red = 0, green = 0, blue = 0, visual = 0;
            eglGetConfigAttrib(display_, config, EGL_RENDERABLE_TYPE, &renderable);
            eglGetConfigAttrib(display_, config, EGL_SURFACE_TYPE, &surfaceType);
            eglGetConfigAttrib(display_, config, EGL_DEPTH_SIZE, &depth);
            eglGetConfigAttrib(display_, config, EGL_RED_SIZE, &red);
            eglGetConfigAttrib(display_, config, EGL_GREEN_SIZE, &green);
            eglGetConfigAttrib(display_, config, EGL_BLUE_SIZE, &blue);
            eglGetConfigAttrib(display_, config, EGL_NATIVE_VISUAL_ID, &visual);

            if ((surfaceType & EGL_WINDOW_BIT) == 0) continue;
            if (pass < 2 && (renderable & EGL_OPENGL_ES3_BIT) == 0) continue;
            if (pass == 0 && depth < 16) continue;

            ++tried;
            // The window's buffer format has to match the config the surface is
            // made from, or the surface is refused with EGL_BAD_MATCH.
            if (visual != 0) ANativeWindow_setBuffersGeometry(window_, 0, 0, visual);

            EGLSurface surface = eglCreateWindowSurface(display_, config, window_, nullptr);
            if (surface == EGL_NO_SURFACE) {
                lastError = eglGetError();
                LOGE("config %d (rgb %d%d%d depth %d visual 0x%x): surface refused 0x%x",
                     static_cast<int>(i), static_cast<int>(red), static_cast<int>(green),
                     static_cast<int>(blue), static_cast<int>(depth),
                     static_cast<int>(visual), lastError);
                continue;
            }

            EGLContext context = eglCreateContext(display_, config, EGL_NO_CONTEXT, contextAttribs);
            if (context == EGL_NO_CONTEXT) {
                lastError = eglGetError();
                LOGE("config %d (rgb %d%d%d depth %d): context refused 0x%x",
                     static_cast<int>(i), static_cast<int>(red), static_cast<int>(green),
                     static_cast<int>(blue), static_cast<int>(depth), lastError);
                eglDestroySurface(display_, surface);
                continue;
            }

            if (!eglMakeCurrent(display_, surface, surface, context)) {
                lastError = eglGetError();
                LOGE("config %d: eglMakeCurrent failed 0x%x", static_cast<int>(i), lastError);
                eglDestroyContext(display_, context);
                eglDestroySurface(display_, surface);
                continue;
            }

            surface_ = surface;
            context_ = context;
            LOGI("EGL config %d: rgb %d%d%d depth %d visual 0x%x, pass %d, %d tried",
                 static_cast<int>(i), static_cast<int>(red), static_cast<int>(green),
                 static_cast<int>(blue), static_cast<int>(depth), static_cast<int>(visual),
                 pass, tried);

            // Whose driver this is. If a frame never arrives, this is the first
            // thing anyone asks, and it is worth having it in the log rather than
            // in a guess.
            const char* eglVendor = eglQueryString(display_, EGL_VENDOR);
            LOGI("EGL vendor: %s", eglVendor != nullptr ? eglVendor : "(none)");
            LOGI("GL vendor: %s",
                 reinterpret_cast<const char*>(glGetString(GL_VENDOR)) != nullptr
                     ? reinterpret_cast<const char*>(glGetString(GL_VENDOR)) : "(none)");
            LOGI("GL renderer: %s",
                 reinterpret_cast<const char*>(glGetString(GL_RENDERER)) != nullptr
                     ? reinterpret_cast<const char*>(glGetString(GL_RENDERER)) : "(none)");
            LOGI("GL version: %s",
                 reinterpret_cast<const char*>(glGetString(GL_VERSION)) != nullptr
                     ? reinterpret_cast<const char*>(glGetString(GL_VERSION)) : "(none)");
            return true;
        }
    }

    NoteFailure("Nawah: no EGL config could back a window (%d tried, last 0x%x)",
                tried, lastError);
    return false;
}

void AndroidPlatform::ReleaseSurface() {
    if (display_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
    }
    surface_ = EGL_NO_SURFACE;
}

bool AndroidPlatform::CreateSurfaceForExistingContext() {
    if (display_ == EGL_NO_DISPLAY || context_ == EGL_NO_CONTEXT || window_ == nullptr) {
        return false;
    }
    // The config the context was made from is the one that can back its surface.
    EGLint configId = 0;
    if (!eglQueryContext(display_, context_, EGL_CONFIG_ID, &configId)) return false;
    EGLConfig config = nullptr;
    const EGLint attributes[] = { EGL_CONFIG_ID, configId, EGL_NONE };
    EGLint count = 0;
    if (!eglChooseConfig(display_, attributes, &config, 1, &count) || count < 1) return false;

    EGLint visual = 0;
    if (eglGetConfigAttrib(display_, config, EGL_NATIVE_VISUAL_ID, &visual) && visual != 0) {
        ANativeWindow_setBuffersGeometry(window_, 0, 0, visual);
    }
    surface_ = eglCreateWindowSurface(display_, config, window_, nullptr);
    if (surface_ == EGL_NO_SURFACE) {
        LOGE("new surface refused after the window came back: 0x%x", eglGetError());
        return false;
    }
    if (!eglMakeCurrent(display_, surface_, surface_, context_)) {
        LOGE("eglMakeCurrent failed after the window came back: 0x%x", eglGetError());
        ReleaseSurface();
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
    if (window_ == nullptr) return;
    width_  = ANativeWindow_getWidth(window_);
    height_ = ANativeWindow_getHeight(window_);
}

void AndroidPlatform::HandleCommand(int32_t cmd) {
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app_->window != nullptr) {
                window_ = app_->window;
                if (context_ != EGL_NO_CONTEXT && surface_ == EGL_NO_SURFACE &&
                    CreateSurfaceForExistingContext()) {
                    UpdateSize();
                    LOGI("window reattached, %dx%d", width_, height_);
                    return;
                }
                if (context_ == EGL_NO_CONTEXT && !CreateContext()) {
                    // The reason is already on the screen; do not pretend a
                    // window came up when there is nothing to draw into.
                    LOGE("no context for the new window");
                    return;
                }
                UpdateSize();
                LOGI("window attached, %dx%d", width_, height_);
            }
            break;
        case APP_CMD_TERM_WINDOW:
            // The surface goes away; the context does not have to. Keeping it
            // keeps every GL name the renderer holds valid, which is what stops
            // the street coming back black after a home press or a phone call.
            ReleaseSurface();
            window_ = nullptr;
            LOGI("window detached");
            break;
        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONFIG_CHANGED:
        case APP_CMD_CONTENT_RECT_CHANGED:
            // A rotation or a split-screen resize changes the surface without a
            // new window; the camera's aspect ratio is read from this every frame.
            if (window_ != nullptr) UpdateSize();
            break;
        case APP_CMD_GAINED_FOCUS:
            LOGI("gained focus");
            break;
        case APP_CMD_RESUME:
            paused_ = false;
            LOGI("resumed");
            break;
        case APP_CMD_PAUSE:
            // Nothing is on screen; do not keep drawing at full tilt.
            paused_ = true;
            LOGI("paused");
            break;
        case APP_CMD_LOST_FOCUS:
            // Nothing is holding a key down any more, and a touch that was
            // walking must not keep walking while the app is in the background.
            ClearHeldInput();
            break;
        default:
            break;
    }
}

bool AndroidPlatform::PumpEvents() {
    if (app_ == nullptr) return false;

    bool drained = false;
    for (;;) {
        int events = 0;
        android_poll_source* source = nullptr;
        // Drain what is already queued, then wait a frame's worth for the next
        // event. Without the wait this loop is a spin that keeps a core at 100%
        // on a phone with nothing to do.
        // While paused there is nothing to draw, so wait for a command instead of
        // waking every few milliseconds.
        const int timeout = (paused_ && !drained) ? -1 : (drained ? 0 : 8);
        const int result = ALooper_pollOnce(timeout, nullptr, &events,
                                            reinterpret_cast<void**>(&source));
        if (result == ALOOPER_POLL_TIMEOUT) break;
        if (result == ALOOPER_POLL_ERROR) { LOGE("ALooper_pollOnce failed"); break; }
        drained = true;
        if (source != nullptr) source->process(app_, source);
        if (app_->destroyRequested != 0) return false;
    }
    return app_->destroyRequested == 0;
}

void AndroidPlatform::SwapBuffers() {
    if (display_ != EGL_NO_DISPLAY && surface_ != EGL_NO_SURFACE)
        eglSwapBuffers(display_, surface_);
    // The first swap is the first frame: the load is over as far as anyone
    // watching the screen is concerned, so the status line comes off.
    if (loading_) {
        CallActivity(app_, "engineFirstFrame", nullptr);
        // A frame is up, so the last failure is history: do not let it sit in the
        // hub for ever.
        if (app_ != nullptr && app_->activity != nullptr &&
            app_->activity->internalDataPath != nullptr) {
            char stale[512];
            std::snprintf(stale, sizeof(stale), "%s/last-error.txt",
                          app_->activity->internalDataPath);
            std::remove(stale);
        }
    }
    loading_ = false;
}

void AndroidPlatform::Shutdown() {
    ClearHeldInput();
    DestroyContext();
    app_ = nullptr;
}

double AndroidPlatform::TimeSeconds() const {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

void AndroidPlatform::WriteLastError(const char* message) {
    if (app_ == nullptr || app_->activity == nullptr || app_->activity->internalDataPath == nullptr) {
        return;
    }
    char path[512];
    std::snprintf(path, sizeof(path), "%s/last-error.txt", app_->activity->internalDataPath);
    if (std::FILE* file = std::fopen(path, "w")) {
        std::fprintf(file, "%s\n", message);
        std::fclose(file);
    }
}

void AndroidPlatform::NoteFailure(const char* format, ...) {
    char buffer[512];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(buffer, sizeof(buffer), format, arguments);
    va_end(arguments);

    LOGE("%s", buffer);
    // The first reason is the one that matters; the ones after it are usually a
    // consequence of it.
    if (!lastFailure_.empty()) return;
    lastFailure_ = buffer;
    ShowToast(app_, buffer);
    WriteLastError(buffer);
}

bool AndroidPlatform::HasAsset(const char* path) const {
    if (path == nullptr || app_ == nullptr || app_->activity == nullptr) return false;
    AAssetManager* assets = app_->activity->assetManager;
    if (assets == nullptr) return false;
    const char* name = path;
    while (*name == '/') ++name;
    AAsset* asset = AAssetManager_open(assets, name, AASSET_MODE_STREAMING);
    if (asset == nullptr) return false;
    AAsset_close(asset);
    return true;
}

bool AndroidPlatform::LoadFile(const char* path, std::vector<unsigned char>* out) {
    if (path == nullptr || out == nullptr) return false;
    out->clear();
    if (app_ == nullptr || app_->activity == nullptr) {
        NoteFailure("Nawah: no activity, so no assets (%s)", path);
        return false;
    }
    AAssetManager* assets = app_->activity->assetManager;
    if (assets == nullptr) {
        NoteFailure("Nawah: the activity has no asset manager (%s)", path);
        return false;
    }

    // The engine writes paths the way a filesystem has them. An APK's assets are
    // named without a leading slash, so strip one, and any "./" in front.
    const char* name = path;
    while (*name == '/') ++name;
    while (name[0] == '.' && name[1] == '/') name += 2;
    if (*name == '\0') {
        LOGE("load '%s': empty asset name", path);
        return false;
    }

    // A glTF names its textures relative to itself ("../../Assets/Library/..."),
    // and an APK's assets have no directories to walk up: collapse the segments
    // first, or every material that lives outside the scene's own folder is
    // reported missing.
    std::string normalized;
    {
        std::vector<std::string> segments;
        const char* cursor = name;
        while (*cursor != '\0') {
            const char* slash = std::strchr(cursor, '/');
            const size_t length = slash != nullptr ? static_cast<size_t>(slash - cursor)
                                                   : std::strlen(cursor);
            const std::string segment(cursor, length);
            if (segment == "..") {
                if (!segments.empty()) segments.pop_back();
            } else if (!segment.empty() && segment != ".") {
                segments.push_back(segment);
            }
            if (slash == nullptr) break;
            cursor = slash + 1;
        }
        for (size_t i = 0; i < segments.size(); ++i) {
            if (i > 0) normalized += '/';
            normalized += segments[i];
        }
    }
    if (normalized.empty()) {
        LOGE("load '%s': nothing left after resolving the path", path);
        return false;
    }
    name = normalized.c_str();

    // A scene the hub lists from the app's own storage has to be readable, or the
    // list offers something the loader cannot reach. Files on disk win over
    // assets of the same name.
    if (app_->activity->internalDataPath != nullptr) {
        char onDisk[1024];
        std::snprintf(onDisk, sizeof(onDisk), "%s/%s", app_->activity->internalDataPath, name);
        if (std::FILE* file = std::fopen(onDisk, "rb")) {
            unsigned char chunk[64 * 1024];
            size_t got = 0;
            while ((got = std::fread(chunk, 1, sizeof(chunk), file)) > 0) {
                out->insert(out->end(), chunk, chunk + got);
            }
            std::fclose(file);
            if (!out->empty()) {
                filesRead_.fetch_add(1);
                LOGI("load '%s' from storage: %lld bytes", name,
                     static_cast<long long>(out->size()));
                return true;
            }
            out->clear();
        }
    }

    AAsset* asset = AAssetManager_open(assets, name, AASSET_MODE_STREAMING);
    if (asset == nullptr) {
        NoteFailure("Nawah: '%s' is not in the APK", name);
        return false;
    }

    const off64_t length = AAsset_getLength64(asset);
    if (length > 0) out->reserve(static_cast<size_t>(length));

    unsigned char buffer[64 * 1024];
    int read = 0;
    while ((read = AAsset_read(asset, buffer, sizeof(buffer))) > 0) {
        out->insert(out->end(), buffer, buffer + read);
    }
    AAsset_close(asset);

    if (read < 0) {
        LOGE("load '%s': read failed after %lld bytes", name,
             static_cast<long long>(out->size()));
        out->clear();
        return false;
    }
    if (out->empty()) {
        LOGE("load '%s': the asset is empty", name);
        return false;
    }

    filesRead_.fetch_add(1);
    LOGI("load '%s': %lld bytes", name, static_cast<long long>(out->size()));
    return true;
}

void AndroidPlatform::ClearHeldInput() {
    heldKeys_.clear();
    touchPointers_ = 0;
    touchForward_ = 0.0f;
    input_ = Input();
}

void AndroidPlatform::HandleKey(int32_t action, int32_t keyCode) {
    if (action == AKEY_EVENT_ACTION_DOWN) {
        // A key that is already down is an auto-repeat, not a second press.
        if (heldKeys_.insert(keyCode).second) {
            if (keyCode == AKEYCODE_R) input_.recenter = true;
            LOGI("key down %d", keyCode);
        }
    } else if (action == AKEY_EVENT_ACTION_UP) {
        if (heldKeys_.erase(keyCode) > 0) LOGI("key up %d", keyCode);
    }
}

void AndroidPlatform::HandleTouch(AInputEvent* event) {
    const int32_t action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
    const int32_t count = static_cast<int32_t>(AMotionEvent_getPointerCount(event));

    switch (action) {
        case AMOTION_EVENT_ACTION_DOWN:
            touchPointers_ = 1;
            touchLookX_ = 0.0f;
            touchLookY_ = 0.0f;
            lastTouchX_ = AMotionEvent_getX(event, 0);
            lastTouchY_ = AMotionEvent_getY(event, 0);
            break;

        case AMOTION_EVENT_ACTION_POINTER_DOWN:
            touchPointers_ = count;
            if (count >= 2) {
                // The second finger takes over the walking; the look stops until
                // one finger is left again, so the camera does not jump as the
                // hand changes shape.
                lastMiddleY_ = (AMotionEvent_getY(event, 0) + AMotionEvent_getY(event, 1)) * 0.5f;
                touchForward_ = 0.0f;
            }
            break;

        case AMOTION_EVENT_ACTION_MOVE:
            if (count >= 2) {
                const float middleY =
                    (AMotionEvent_getY(event, 0) + AMotionEvent_getY(event, 1)) * 0.5f;
                const float delta = middleY - lastMiddleY_;
                lastMiddleY_ = middleY;
                // Screen y grows downward, so dragging the pair up walks forward.
                touchForward_ = ClampAxis(-delta * kTouchDragPerPixel);
            } else if (count == 1) {
                // A batched move carries the samples it collected since the last
                // delivery in its history, and a slow frame can collect several.
                // Reading only the newest sample throws the rest of the gesture
                // away, which at one frame a second is most of it.
                const size_t history = AMotionEvent_getHistorySize(event);
                for (size_t h = 0; h < history; ++h) {
                    const float hx = AMotionEvent_getHistoricalX(event, 0, h);
                    const float hy = AMotionEvent_getHistoricalY(event, 0, h);
                    input_.lookDeltaX += hx - lastTouchX_;
                    input_.lookDeltaY += hy - lastTouchY_;
                    touchLookX_ += hx - lastTouchX_;
                    touchLookY_ += hy - lastTouchY_;
                    lastTouchX_ = hx;
                    lastTouchY_ = hy;
                }
                const float x = AMotionEvent_getX(event, 0);
                const float y = AMotionEvent_getY(event, 0);
                // One finger is the mouse drag the browser uses: pixels turned
                // since the last frame, at the same sensitivity.
                input_.lookDeltaX += x - lastTouchX_;
                input_.lookDeltaY += y - lastTouchY_;
                touchLookX_ += x - lastTouchX_;
                touchLookY_ += y - lastTouchY_;
                lastTouchX_ = x;
                lastTouchY_ = y;
            }
            break;

        case AMOTION_EVENT_ACTION_POINTER_UP: {
            touchForward_ = 0.0f;
            touchPointers_ = count - 1;
            if (touchPointers_ == 1) {
                // The finger still down is the look finger again; start from where
                // it is, or the next move jumps by the whole gesture.
                const int32_t lifted = (AMotionEvent_getAction(event) &
                                        AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                                       AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
                const int32_t other = lifted == 0 ? 1 : 0;
                lastTouchX_ = AMotionEvent_getX(event, other);
                lastTouchY_ = AMotionEvent_getY(event, other);
            }
            break;
        }

        case AMOTION_EVENT_ACTION_UP:
            // Where the finger lifted is part of the gesture. The last step from
            // the newest move sample to the lift point is taken here, because a
            // swipe can arrive with its whole distance on this event and no move
            // at all, and a gesture that is dropped reads as a dead screen.
            if (touchPointers_ <= 1 && count >= 1) {
                const float x = AMotionEvent_getX(event, 0);
                const float y = AMotionEvent_getY(event, 0);
                input_.lookDeltaX += x - lastTouchX_;
                input_.lookDeltaY += y - lastTouchY_;
                touchLookX_ += x - lastTouchX_;
                touchLookY_ += y - lastTouchY_;
                lastTouchX_ = x;
                lastTouchY_ = y;
            }
            // Fall through to the shared end-of-gesture logging.
        case AMOTION_EVENT_ACTION_CANCEL:
            // One line per gesture: what the touch actually produced. Without it
            // "the swipe did nothing" cannot be told apart from "the swipe never
            // arrived".
            LOGI("touch end: %.1f %.1f px of look, forward %.2f",
                 static_cast<double>(touchLookX_), static_cast<double>(touchLookY_),
                 static_cast<double>(touchForward_));
            touchPointers_ = 0;
            touchForward_ = 0.0f;
            touchLookX_ = 0.0f;
            touchLookY_ = 0.0f;
            break;

        default:
            break;
    }
}

void AndroidPlatform::HandleInputEvent(AInputEvent* event) {
    if (event == nullptr) return;

    const int32_t type = AInputEvent_getType(event);
    if (type == AINPUT_EVENT_TYPE_KEY) {
        HandleKey(AKeyEvent_getAction(event), AKeyEvent_getKeyCode(event));
        return;
    }
    if (type == AINPUT_EVENT_TYPE_MOTION) {
        const int32_t source = AInputEvent_getSource(event);
        if ((source & AINPUT_SOURCE_CLASS_MASK) == AINPUT_SOURCE_CLASS_POINTER) {
            HandleTouch(event);
        }
    }
}

const Input& AndroidPlatform::GetInput() const {
    // Keys and the touch drag both ask for a direction; they add, and the sum is
    // clamped, so holding W while dragging is not double speed.
    float forward = touchForward_;
    float right = 0.0f;
    float up = 0.0f;
    bool sprint = false;

    for (int32_t key : heldKeys_) {
        switch (key) {
            case AKEYCODE_W:
            case AKEYCODE_DPAD_UP:
                forward += 1.0f;
                break;
            case AKEYCODE_S:
            case AKEYCODE_DPAD_DOWN:
                forward -= 1.0f;
                break;
            case AKEYCODE_D:
            case AKEYCODE_DPAD_RIGHT:
                right += 1.0f;
                break;
            case AKEYCODE_A:
            case AKEYCODE_DPAD_LEFT:
                right -= 1.0f;
                break;
            case AKEYCODE_PAGE_UP:
                up += 1.0f;
                break;
            case AKEYCODE_PAGE_DOWN:
                up -= 1.0f;
                break;
            case AKEYCODE_SHIFT_LEFT:
            case AKEYCODE_SHIFT_RIGHT:
                sprint = true;
                break;
            default:
                break;
        }
    }

    input_.moveForward = ClampAxis(forward);
    input_.moveRight = ClampAxis(right);
    input_.moveUp = ClampAxis(up);
    input_.sprint = sprint;

    // Hand this frame's input over and start the next one empty, the way the
    // browser does: a look delta is a turn since the last frame, not a state.
    frameInput_ = input_;
    input_.lookDeltaX = 0.0f;
    input_.lookDeltaY = 0.0f;
    input_.recenter = false;
    return frameInput_;
}

} // namespace nawah

namespace {

// Every input event the system delivers passes through here before the app sees
// it. Back is left alone so the system can close the app.
int32_t HandleInputThunk(android_app* app, AInputEvent* event) {
    if (app == nullptr || app->userData == nullptr || event == nullptr) return 0;
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY &&
        AKeyEvent_getKeyCode(event) == AKEYCODE_BACK) {
        return 0;
    }
    static_cast<nawah::AndroidPlatform*>(app->userData)->HandleInputEvent(event);
    return 1;
}

// The app command loop: window attached, window detached, focus, resize.
void HandleCommandThunk(android_app* app, int32_t cmd) {
    if (app == nullptr || app->userData == nullptr) return;
    static_cast<nawah::AndroidPlatform*>(app->userData)->HandleCommand(cmd);
}

} // namespace

// The Android entry point. android_native_app_glue starts a thread and calls this.
void android_main(struct android_app* app) {
    nawah::AndroidPlatform platform(app);
    app->userData = &platform;
    app->onInputEvent = HandleInputThunk;
    app->onAppCmd = HandleCommandThunk;

    // Everything the engine says about itself goes to stderr, and an app on
    // Android has no stderr: it is /dev/null unless it is pointed somewhere.
    // Sending it to a file in the app's own storage is what lets a failure be
    // shown on the screen instead of only in a log nobody holding a phone can
    // read.
    std::string logPath;
    if (app->activity != nullptr && app->activity->internalDataPath != nullptr) {
        logPath = std::string(app->activity->internalDataPath) + "/nawah.log";
        if (std::freopen(logPath.c_str(), "w", stderr) == nullptr) {
            __android_log_print(ANDROID_LOG_WARN, "Nawah", "no log file at %s", logPath.c_str());
        } else {
            // A redirected stream is block-buffered, and this process does not
            // exit when the engine stops: without this the log stays empty until
            // something flushes it, which is never.
            std::setvbuf(stderr, nullptr, _IONBF, 0);
        }
    }

    // Which scene to open. The hub writes its choice to a one-line file in the
    // app's own storage; a phone cannot set an environment variable, and a file
    // keeps the Java side and this side from needing JNI to talk to each other.
    if (app->activity != nullptr && app->activity->internalDataPath != nullptr) {
        char chosenPath[512];
        // A scene chosen from the hub is honoured only if this build carries it.
        // A stale choice from an older build must not decide what opens, which is
        // how a project ends up on a street it was never meant to show.
        std::snprintf(chosenPath, sizeof(chosenPath), "%s/scene.txt",
                      app->activity->internalDataPath);
        if (std::FILE* chosen = std::fopen(chosenPath, "r")) {
            char line[512] = {0};
            if (std::fgets(line, sizeof(line), chosen) != nullptr) {
                line[std::strcspn(line, "\r\n")] = '\0';
                if (line[0] != '\0' && platform.HasAsset(line)) {
                    setenv("NAWAH_SCENE", line, 1);
                }
            }
            std::fclose(chosen);
        }
    }

    setenv("NAWAH_SCENE", nawah::kDefaultScene, 0);
    const char* scene = std::getenv("NAWAH_SCENE");
    __android_log_print(ANDROID_LOG_INFO, "Nawah", "android_main: scene '%s'",
                        scene != nullptr ? scene : "");

    // Say what is happening while it happens. A slow load that says nothing looks
    // exactly like an app that died.
    {
        char line[200];
        std::snprintf(line, sizeof(line), "Nawah: loading %s", scene != nullptr ? scene : "scene");
        nawah::ShowToast(app, line);
        nawah::CallActivity(app, "setEngineStatus", line);
    }

    std::atomic<bool> stop{false};
    std::thread progress([app, &platform, &stop]() {
        for (int round = 0; round < 300 && !stop; ++round) {
            for (int slice = 0; slice < 12 && !stop; ++slice) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                if (!platform.Loading()) return;
            }
            if (stop || !platform.Loading()) return;
            char line[200];
            std::snprintf(line, sizeof(line), "Nawah: still loading, %d file(s) read",
                          platform.FilesRead());
            // One toast at the start, and never another: a toast is queued on
            // the UI thread and lingers for seconds, so a phone that is slow to
            // draw shows a stale "still loading" over a scene that is already
            // up. The status line is a view, so it can be updated as often as
            // the load moves without queueing anything.
            if (round == 0) nawah::ShowToast(app, line);
            nawah::CallActivity(app, "setEngineStatus", line);
        }
    });

    const int result = RunEngine(platform);

    stop = true;
    progress.join();

    // 1 is "could not start". 2 is "ran, but some files were missing", which is
    // not the same thing and must not be reported as a crash. Neither may block
    // this thread: it is the one that drains the event queue, and sleeping here
    // is an ANR. The activity shows the words and closes itself.
    if (result != 0) {
        char line[700];
        const std::string& failure = platform.LastFailure();
        if (result == 2) {
            std::snprintf(line, sizeof(line),
                          "Nawah ran; some files were missing. Details in %s",
                          logPath.empty() ? "logcat" : logPath.c_str());
        } else if (!failure.empty()) {
            std::snprintf(line, sizeof(line), "Nawah stopped: %s", failure.c_str());
        } else {
            std::snprintf(line, sizeof(line), "Nawah stopped (exit %d); details in %s",
                          result, logPath.empty() ? "logcat" : logPath.c_str());
        }
        __android_log_print(ANDROID_LOG_ERROR, "Nawah", "%s", line);
        platform.WriteLastError(line);
        nawah::CallActivity(app, "showAndFinish", line);
    }

    // RunEngine returns when the platform is done: tell the activity to finish,
    // then keep draining events until it does, or the process lingers with no
    // loop behind it.
    ANativeActivity_finish(app->activity);
    while (app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int result = ALooper_pollOnce(-1, nullptr, &events,
                                            reinterpret_cast<void**>(&source));
        if (result == ALOOPER_POLL_ERROR) {
            __android_log_print(ANDROID_LOG_ERROR, "Nawah", "looper failed after the engine");
            break;
        }
        if (result >= 0 && source != nullptr) source->process(app, source);
    }

    // The platform object is about to go out of scope; the app must not keep
    // pointers to it for an event that arrives afterwards.
    app->onInputEvent = nullptr;
    app->onAppCmd = nullptr;
    app->userData = nullptr;
}

// ---- the piece bar's bridge ------------------------------------------------
//
// The engine's placement surface (engine/api/Nawah.h) is plain C over the
// engine's own state. These are the same functions, reached from the activity:
// the bar is Java, the pieces are the engine's, and neither keeps a copy of the
// other's list.

#include "../../api/Nawah.h"

extern "C" {

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativePieceKindCount(JNIEnv*, jobject) {
    return NawahPieceKindCount();
}

JNIEXPORT jstring JNICALL
Java_com_nawah_engine_EngineActivity_nativePieceKindLabel(JNIEnv* env, jobject, jint kind) {
    const char* label = NawahPieceKindLabel(kind);
    return env->NewStringUTF(label != nullptr ? label : "");
}

JNIEXPORT jstring JNICALL
Java_com_nawah_engine_EngineActivity_nativePieceKindPath(JNIEnv* env, jobject, jint kind) {
    const char* path = NawahPieceKindPath(kind);
    return env->NewStringUTF(path != nullptr ? path : "");
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativePlaceInFront(JNIEnv* env, jobject, jstring path) {
    if (path == nullptr) return 0;
    const char* text = env->GetStringUTFChars(path, nullptr);
    if (text == nullptr) return 0;
    const int ok = NawahPlaceInFront(text);
    env->ReleaseStringUTFChars(path, text);
    return ok;
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeApplied(JNIEnv*, jobject) {
    return NawahApplied();
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativePlaceResult(JNIEnv*, jobject) {
    return NawahPlaceResult();
}

JNIEXPORT jstring JNICALL
Java_com_nawah_engine_EngineActivity_nativePlaceError(JNIEnv* env, jobject) {
    const char* text = NawahPlaceError();
    return env->NewStringUTF(text != nullptr ? text : "");
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeSelected(JNIEnv*, jobject) {
    return NawahSelected();
}

// The label under the bar. The engine builds the whole line from the piece it
// placed; the activity only shows it, so it cannot pass a name it does not have
// and cannot disagree with the page about the numbers.
JNIEXPORT jstring JNICALL
Java_com_nawah_engine_EngineActivity_nativeSelectionText(JNIEnv* env, jobject) {
    const char* text = NawahSelectedLabel();
    return env->NewStringUTF(text != nullptr ? text : "");
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeNudge(JNIEnv*, jobject, jdouble dx, jdouble dz) {
    return NawahNudge(dx, dz);
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeTurn(JNIEnv*, jobject, jdouble degrees) {
    return NawahTurn(degrees);
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeSnapSelected(JNIEnv*, jobject) {
    return NawahSnapSelected();
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeSetSnap(JNIEnv*, jobject, jint on) {
    return NawahSetSnap(on);
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeSnap(JNIEnv*, jobject) {
    return NawahSnap();
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativePieceCount(JNIEnv*, jobject) {
    return NawahPieceCount();
}

JNIEXPORT jstring JNICALL
Java_com_nawah_engine_EngineActivity_nativePiecePath(JNIEnv* env, jobject, jint index) {
    const char* path = NawahPiecePath(index);
    return env->NewStringUTF(path != nullptr ? path : "");
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeClearPieces(JNIEnv*, jobject) {
    NawahClearPieces();
    return NawahPieceCount();
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativePlaceAt(JNIEnv* env, jobject, jstring path,
                                                   jdouble x, jdouble z, jdouble turn,
                                                   jdouble scale, jstring mode) {
    if (path == nullptr) return 0;
    const char* text = env->GetStringUTFChars(path, nullptr);
    const char* how = mode != nullptr ? env->GetStringUTFChars(mode, nullptr) : nullptr;
    const int ok = NawahPlaceAt(text, x, z, turn, scale, how);
    if (how != nullptr) env->ReleaseStringUTFChars(mode, how);
    env->ReleaseStringUTFChars(path, text);
    return ok;
}

JNIEXPORT jstring JNICALL
Java_com_nawah_engine_EngineActivity_nativeStreetName(JNIEnv* env, jobject) {
    return env->NewStringUTF(NawahStreetName());
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeSetStreetName(JNIEnv* env, jobject, jstring name) {
    if (name == nullptr) { NawahSetStreetName(""); return 1; }
    const char* text = env->GetStringUTFChars(name, nullptr);
    NawahSetStreetName(text);
    env->ReleaseStringUTFChars(name, text);
    return 1;
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeSaveStreet(JNIEnv* env, jobject, jstring path) {
    if (path == nullptr) return 0;
    const char* text = env->GetStringUTFChars(path, nullptr);
    const int ok = NawahSaveStreet(text);
    env->ReleaseStringUTFChars(path, text);
    return ok;
}

JNIEXPORT jint JNICALL
Java_com_nawah_engine_EngineActivity_nativeLoadStreet(JNIEnv* env, jobject, jstring path) {
    if (path == nullptr) return 0;
    const char* text = env->GetStringUTFChars(path, nullptr);
    const int ok = NawahLoadStreet(text);
    env->ReleaseStringUTFChars(path, text);
    return ok;
}

JNIEXPORT jstring JNICALL
Java_com_nawah_engine_EngineActivity_nativeStreetError(JNIEnv* env, jobject) {
    const char* text = NawahStreetError();
    return env->NewStringUTF(text != nullptr ? text : "");
}

} // extern "C"
