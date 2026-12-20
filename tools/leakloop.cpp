// Repeated Renderer create/destroy with a GL object census. Same question as
// the web path: do the objects a renderer owns come back on the next cycle?
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <unistd.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include "asset/Gltf.h"
#include "render/Model.h"
#include "render/Renderer.h"
#include "scene/Scene.h"
#include "scene/SceneFile.h"

static bool ReadFile(const char* path, std::vector<unsigned char>* out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    out->resize(n > 0 ? (size_t)n : 0);
    size_t got = n > 0 ? std::fread(out->data(), 1, (size_t)n, f) : 0;
    std::fclose(f); out->resize(got); return true;
}
static bool Loader(void*, const char* path, std::vector<unsigned char>* out) { return ReadFile(path, out); }

static int LiveTextures() { int c = 0; std::printf("  tex:"); for (GLuint i = 1; i < 1024; ++i) if (glIsTexture(i)) { ++c; std::printf(" %u", i); } std::printf("\n"); return c; }
static int LivePrograms() { int c = 0; for (GLuint i = 1; i < 1024; ++i) if (glIsProgram(i)) ++c; return c; }
static int LiveFbos()     { int c = 0; for (GLuint i = 1; i < 1024; ++i) if (glIsFramebuffer(i)) ++c; return c; }
static int LiveBuffers()  { int c = 0; for (GLuint i = 1; i < 1024; ++i) if (glIsBuffer(i)) ++c; return c; }
static int LiveVaos()     { int c = 0; for (GLuint i = 1; i < 1024; ++i) if (glIsVertexArray(i)) ++c; return c; }

static bool InitGl() {
    PFNEGLGETPLATFORMDISPLAYEXTPROC gpd =
        reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay d = gpd ? gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint ma = 0, mi = 0;
    if (!eglInitialize(d, &ma, &mi)) return false;
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint ca[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                         EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,24,EGL_NONE};
    EGLConfig cfg; EGLint n = 0;
    if (!eglChooseConfig(d, ca, &cfg, 1, &n) || n < 1) return false;
    const EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,0,EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, xa);
    return c != EGL_NO_CONTEXT && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c);
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: leakloop <model.glb> [cycles]\n"); return 2; }
    const int cycles = argc > 2 ? std::atoi(argv[2]) : 6;
    if (!InitGl()) { std::fprintf(stderr, "no GL\n"); return 3; }
    std::printf("cycle tex prog fbo buf vao\n");
    for (int k = 0; k < cycles; ++k) {
        {
            nawah::Renderer renderer;
            if (!renderer.Init()) { std::fprintf(stderr, "renderer init failed\n"); return 4; }
            std::vector<unsigned char> bytes;
            std::string base(argv[1]);
            const size_t slash = base.find_last_of('/');
            base = slash == std::string::npos ? std::string() : base.substr(0, slash + 1);
            ReadFile(argv[1], &bytes);
            nawah::GltfModel gltf;
            std::string error;
            nawah::Model* model = nullptr;
            if (gltf.Load(std::move(bytes), base, Loader, nullptr, &error)) {
                model = new nawah::Model();
                if (!model->Upload(gltf, 256, &error)) { delete model; model = nullptr; }
                else model->SetPlacement(nawah::Mat4());
            }
            nawah::SceneDescription desc;
            nawah::Scene scene;
            scene.Apply(desc);
            nawah::Vec3 lo(-10,-10,-10), hi(10,10,10);
            if (model) { lo = model->BoundsMin(); hi = model->BoundsMax(); scene.FrameBounds(lo, hi); }
            std::vector<nawah::Model*> models;
            if (model) models.push_back(model);
            renderer.RenderProbe(models, nawah::Vec3(0,2,0), scene.GetLight(), scene.GetSky(), lo, hi);
            renderer.BeginFrame(320, 180);
            renderer.DrawSky(scene.GetCamera(), scene.GetSky(), scene.GetLight());
            renderer.DrawModels(models, scene.GetCamera(), scene.GetLight(), scene.GetSky(), lo, hi);
            renderer.EndFrame();
            glFinish();
            delete model;
            renderer.Shutdown();
        }
        glFinish();
        std::printf("%d %d %d %d %d %d\n", k + 1, LiveTextures(), LivePrograms(), LiveFbos(), LiveBuffers(), LiveVaos());
        std::fflush(stdout);
    }
    return 0;
}
