#include "NativePlatform.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

namespace nawah {

namespace {

int EnvInt(const char* name, int fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0') return fallback;
    const int parsed = std::atoi(value);
    return parsed > 0 ? parsed : fallback;
}

} // namespace

NativePlatform::NativePlatform()
    : display_(nullptr), context_(nullptr), framebuffer_(0), colorBuffer_(0), depthBuffer_(0),
      width_(0), height_(0), frame_(0), rendered_(0), frameCount_(3), animate_(true) {}

bool NativePlatform::Init() {
    width_ = EnvInt("NAWAH_WIDTH", 1280);
    height_ = EnvInt("NAWAH_HEIGHT", 720);
    frameCount_ = EnvInt("NAWAH_FRAMES", 3);
    fps_ = EnvInt("NAWAH_FPS", 30);
    startFrame_ = EnvInt("NAWAH_START", 0);
    step_ = EnvInt("NAWAH_STEP", 1);
    animate_ = EnvInt("NAWAH_STATIC", 0) == 0;
    const char* out = std::getenv("NAWAH_OUT");
    outputPrefix_ = (out != nullptr && *out != '\0') ? out : "frame";

    // Surfaceless: no window, no display server, just a context. Mesa's software
    // rasteriser provides it on a machine with no GPU at all.
    PFNEGLGETPLATFORMDISPLAYEXTPROC getPlatformDisplay =
        reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));

    EGLDisplay display = EGL_NO_DISPLAY;
    if (getPlatformDisplay != nullptr) {
        display = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    }
    if (display == EGL_NO_DISPLAY) display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY) {
        std::fprintf(stderr, "native: no EGL display\n");
        return false;
    }

    EGLint major = 0, minor = 0;
    if (!eglInitialize(display, &major, &minor)) {
        std::fprintf(stderr, "native: eglInitialize failed (0x%x)\n", eglGetError());
        return false;
    }
    eglBindAPI(EGL_OPENGL_ES_API);

    const EGLint configAttributes[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_NONE,
    };
    EGLConfig config;
    EGLint configCount = 0;
    if (!eglChooseConfig(display, configAttributes, &config, 1, &configCount) || configCount < 1) {
        std::fprintf(stderr, "native: no EGL config\n");
        return false;
    }

    const EGLint contextAttributes[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
    if (context == EGL_NO_CONTEXT) {
        std::fprintf(stderr, "native: eglCreateContext failed (0x%x)\n", eglGetError());
        return false;
    }
    if (!eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
        std::fprintf(stderr, "native: eglMakeCurrent failed (0x%x)\n", eglGetError());
        return false;
    }

    display_ = display;
    context_ = context;

    if (const char* ss = std::getenv("NAWAH_SS")) {
        ss_ = std::atoi(ss);
        if (ss_ < 1) ss_ = 1;
        if (ss_ > 4) ss_ = 4;
    }

    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glGenRenderbuffers(1, &colorBuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, colorBuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, Width(), Height());
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorBuffer_);
    glGenRenderbuffers(1, &depthBuffer_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthBuffer_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, Width(), Height());
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthBuffer_);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "native: framebuffer is incomplete\n");
        return false;
    }

    std::fprintf(stderr, "native: %dx%d on %s\n", Width(), Height(), reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    return true;
}

