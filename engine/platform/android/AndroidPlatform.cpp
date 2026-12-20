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

// A toast is the only thing this layer can put on a phone's screen: the engine
// draws through the renderer, and a build that fails before the first frame has
// no renderer to draw with. Best effort: if the toast cannot be raised, the
// reason is still in logcat and in the log file.
void ShowToast(android_app* app, const char* message) {
    if (app == nullptr || app->activity == nullptr || app->activity->vm == nullptr) return;
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
        attached = true;
    }
    if (env->PushLocalFrame(8) == 0) {
        jclass toastClass = env->FindClass("android/widget/Toast");
        if (toastClass != nullptr) {
            jmethodID makeText = env->GetStaticMethodID(
                toastClass, "makeText",
                "(Landroid/content/Context;Ljava/lang/CharSequence;I)Landroid/widget/Toast;");
            if (makeText != nullptr) {
                jstring text = env->NewStringUTF(message);
                // 1 is Toast.LENGTH_LONG.
                jobject toast = env->CallStaticObjectMethod(
                    toastClass, makeText, app->activity->clazz, text, static_cast<jint>(1));
                if (env->ExceptionCheck()) env->ExceptionClear();
                if (toast != nullptr) {
                    jmethodID show = env->GetMethodID(toastClass, "show", "()V");
                    if (show != nullptr) env->CallVoidMethod(toast, show);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                }
            }
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->PopLocalFrame(nullptr);
    }
    if (attached) vm->DetachCurrentThread();
}

// One-way call into the activity's own views: the status line on top of the
// surface. Best effort, like the toast, and for the same reason: a failure here
// must never be the thing that stops the engine.
void CallActivity(const android_app* app, const char* method, const char* text) {
    if (app == nullptr || app->activity == nullptr || app->activity->vm == nullptr) return;
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
        attached = true;
    }
    if (env->PushLocalFrame(8) == 0) {
        jclass activityClass = env->GetObjectClass(app->activity->clazz);
        if (activityClass != nullptr) {
            if (text != nullptr) {
                jmethodID setStatus = env->GetMethodID(
                    activityClass, method, "(Ljava/lang/String;)V");
                if (setStatus != nullptr) {
                    jstring value = env->NewStringUTF(text);
                    env->CallVoidMethod(app->activity->clazz, setStatus, value);
                }
            } else {
                jmethodID call = env->GetMethodID(activityClass, method, "()V");
                if (call != nullptr) env->CallVoidMethod(app->activity->clazz, call);
            }
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->PopLocalFrame(nullptr);
    }
    if (attached) vm->DetachCurrentThread();
}

// The scene the app ships with. The engine reads NAWAH_SCENE for this, and a
// phone has no shell to export a variable from, so android_main sets it.
// scenes/dallas.nawah, the engine's own default, needs models/ which is not in
// the repo; the street is the scene the APK actually carries.
constexpr const char* kDefaultScene = "scenes/street-kit.nawah";

} // namespace

AndroidPlatform::AndroidPlatform(android_app* app)
    : app_(app), window_(nullptr),
      display_(EGL_NO_DISPLAY), surface_(EGL_NO_SURFACE), context_(EGL_NO_CONTEXT),
      width_(0), height_(0),
      touchPointers_(0), lastTouchX_(0.0f), lastTouchY_(0.0f),
      lastMiddleY_(0.0f), touchForward_(0.0f) {}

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
    while (app_->window == nullptr) {
        if (!PumpEvents()) return false;
    }

    window_ = app_->window;
    // The command loop can already have made the context when the window arrived
    // (APP_CMD_INIT_WINDOW runs from PumpEvents above). Making a second one on the
    // same window is what fails: the first surface has connected the window's
    // buffer producer, and a second eglCreateWindowSurface on it comes back
    // EGL_BAD_ALLOC. So only make one if there is not one already.
    if (context_ == EGL_NO_CONTEXT) {
        if (!CreateContext()) return false;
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
            if (app_->window != nullptr && context_ == EGL_NO_CONTEXT) {
                window_ = app_->window;
                CreateContext();
                UpdateSize();
                LOGI("window attached, %dx%d", width_, height_);
            }
            break;
        case APP_CMD_TERM_WINDOW:
            DestroyContext();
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
        const int timeout = drained ? 0 : 8;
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
    if (loading_) CallActivity(app_, "engineFirstFrame", nullptr);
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

    filesRead_ = filesRead_ + 1;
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
                const float x = AMotionEvent_getX(event, 0);
                const float y = AMotionEvent_getY(event, 0);
                // One finger is the mouse drag the browser uses: pixels turned
                // since the last frame, at the same sensitivity.
                input_.lookDeltaX += x - lastTouchX_;
                input_.lookDeltaY += y - lastTouchY_;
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
        case AMOTION_EVENT_ACTION_CANCEL:
            touchPointers_ = 0;
            touchForward_ = 0.0f;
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
        std::snprintf(chosenPath, sizeof(chosenPath), "%s/scene.txt",
                      app->activity->internalDataPath);
        if (std::FILE* chosen = std::fopen(chosenPath, "r")) {
            char line[512] = {0};
            if (std::fgets(line, sizeof(line), chosen) != nullptr) {
                line[std::strcspn(line, "\r\n")] = '\0';
                if (line[0] != '\0') setenv("NAWAH_SCENE", line, 1);
            }
            std::fclose(chosen);
        }
    }

    // Otherwise the scene this build ships with. Do not overwrite a value that is
    // already set.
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
            nawah::ShowToast(app, line);
            nawah::CallActivity(app, "setEngineStatus", line);
        }
    });

    const int result = RunEngine(platform);

    stop = true;
    progress.join();

    // Do not just vanish. If the engine stopped, say why on the screen, because
    // the screen is the only place he can see it.
    if (result != 0) {
        char line[700];
        const std::string& failure = platform.LastFailure();
        if (!failure.empty()) {
            std::snprintf(line, sizeof(line), "Nawah stopped: %s", failure.c_str());
        } else {
            std::snprintf(line, sizeof(line), "Nawah stopped (exit %d); details in %s",
                          result, logPath.empty() ? "logcat" : logPath.c_str());
        }
        __android_log_print(ANDROID_LOG_ERROR, "Nawah", "%s", line);
        nawah::ShowToast(app, line);
        nawah::CallActivity(app, "setEngineStatus", line);
        platform.WriteLastError(line);
        std::fflush(stderr);
        std::this_thread::sleep_for(std::chrono::seconds(20));
    }

    // RunEngine returns when the platform is done: tell the activity to finish,
    // then keep draining events until it does, or the process lingers with no
    // loop behind it.
    ANativeActivity_finish(app->activity);
    while (app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        if (ALooper_pollOnce(-1, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0 &&
            source != nullptr) {
            source->process(app, source);
        }
    }
}
