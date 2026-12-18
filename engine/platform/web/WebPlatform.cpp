#include "WebPlatform.h"

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

namespace nawah {

namespace {
double NowSeconds() { return emscripten_get_now() * 0.001; }
} // namespace

WebPlatform::WebPlatform() : width_(0), height_(0) {}

bool WebPlatform::Init() {
    // The canvas is the one in the shell page. The GL context is created by
    // Emscripten on the first GL call, as a WebGL2 context.
    ReadCanvasSize();
    if (width_ <= 0 || height_ <= 0) {
        width_ = 1280;
        height_ = 720;
    }
    return true;
}

void WebPlatform::ReadCanvasSize() {
    int w = 0, h = 0;
    if (emscripten_get_canvas_element_size("#canvas", &w, &h) != EMSCRIPTEN_RESULT_SUCCESS) {
        w = 0;
        h = 0;
    }
    // On a phone the CSS size and the drawing buffer differ; draw at the CSS size
    // scaled by the device pixel ratio so the cube is not blurry.
    const double ratio = emscripten_get_device_pixel_ratio();
    if (w > 0 && h > 0) {
        width_  = static_cast<int>(w * ratio);
        height_ = static_cast<int>(h * ratio);
        emscripten_set_canvas_element_size("#canvas", width_, height_);
    }
}

bool WebPlatform::PumpEvents() {
    // A browser has no blocking loop: the page must return to the event loop for
    // the frame to be composited. emscripten_sleep yields here and resumes on the
    // next turn, which keeps the while-loop in main.cpp exactly as it is on
    // Android. This is the only concession the web build makes, and it is
    // contained entirely in this file.
    emscripten_sleep(0);

    // A resized window or a rotated phone changes the drawing buffer.
    int w = 0, h = 0;
    if (emscripten_get_canvas_element_size("#canvas", &w, &h) == EMSCRIPTEN_RESULT_SUCCESS) {
        const double ratio = emscripten_get_device_pixel_ratio();
        const int scaledW = static_cast<int>(w * ratio);
        const int scaledH = static_cast<int>(h * ratio);
        if (scaledW != width_ || scaledH != height_) {
            width_  = scaledW;
            height_ = scaledH;
            emscripten_set_canvas_element_size("#canvas", width_, height_);
        }
    }
    return true;
}

void WebPlatform::SwapBuffers() {
    // WebGL2 presents at the end of the frame on its own. Nothing to do.
}

void WebPlatform::Shutdown() {}

double WebPlatform::TimeSeconds() const { return NowSeconds(); }

} // namespace nawah
