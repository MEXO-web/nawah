#include "WindowsPlatform.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

// Unicode throughout. The window title, the class name and the command line are
// wide strings, and the resource macros that name a stock cursor or icon are
// TCHAR: without these the explicit ...W calls are handed char pointers.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

// The engine's own front door, called here to hand it a scene from the command
// line. Declared rather than included: main.cpp is the engine, and a platform
// that included it would be a platform that knows the engine's insides.
extern "C" void NawahSetSceneOverride(const char* path);

namespace nawah {

namespace {

// ANGLE's platform tokens. They live in the eglext.h of the ANGLE distribution;
// the Khronos copy in third_party carries only the vendor-neutral ones. Copying
// the handful of numbers keeps the build independent of which ANGLE headers a
// machine happens to have, and costs nothing.
#ifndef EGL_PLATFORM_ANGLE_ANGLE
#define EGL_PLATFORM_ANGLE_ANGLE 0x3202
#endif
#ifndef EGL_PLATFORM_ANGLE_TYPE_ANGLE
#define EGL_PLATFORM_ANGLE_TYPE_ANGLE 0x3203
#endif
#ifndef EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE
#define EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE 0x3208
#endif
#ifndef EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE
#define EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE 0x3209
#endif
#ifndef EGL_PLATFORM_ANGLE_DEVICE_TYPE_HARDWARE_ANGLE
#define EGL_PLATFORM_ANGLE_DEVICE_TYPE_HARDWARE_ANGLE 0x320A
#endif
#ifndef EGL_PLATFORM_ANGLE_DEVICE_TYPE_D3D_WARP_ANGLE
#define EGL_PLATFORM_ANGLE_DEVICE_TYPE_D3D_WARP_ANGLE 0x320B
#endif

const wchar_t kWindowClass[] = L"NawahWindow";

int EnvInt(const char* name, int fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return fallback;
    const int parsed = std::atoi(value);
    return parsed >= 0 ? parsed : fallback;
}

double NowSeconds() {
    // QueryPerformanceCounter is the monotonic clock Windows actually has; the
    // frame delta is the difference of two of these and nothing else.
    static LARGE_INTEGER frequency = [] {
        LARGE_INTEGER value;
        QueryPerformanceFrequency(&value);
        return value;
    }();
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(frequency.QuadPart);
}

LRESULT CALLBACK NawahWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    WindowsPlatform* platform =
        reinterpret_cast<WindowsPlatform*>(GetWindowLongPtrW(window, GWLP_USERDATA));

    // WM_NCCREATE arrives before the pointer is stored, and anything after a
    // destroy finds it cleared: both go to the default procedure.
    if (platform == nullptr) return DefWindowProcW(window, message, wparam, lparam);

