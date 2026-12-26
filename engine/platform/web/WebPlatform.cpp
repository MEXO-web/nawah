#include "WebPlatform.h"
#include <string>

// The engine pauses when nothing changes, so a frame drawn at the old size stays
// on screen after the canvas is resized under it - a picture drawn to a viewport
// taller than the buffer, which reads as sky. A resize is a reason to draw.
extern "C" void NawahRequestFrame(void);
#include "../../render/Quality.h"

#include <cstdio>
#include <cstring>

#include <emscripten/emscripten.h>
#include <emscripten/fetch.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>

namespace nawah {

// The context's own answer about multisampling, and what was asked for.
int g_contextSamples = 0;
int g_antialiasAsked = -1;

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

// One platform instance exists, and the page needs to reach it to push input in.
WebPlatform* g_platform = nullptr;
} // namespace

WebPlatform::WebPlatform() : width_(0), height_(0), context_(0) { g_platform = this; }

bool WebPlatform::Init() {
    // ?scene=scenes/street-real.nawah opens another scene from the page. The
    // browser has no environment to set, so the query string is the flag.
    EM_ASM({
        try {
            var wanted = new URLSearchParams(location.search).get('scene');
            if (wanted && Module && typeof Module.ccall === 'function') {
                Module.ccall('NawahSetSceneOverride', null, ['string'], [wanted]);
            }
        } catch (error) {}
    });

    // Give the page one layout pass before asking it how big the canvas is.
    emscripten_sleep(0);
    ResizeIfNeeded();

    if (width_ < 1 || height_ < 1) {
        width_ = 1280;
        height_ = 720;
        emscripten_set_canvas_element_size("#canvas", width_, height_);
    }

    // Ask for the context explicitly instead of hoping the runtime makes one.
    // WebGL2 is the browser's OpenGL ES 3; there is no fallback, because every
    // shader here is #version 300 es.
    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2;
    attributes.minorVersion = 0;
    attributes.depth = EM_TRUE;
    attributes.stencil = EM_FALSE;
    // Multisampling is the first thing to go on a phone that cannot afford it:
    // four samples means four times the colour and depth work for every pixel,
    // and on a 720p screen at this pixel density the difference is hard to see.
    // The device tier decides; a desktop keeps it.
    attributes.antialias = (nawah::g_quality.tierNumber <= 0) ? EM_FALSE : EM_TRUE;
    attributes.alpha = EM_FALSE;
    // True, not false. With it false the browser is free to clear the drawing
    // buffer as soon as the frame is composited, and then canvas.toDataURL()
    // hands back an empty image: a project's own thumbnail comes out blank even
    // though the frame was drawn. The cost is one buffer that is not recycled.
    attributes.preserveDrawingBuffer = EM_TRUE;
    attributes.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;

    context_ = emscripten_webgl_create_context("#canvas", &attributes);
    if (context_ <= 0) {
        std::fprintf(stderr, "web: WebGL2 context creation failed (%d)\n", context_);
        return false;
    }
    if (emscripten_webgl_make_context_current(context_) != EMSCRIPTEN_RESULT_SUCCESS) {
        std::fprintf(stderr, "web: could not make the WebGL2 context current\n");
        return false;
    }
    // What the context actually got, from the context itself. Asking the canvas
    // for its context a second time from JavaScript reported the attributes of
    // the ask rather than of the context, which made the sample count look like
    // 4 on a build that had asked for none.
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    // What the context reports, kept for the page: the ask and the answer are
    // two different facts, and the page states both rather than claiming a
    // setting the device did not give.
    g_contextSamples = static_cast<int>(samples);
    g_antialiasAsked = attributes.antialias ? 1 : 0;
    std::fprintf(stderr, "web: context %d samples (antialias %s), tier %s\n", static_cast<int>(samples),
                 attributes.antialias ? "asked on" : "asked off", nawah::g_quality.tier);
    return true;
}

