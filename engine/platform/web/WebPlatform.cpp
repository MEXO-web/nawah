#include "WebPlatform.h"

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

namespace nawah {

namespace {
double NowSeconds() { return emscripten_get_now() * 0.001; }

// The CSS size of the canvas, falling back to the visual viewport, which is the
// one that accounts for Safari's address bar on an iPhone.
bool CssSize(double* outW, double* outH) {
    double w = 0.0, h = 0.0;
    if (emscripten_get_element_css_size("#canvas", &w, &h) != EMSCRIPTEN_RESULT_SUCCESS ||
        w < 1.0 || h < 1.0) {
        w = EM_ASM_DOUBLE(return (window.visualViewport ? window.visualViewport.width : window.innerWidth););
        h = EM_ASM_DOUBLE(return (window.visualViewport ? window.visualViewport.height : window.innerHeight););
    }
    if (w < 1.0 || h < 1.0) return false;
    *outW = w;
    *outH = h;
    return true;
}
} // namespace

WebPlatform::WebPlatform() : width_(0), height_(0) {}

bool WebPlatform::Init() {
    // Give the page one layout pass before asking it how big the canvas is.
    emscripten_sleep(0);
    ResizeIfNeeded();

    if (width_ < 1 || height_ < 1) {
        width_ = 1280;
        height_ = 720;
        emscripten_set_canvas_element_size("#canvas", width_, height_);
    }
    return true;
}

void WebPlatform::ResizeIfNeeded() {
    double cssW = 0.0, cssH = 0.0;
    if (!CssSize(&cssW, &cssH)) return;   // keep the last good size, never go to zero

    // A phone at ratio 3 would ask for a drawing buffer nine times the pixels.
    double ratio = emscripten_get_device_pixel_ratio();
    if (ratio < 1.0) ratio = 1.0;
    if (ratio > 2.0) ratio = 2.0;

    const int w = static_cast<int>(cssW * ratio);
    const int h = static_cast<int>(cssH * ratio);
    if (w < 1 || h < 1) return;
    if (w == width_ && h == height_) return;

    width_ = w;
    height_ = h;
    emscripten_set_canvas_element_size("#canvas", width_, height_);
}

bool WebPlatform::PumpEvents() {
    // A browser has no blocking loop: the page must return to the event loop for
    // the frame to be composited. emscripten_sleep yields here and resumes on the
    // next turn, which keeps the while-loop in main.cpp exactly as it is on
    // Android. This is the only concession the web build makes, and it is
    // contained entirely in this file.
    emscripten_sleep(0);
    ResizeIfNeeded();
    return true;
}

void WebPlatform::SwapBuffers() {
    // WebGL2 presents at the end of the frame on its own. Nothing to do.
}

void WebPlatform::Shutdown() {}

double WebPlatform::TimeSeconds() const { return NowSeconds(); }

} // namespace nawah