    switch (message) {
    case WM_CLOSE:
    case WM_DESTROY:
        platform->OnClose();
        return 0;
    case WM_SIZE:
        platform->OnResize(LOWORD(lparam), HIWORD(lparam));
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        platform->OnKey(static_cast<int>(wparam), true);
        return 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        platform->OnKey(static_cast<int>(wparam), false);
        return 0;
    case WM_LBUTTONDOWN:
        platform->OnMouseButton(true);
        return 0;
    case WM_LBUTTONUP:
        platform->OnMouseButton(false);
        return 0;
    case WM_MOUSEMOVE:
        platform->OnMouseMove(static_cast<int>(static_cast<short>(LOWORD(lparam))),
                              static_cast<int>(static_cast<short>(HIWORD(lparam))));
        return 0;
    case WM_KILLFOCUS:
        platform->OnFocusLost();
        return 0;
    case WM_ERASEBKGND:
        // Every pixel is painted by the GL surface; letting Windows paint the
        // background first is a flash of the wrong colour on every resize.
        return 1;
    case WM_SYSCOMMAND:
        // Alt alone would otherwise open the window menu and beep at the player.
        if ((wparam & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

WindowsPlatform::WindowsPlatform()
    : instance_(nullptr), window_(nullptr), display_(nullptr), surface_(nullptr), context_(nullptr),
      width_(0), height_(0), running_(false), looking_(false), lastMouseX_(0), lastMouseY_(0),
      keyForward_(false), keyBack_(false), keyLeft_(false), keyRight_(false), keyUp_(false),
      keyDown_(false), keySprint_(false) {}

WindowsPlatform::~WindowsPlatform() { Shutdown(); }

bool WindowsPlatform::Init() {
    // Without this the window is stretched by the display's scaling and the
    // framebuffer is not the size the client area says it is.
    SetProcessDPIAware();

    const int width = EnvInt("NAWAH_WIDTH", 1280);
    const int height = EnvInt("NAWAH_HEIGHT", 720);

    if (!CreateWindowForClient(width, height)) return false;

    const bool warp = EnvInt("NAWAH_ANGLE_WARP", 0) != 0;
    if (!CreateContext(warp)) {
        // A machine with no usable GPU (a server, a VM, a remote desktop
        // session) fails on the hardware device and works on the software one.
        // Saying so and carrying on beats a black window and no explanation.
        std::fprintf(stderr, "windows: hardware D3D11 device failed, retrying on WARP\n");
        ReleaseContext();
        if (!CreateContext(true)) return false;
    }

    ApplySceneFromCommandLine();

    running_ = true;
    std::fprintf(stderr, "windows: %dx%d client, EGL %s, %s\n", width_, height_,
                 reinterpret_cast<const char*>(glGetString(GL_VERSION)) != nullptr
                     ? reinterpret_cast<const char*>(glGetString(GL_VERSION)) : "(no version)",
                 reinterpret_cast<const char*>(glGetString(GL_RENDERER)) != nullptr
                     ? reinterpret_cast<const char*>(glGetString(GL_RENDERER)) : "(no renderer)");
    return true;
}

bool WindowsPlatform::CreateWindowForClient(int width, int height) {
    instance_ = GetModuleHandleW(nullptr);

    WNDCLASSEXW windowClass;
    std::memset(&windowClass, 0, sizeof(windowClass));
    windowClass.cbSize = sizeof(windowClass);
    // CS_OWNDC: the window keeps one device context for its life, which is what
    // the GL surface is bound to.
    windowClass.style = CS_OWNDC;
    windowClass.lpfnWndProc = NawahWindowProc;
    windowClass.hInstance = static_cast<HINSTANCE>(instance_);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (RegisterClassExW(&windowClass) == 0) {
        const DWORD error = GetLastError();
        if (error != ERROR_CLASS_ALREADY_EXISTS) {
            std::fprintf(stderr, "windows: RegisterClassEx failed (%lu)\n", error);
            return false;
        }
    }

    // The size asked for is the client area, not the frame: a 1280x720 window
    // with a title bar and borders draws 1264x681 and the difference shows up as
    // a picture that is not the size the scene was framed for.
    RECT rect = {0, 0, width, height};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    HWND window = CreateWindowExW(0, kWindowClass, L"Nawah", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                  rect.bottom - rect.top, nullptr, nullptr,
                                  static_cast<HINSTANCE>(instance_), nullptr);
    if (window == nullptr) {
        std::fprintf(stderr, "windows: CreateWindowEx failed (%lu)\n", GetLastError());
        return false;
    }
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    window_ = window;

    RECT client;
    GetClientRect(window, &client);
    width_ = client.right - client.left;
    height_ = client.bottom - client.top;

    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    return true;
}

bool WindowsPlatform::CreateContext(bool warp) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC getPlatformDisplay =
        reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));

    EGLDisplay display = EGL_NO_DISPLAY;
    if (getPlatformDisplay != nullptr) {
        const EGLint deviceType = warp ? EGL_PLATFORM_ANGLE_DEVICE_TYPE_D3D_WARP_ANGLE
                                       : EGL_PLATFORM_ANGLE_DEVICE_TYPE_HARDWARE_ANGLE;
        const EGLint displayAttributes[] = {
            EGL_PLATFORM_ANGLE_TYPE_ANGLE, EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE,
            EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE, deviceType,
            EGL_NONE,
        };
        display = getPlatformDisplay(EGL_PLATFORM_ANGLE_ANGLE, EGL_DEFAULT_DISPLAY, displayAttributes);
    }
    // An older ANGLE answers only the plain entry point, and it defaults to the
    // hardware device anyway.
    if (display == EGL_NO_DISPLAY) display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY) {
        std::fprintf(stderr, "windows: no EGL display - is libEGL.dll beside the exe?\n");
        return false;
    }

    EGLint major = 0;
    EGLint minor = 0;
    if (!eglInitialize(display, &major, &minor)) {
        std::fprintf(stderr, "windows: eglInitialize failed (0x%x)\n", eglGetError());
        return false;
    }
    eglBindAPI(EGL_OPENGL_ES_API);