void WebPlatform::ResizeIfNeeded() {
    double cssW = 0.0, cssH = 0.0;
    if (!CssSize(&cssW, &cssH)) return;   // keep the last good size, never go to zero

    // A phone at ratio 3 would ask for a drawing buffer nine times the pixels.
    // The ceiling comes from the device tier: two is where the picture stops
    // looking soft on a screen that can afford it, one is what a 720p phone
    // with a PowerVR gets, and the tier is chosen once at startup.
    double ratio = emscripten_get_device_pixel_ratio();
    if (ratio < 1.0) ratio = 1.0;
    const double cap = static_cast<double>(nawah::g_quality.ratioCap);
    if (ratio > cap) ratio = cap;

    const int w = static_cast<int>(cssW * ratio);
    const int h = static_cast<int>(cssH * ratio);
    if (w < 1 || h < 1) return;
    // Compare against the canvas itself, not only against the size we last set.
    // The Emscripten runtime resizes the element to css x deviceRatio on a resize
    // or a zoom, which silently undoes the cap: a phone at ratio 3 then draws nine
    // times the pixels while this function believes nothing has changed.
    int elementW = 0, elementH = 0;
    if (emscripten_get_canvas_element_size("#canvas", &elementW, &elementH) != EMSCRIPTEN_RESULT_SUCCESS) {
        elementW = width_;
        elementH = height_;
    }
    if (w == elementW && h == elementH && w == width_ && h == height_) return;

    width_ = w;
    height_ = h;
    emscripten_set_canvas_element_size("#canvas", width_, height_);
    // Any change of size is a reason to draw: the engine pauses when nothing
    // changes, and a paused engine keeps the last frame, which was drawn to the
    // size before this one.
    NawahRequestFrame();
    // What the element ends up at, after the set: the page's own layout can win
    // (the editor's dock shrinks the canvas when it appears), and drawing to a
    // viewport taller than the buffer puts the street above the screen and
    // leaves sky. Read it back and believe it.
    int gotW = 0, gotH = 0;
    if (emscripten_get_canvas_element_size("#canvas", &gotW, &gotH) == EMSCRIPTEN_RESULT_SUCCESS &&
        gotW > 0 && gotH > 0 && (gotW != width_ || gotH != height_)) {
        width_ = gotW;
        height_ = gotH;
        NawahRequestFrame();
    }
    // Say it once per change: a drawing buffer at the wrong size is the difference
    // between a phone frame and a slideshow, and it is invisible in the picture.
    std::fprintf(stderr, "web: canvas %dx%d from %.0fx%.0f css at ratio %.2f (device says %.2f)\n",
                 w, h, cssW, cssH, ratio, emscripten_get_device_pixel_ratio());
}

// One line, only when the numbers change: the canvas size the page reports, the
// size the engine is holding, and what the element actually is. A viewport that
// does not match the drawing buffer is invisible in the picture except as sky,
// so the numbers have to say it.
static void TraceCanvasSize(double cssW, double cssH, int elementW, int elementH, int heldW, int heldH) {
    static double lastCssW = -1, lastCssH = -1;
    static int lastElementW = -1, lastElementH = -1, lastHeldW = -1, lastHeldH = -1;
    if (cssW == lastCssW && cssH == lastCssH && elementW == lastElementW && elementH == lastElementH &&
        heldW == lastHeldW && heldH == lastHeldH) {
        return;
    }
    lastCssW = cssW; lastCssH = cssH;
    lastElementW = elementW; lastElementH = elementH;
    lastHeldW = heldW; lastHeldH = heldH;
    std::fprintf(stderr, "web: sizes css %.0fx%.0f element %dx%d engine %dx%d\n", cssW, cssH, elementW, elementH, heldW, heldH);
}

bool WebPlatform::PumpEvents() {
    // A browser has no blocking loop: the page must return to the event loop for
    // the frame to be composited. emscripten_sleep yields here and resumes on the
    // next turn, which keeps the while-loop in main.cpp exactly as it is on
    // Android and in the offscreen renderer.
    emscripten_sleep(0);
    ResizeIfNeeded();
    {
        double cssW = 0.0, cssH = 0.0;
        int elementW = 0, elementH = 0;
        CssSize(&cssW, &cssH);
        emscripten_get_canvas_element_size("#canvas", &elementW, &elementH);
        TraceCanvasSize(cssW, cssH, elementW, elementH, width_, height_);
    }
    return true;
}

void WebPlatform::SwapBuffers() {
    // WebGL2 presents at the end of the frame on its own. Nothing to do.
}

void WebPlatform::Shutdown() {}

double WebPlatform::TimeSeconds() const { return NowSeconds(); }

const Input& WebPlatform::GetInput() const {
    frameInput_ = input_;
    input_.lookDeltaX = 0.0f;
    input_.lookDeltaY = 0.0f;
    input_.recenter = false;
    return frameInput_;
}

