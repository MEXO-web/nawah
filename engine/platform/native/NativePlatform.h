#pragma once
#include <chrono>
#include <string>

#include "../Platform.h"

namespace nawah {

// Offscreen renderer for machines without a window: an EGL context on the
// surfaceless platform, drawing into a framebuffer object, reading each frame
// back to a PPM file.
//
// It exists so the C++ can be checked without a browser and without a phone: run
// it, look at the frames it writes, and know the renderer is sound before the
// WebAssembly build is involved at all. The camera flies a fixed script so two
// runs produce the same frames.
//
// Environment:
//   NAWAH_WIDTH, NAWAH_HEIGHT   framebuffer size (default 1280x720)
//   NAWAH_FRAMES                frames to render before exiting (default 3)
//   NAWAH_OUT                   output prefix (default frame -> frame-000.ppm)
//   NAWAH_STATIC                1 keeps the camera still
class NativePlatform : public Platform {
public:
    NativePlatform();

    bool Init() override;
    void Shutdown() override;
    bool PumpEvents() override;
    void SwapBuffers() override;

    // The render surface is ss_ times the output size; WriteFrame box filters
    // it down. See the note there.
    int Width() const override { return width_ * ss_; }
    int Height() const override { return height_ * ss_; }
    double TimeSeconds() const override;
    bool HasScriptedTime() const override { return true; }
    bool LoadFile(const char* path, std::vector<unsigned char>* out) override;
    const Input& GetInput() const override { return input_; }

private:
    bool WriteFrame();

    void* display_;
    void* context_;
    int ss_ = 2;
    unsigned int framebuffer_;
    unsigned int colorBuffer_;
    unsigned int depthBuffer_;
    int width_;
    int height_;
    int frame_;
    int rendered_;
    int frameCount_;
    int fps_;
    int startFrame_;
    int step_;
    bool animate_;
    std::string outputPrefix_;
    Input input_;
    // Per-frame timings for the benchmark, printed as the frames are drawn.
    bool benchStarted_ = false;
    std::chrono::steady_clock::time_point benchStart_;
    std::chrono::steady_clock::time_point benchLast_;
    int benchFrames_ = 0;
    double benchTotalMs_ = 0.0;
};

} // namespace nawah