    // Multisampling is asked for and then dropped if the device will not give
    // it: the renderer draws thin geometry (kerbs, rails, marking lines) and
    // every one of them stair-steps without it.
    int samples = EnvInt("NAWAH_MSAA", 4);
    if (samples != 0 && (samples < 2 || samples > 8)) samples = 4;

    EGLConfig config = nullptr;
    EGLint configCount = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const EGLint configAttributes[] = {
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_DEPTH_SIZE, 24,
            EGL_SAMPLE_BUFFERS, samples > 0 ? 1 : 0,
            EGL_SAMPLES, samples,
            EGL_NONE,
        };
        if (eglChooseConfig(display, configAttributes, &config, 1, &configCount) && configCount >= 1) {
            break;
        }
        if (samples == 0) break;
        std::fprintf(stderr, "windows: no %d-sample config, asking for none\n", samples);
        samples = 0;
    }
    if (configCount < 1) {
        std::fprintf(stderr, "windows: no EGL config with a GL ES 3 window surface\n");
        eglTerminate(display);
        return false;
    }

    EGLSurface surface = eglCreateWindowSurface(display, config,
                                                reinterpret_cast<EGLNativeWindowType>(window_), nullptr);
    if (surface == EGL_NO_SURFACE) {
        std::fprintf(stderr, "windows: eglCreateWindowSurface failed (0x%x)\n", eglGetError());
        eglTerminate(display);
        return false;
    }

    const EGLint contextAttributes[] = {
        EGL_CONTEXT_MAJOR_VERSION, 3,
        EGL_CONTEXT_MINOR_VERSION, 0,
        EGL_NONE,
    };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
    if (context == EGL_NO_CONTEXT) {
        std::fprintf(stderr, "windows: eglCreateContext failed (0x%x)\n", eglGetError());
        eglDestroySurface(display, surface);
        eglTerminate(display);
        return false;
    }
    if (!eglMakeCurrent(display, surface, surface, context)) {
        std::fprintf(stderr, "windows: eglMakeCurrent failed (0x%x)\n", eglGetError());
        eglDestroyContext(display, context);
        eglDestroySurface(display, surface);
        eglTerminate(display);
        return false;
    }

    // One frame per screen refresh, and a frame that costs less than a refresh
    // leaves the core idle instead of spinning it at a thousand frames a second.
    eglSwapInterval(display, 1);

    display_ = display;
    surface_ = surface;
    context_ = context;
    return true;
}

void WindowsPlatform::ReleaseContext() {
    if (display_ == nullptr) return;
    EGLDisplay display = static_cast<EGLDisplay>(display_);
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (context_ != nullptr) eglDestroyContext(display, static_cast<EGLContext>(context_));
    if (surface_ != nullptr) eglDestroySurface(display, static_cast<EGLSurface>(surface_));
    eglTerminate(display);
    display_ = nullptr;
    surface_ = nullptr;
    context_ = nullptr;
}

void WindowsPlatform::ApplySceneFromCommandLine() {
    // The engine reads NAWAH_SCENE and its built-in default, and main() takes no
    // arguments. A path on the command line is the shortest thing to type, so
    // the platform passes it on through the override the page already uses.
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) return;
    for (int i = 1; i < argc; ++i) {
        if (wcsstr(argv[i], L".nawah") == nullptr) continue;
        char path[1024];
        const int written = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, path, sizeof(path) - 1, nullptr, nullptr);
        if (written > 0) {
            path[sizeof(path) - 1] = '\0';
            NawahSetSceneOverride(path);
        }
        break;
    }
    LocalFree(argv);
}

void WindowsPlatform::Shutdown() {
    ReleaseContext();
    if (window_ != nullptr) {
        SetWindowLongPtrW(static_cast<HWND>(window_), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(window_));
        window_ = nullptr;
    }
    if (instance_ != nullptr) {
        UnregisterClassW(kWindowClass, static_cast<HINSTANCE>(instance_));
        instance_ = nullptr;
    }
    running_ = false;
}

bool WindowsPlatform::PumpEvents() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            running_ = false;
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (!running_) return false;

    // Keys become the engine's numbers once per frame, here rather than in the
    // message handler: a frame that arrives between a key down and a key up must
    // still see the key held.
    input_.moveForward = (keyForward_ ? 1.0f : 0.0f) - (keyBack_ ? 1.0f : 0.0f);
    input_.moveRight = (keyRight_ ? 1.0f : 0.0f) - (keyLeft_ ? 1.0f : 0.0f);
    input_.moveUp = (keyUp_ ? 1.0f : 0.0f) - (keyDown_ ? 1.0f : 0.0f);
    input_.sprint = keySprint_;
    return true;
}