void NativePlatform::Shutdown() {
    if (depthBuffer_ != 0) { glDeleteRenderbuffers(1, &depthBuffer_); depthBuffer_ = 0; }
    if (colorBuffer_ != 0) { glDeleteRenderbuffers(1, &colorBuffer_); colorBuffer_ = 0; }
    if (framebuffer_ != 0) { glDeleteFramebuffers(1, &framebuffer_); framebuffer_ = 0; }
    if (context_ != nullptr) {
        eglMakeCurrent(static_cast<EGLDisplay>(display_), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(static_cast<EGLDisplay>(display_), static_cast<EGLContext>(context_));
        eglTerminate(static_cast<EGLDisplay>(display_));
        context_ = nullptr;
    }
}

bool NativePlatform::PumpEvents() {
    if (rendered_ >= frameCount_) return false;

    input_ = Input();
    if (animate_ && frame_ > 0) {
        // A short scripted flight: forward, and turning a little each frame, so
        // consecutive frames are visibly different. If they are not, the camera
        // or the matrices are wrong.
        input_.moveForward = 1.0f;
        input_.sprint = true;
        input_.lookDeltaX = 1.5f;
    }
    return true;
}

void NativePlatform::SwapBuffers() {
    WriteFrame();
    // One line per frame, so a benchmark reads frame time from the run itself
    // instead of from wall clock divided by frames, which hides the first frame
    // and the load behind a mean.
    {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        if (!benchStarted_) {
            // The first frame has no previous frame to be measured against: its
            // start was the scene load, and counting that as a frame time made a
            // benchmark report a six-figure first frame.
            benchStarted_ = true;
            benchFrames_ = 0;
            benchTotalMs_ = 0.0;
            benchLast_ = now;
            std::fprintf(stderr, "bench: frame %d (first frame, not timed)\n", frame_);
        } else {
            const double ms = std::chrono::duration<double, std::milli>(now - benchLast_).count();
            benchLast_ = now;
            ++benchFrames_;
            benchTotalMs_ += ms;
            std::fprintf(stderr, "bench: frame %d took %.1f ms\n", frame_, ms);
        }
    }
    // A step larger than one renders a still every N frames of the move, which is
    // how a path is checked before committing to a whole sequence.
    frame_ += step_;
    ++rendered_;
}

double NativePlatform::TimeSeconds() const {
    // A fixed step, not the wall clock: two runs must produce identical frames.
    return static_cast<double>(frame_ + startFrame_) / static_cast<double>(fps_);
}

bool NativePlatform::LoadFile(const char* path, std::vector<unsigned char>* out) {
    std::FILE* file = std::fopen(path, "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "native: could not open '%s'\n", path);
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

bool NativePlatform::WriteFrame() {
    // Supersampled: the frame is drawn at ss_ times the output size and box
    // filtered down here. Every edge in a 1280x720 frame stair-stepped, and that
    // is what made the render read as cheap - it is not a geometry, material or
    // lighting problem. The cost is pixels, and on this renderer the frame cost
    // is startup, not pixels, so it is nearly free.
    const int rw = Width();
    const int rh = Height();
    std::vector<unsigned char> big(static_cast<size_t>(rw) * static_cast<size_t>(rh) * 4);
    glReadPixels(0, 0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, big.data());

    std::vector<unsigned char> pixels(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 4);
    const int taps = ss_ * ss_;
    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            int acc[3] = {0, 0, 0};
            for (int sy = 0; sy < ss_; ++sy) {
                for (int sx = 0; sx < ss_; ++sx) {
                    const size_t index = (static_cast<size_t>(y * ss_ + sy) * static_cast<size_t>(rw) + static_cast<size_t>(x * ss_ + sx)) * 4;
                    acc[0] += big[index];
                    acc[1] += big[index + 1];
                    acc[2] += big[index + 2];
                }
            }
            const size_t out = (static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)) * 4;
            pixels[out] = static_cast<unsigned char>(acc[0] / taps);
            pixels[out + 1] = static_cast<unsigned char>(acc[1] / taps);
            pixels[out + 2] = static_cast<unsigned char>(acc[2] / taps);
            pixels[out + 3] = 255;
        }
    }

    char path[512];
    std::snprintf(path, sizeof(path), "%s-%04d.ppm", outputPrefix_.c_str(), frame_ + startFrame_);
    std::FILE* file = std::fopen(path, "wb");
    if (file == nullptr) {
        std::fprintf(stderr, "native: could not write '%s'\n", path);
        return false;
    }
    std::fprintf(file, "P6\n%d %d\n255\n", width_, height_);
    for (int y = height_ - 1; y >= 0; --y) {   // OpenGL reads bottom-up
        for (int x = 0; x < width_; ++x) {
            const unsigned char* pixel = &pixels[(static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)) * 4];
            std::fwrite(pixel, 1, 3, file);
        }
    }
    std::fclose(file);
    std::fprintf(stderr, "native: wrote %s\n", path);
    return true;
}

} // namespace nawah