void WebPlatform::PushLook(float deltaX, float deltaY) {
    input_.lookDeltaX += deltaX;
    input_.lookDeltaY += deltaY;
}

void WebPlatform::PushMove(float forward, float right, float up, bool sprint) {
    input_.moveForward = forward;
    input_.moveRight = right;
    input_.moveUp = up;
    input_.sprint = sprint;
}

void WebPlatform::PushRecenter() { input_.recenter = true; }

// Every file the engine loads at run time goes through LoadFile, and the browser
// caches them by URL. Without a version on the URL a published change to a scene,
// a model or a texture can be invisible for hours: a lighting change was served
// correctly and the page drew the previous scene from cache, pixel for pixel.
// The page hands the build id in before the engine starts.
std::string g_cacheBust;

extern "C" EMSCRIPTEN_KEEPALIVE void NawahSetCacheBust(const char* value) {
    g_cacheBust = value != nullptr ? value : "";
}

bool WebPlatform::LoadFile(const char* path, std::vector<unsigned char>* out) {
    struct Context {
        bool done = false;
        bool ok = false;
        std::vector<unsigned char> bytes;
    };

    Context context;
    emscripten_fetch_attr_t attr;
    emscripten_fetch_attr_init(&attr);
    std::strcpy(attr.requestMethod, "GET");
    attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
    attr.userData = &context;
    attr.onsuccess = [](emscripten_fetch_t* fetch) {
        Context* ctx = static_cast<Context*>(fetch->userData);
        ctx->bytes.assign(reinterpret_cast<const unsigned char*>(fetch->data),
                          reinterpret_cast<const unsigned char*>(fetch->data) + fetch->numBytes);
        ctx->ok = true;
        ctx->done = true;
        emscripten_fetch_close(fetch);
    };
    attr.onerror = [](emscripten_fetch_t* fetch) {
        Context* ctx = static_cast<Context*>(fetch->userData);
        std::fprintf(stderr, "nawah: fetch '%s' failed: status %d %s\n",
                     fetch->url, static_cast<int>(fetch->status),
                     fetch->statusText != nullptr ? fetch->statusText : "");
        ctx->done = true;
        emscripten_fetch_close(fetch);
    };

    // The first fetch of a page's life can be issued before the runtime has
    // settled, and comes back as an error for a file the server served. One
    // retry, then it is a real failure and worth saying so.
    // A path that already carries a query keeps it; everything else gets the
    // build id appended, so a new build is a new URL and the cache cannot answer
    // with the previous file.
    std::string url = path != nullptr ? path : "";
    if (!g_cacheBust.empty() && url.find('?') == std::string::npos) {
        url += "?v=";
        url += g_cacheBust;
    }
    for (int attempt = 0; attempt < 2 && !context.ok; ++attempt) {
        if (attempt > 0) {
            context.done = false;
            emscripten_sleep(50);
        }
        emscripten_fetch(&attr, url.c_str());

        // The fetch completes on a later turn of the browser's event loop, and
        // the engine's own loop is the only thing that can yield to it.
        while (!context.done) emscripten_sleep(8);
    }

    if (!context.ok) {
        std::fprintf(stderr, "nawah: could not load '%s' over HTTP (tried twice)\n", path);
        return false;
    }
    *out = std::move(context.bytes);
    return true;
}

} // namespace nawah

// The page pushes input straight into the platform. These are the only C entry
// points the HTML needs, and they are what the event listeners in shell.html
// call.
extern "C" {

EMSCRIPTEN_KEEPALIVE void NawahInputLook(float deltaX, float deltaY) {
    if (nawah::g_platform != nullptr) nawah::g_platform->PushLook(deltaX, deltaY);
}

EMSCRIPTEN_KEEPALIVE void NawahInputMove(float forward, float right, float up, int sprint) {
    if (nawah::g_platform != nullptr) nawah::g_platform->PushMove(forward, right, up, sprint != 0);
}

EMSCRIPTEN_KEEPALIVE void NawahInputRecenter() {
    if (nawah::g_platform != nullptr) nawah::g_platform->PushRecenter();
}

EMSCRIPTEN_KEEPALIVE int NawahContextSamples(void) { return nawah::g_contextSamples; }
EMSCRIPTEN_KEEPALIVE int NawahAntialiasAsked(void) { return nawah::g_antialiasAsked; }

} // extern "C"