void WindowsPlatform::SwapBuffers() {
    if (display_ == nullptr || surface_ == nullptr) return;
    if (!eglSwapBuffers(static_cast<EGLDisplay>(display_), static_cast<EGLSurface>(surface_))) {
        // Said once per failure is enough: a lost device repeats this every frame
        // and a page of identical lines hides the first one.
        static bool reported = false;
        if (!reported) {
            std::fprintf(stderr, "windows: eglSwapBuffers failed (0x%x)\n", eglGetError());
            reported = true;
        }
    }
}

double WindowsPlatform::TimeSeconds() const { return NowSeconds(); }

const Input& WindowsPlatform::GetInput() const {
    frameInput_ = input_;
    input_.lookDeltaX = 0.0f;
    input_.lookDeltaY = 0.0f;
    input_.recenter = false;
    return frameInput_;
}

bool WindowsPlatform::LoadFile(const char* path, std::vector<unsigned char>* out) {
    std::FILE* file = std::fopen(path, "rb");
    if (file == nullptr) {
        // Not an error worth a message here: the engine names the file it could
        // not load and what it did about it.
        return false;
    }
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size <= 0) {
        std::fclose(file);
        return false;
    }
    out->resize(static_cast<size_t>(size));
    const size_t read = std::fread(out->data(), 1, static_cast<size_t>(size), file);
    std::fclose(file);
    return read == static_cast<size_t>(size);
}

void WindowsPlatform::OnClose() {
    running_ = false;
    PostQuitMessage(0);
}

void WindowsPlatform::OnResize(int width, int height) {
    // A minimised window reports 0x0, and a framebuffer of no pixels is not a
    // frame: keep the last size that was real.
    if (width < 1 || height < 1) return;
    width_ = width;
    height_ = height;
}

void WindowsPlatform::OnKey(int virtualKey, bool down) {
    switch (virtualKey) {
    case 'W': keyForward_ = down; break;
    case 'S': keyBack_ = down; break;
    case 'A': keyLeft_ = down; break;
    case 'D': keyRight_ = down; break;
    case 'E': keyUp_ = down; break;
    case 'Q': keyDown_ = down; break;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT: keySprint_ = down; break;
    case 'R':
        // Recentre is an event, not a state: only the press counts.
        if (down) input_.recenter = true;
        break;
    case VK_ESCAPE:
        if (down) {
            // The pointer is captured while looking; the first Escape gives it
            // back, the second closes the window.
            if (looking_) {
                looking_ = false;
                ReleaseCapture();
                ShowCursor(TRUE);
            } else {
                OnClose();
            }
        }
        break;
    default: break;
    }
}

void WindowsPlatform::OnMouseButton(bool down) {
    looking_ = down;
    if (down) {
        SetCapture(static_cast<HWND>(window_));
        ShowCursor(FALSE);
        POINT point;
        if (GetCursorPos(&point)) {
            lastMouseX_ = point.x;
            lastMouseY_ = point.y;
        }
    } else {
        ReleaseCapture();
        ShowCursor(TRUE);
    }
}

void WindowsPlatform::OnMouseMove(int x, int y) {
    (void)x;
    (void)y;
    if (!looking_) return;
    // Screen coordinates rather than client ones: the camera keeps turning when
    // the pointer reaches the edge of the window instead of stopping there, and
    // the cursor is hidden anyway.
    POINT point;
    if (!GetCursorPos(&point)) return;
    input_.lookDeltaX += static_cast<float>(point.x - lastMouseX_);
    input_.lookDeltaY += static_cast<float>(point.y - lastMouseY_);
    lastMouseX_ = point.x;
    lastMouseY_ = point.y;
}

void WindowsPlatform::OnFocusLost() {
    // Alt-Tab with W held must not leave the camera walking forward forever, and
    // the pointer has to come back with the focus.
    keyForward_ = keyBack_ = keyLeft_ = keyRight_ = keyUp_ = keyDown_ = keySprint_ = false;
    if (looking_) {
        looking_ = false;
        ReleaseCapture();
        ShowCursor(TRUE);
    }
}

} // namespace nawah

// The engine's one platform entry point. Defined here rather than in
// platform/PlatformFactory.cpp so that file needs no Windows branch at all: the
// Windows target simply does not compile it.
namespace nawah {

Platform* CreatePlatform() { return new WindowsPlatform(); }

} // namespace nawah
