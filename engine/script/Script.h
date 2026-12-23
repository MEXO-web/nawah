#pragma once
#include <string>

struct lua_State;

namespace nawah {

class Platform;
class Scene;
class Model;
class Renderer;
struct Input;

// A Lua 5.4 layer over the engine.
//
// The point of it is not to script effects, it is to make the engine an engine:
// a scene can carry a .lua file, that file gets onStart() once and onUpdate(dt)
// every frame, and from it the scene, the camera and the input are reachable.
// Everything else a scripting layer might want (assets, physics, entities) hangs
// off the same host when those exist.
//
// A script that throws does not take the engine down: the error is printed once,
// the script is disabled, and the frame loop keeps running. That matters more
// with a library of models from all over the internet than it does for one tidy
// scene.
class ScriptHost {
public:
    struct Context {
        Scene* scene = nullptr;
        const Model* model = nullptr;
        const Renderer* renderer = nullptr;
        const Input* input = nullptr;
        double time = 0.0;
        double delta = 0.0;
        // Per-instance mode, by node name. The engine supplies these so the script
        // layer does not have to know how nodes are stored; both return false when
        // the node does not exist, and the engine sets its own loud error.
        const char* (*nodeMode)(const char* name) = nullptr;
        bool (*setNodeMode)(const char* name, const char* mode) = nullptr;
        const char* (*nodeError)() = nullptr;
        // The walker and the collision query. The engine owns them; the script
        // layer only asks, so a script cannot reach into the scene's storage.
        void (*walkerEnable)(double x, double y, double z) = nullptr;
        void (*walkerDrive)(double dx, double dz) = nullptr;
        void (*walkerPosition)(double* x, double* y, double* z) = nullptr;
        bool (*walkerGrounded)() = nullptr;
        // Whether the camera rides on the walker. Off is what a third-person
        // capture needs: the body is drawn where the walker is, and the scene's
        // own camera looks at it.
        void (*walkerFollow)(bool on) = nullptr;
        // Place a piece into the running scene. Returns false and leaves the
        // reason in nodeError when the file cannot be read or uploaded.
        bool (*placeModel)(const char* path, double x, double y, double z, double rotYDegrees) = nullptr;
        // The crowd. The engine walks the bodies and plays the clips; the script
        // says who is on the pavement and where they go. A person is an index.
        int (*personSpawn)(const char* path, double x, double z) = nullptr;
        bool (*personRoute)(int index, const double* points, int count, double speed) = nullptr;
        // people.stride(index, metres): how far this person's walk clip carries
        // them in one cycle, which is what stops the feet sliding.
        bool (*personStride)(int index, double metres) = nullptr;
        // people.scale / people.tint: one scan, a street of different people.
        bool (*personScale)(int index, double metres) = nullptr;
        bool (*personTint)(int index, double r, double g, double b) = nullptr;
        bool (*personPause)(int index, double seconds) = nullptr;
        // people.phase(index, seconds): where in the walk cycle this person
        // starts, so a pavement does not step in unison.
        bool (*personPhase)(int index, double seconds) = nullptr;
        // people.talkWith(a, b): two people stop, face each other and take turns
        // talking, with silences between the turns.
        bool (*peopleTalk)(int first, int second) = nullptr;
        int (*personCount)() = nullptr;
        // A car: the same route walker with no skeleton, so it is drawn moving
        // and its wheels do not turn. Traffic, not animation.
        int (*vehicleSpawn)(const char* path, double x, double z) = nullptr;
        // Stage a moment: "smoke", "talk", "idle" or "walk" for N seconds.
        bool (*personBehaviour)(int index, const char* behaviour, double seconds) = nullptr;
        // Read a crowd file written by whoever built the map: spawn points, routes
        // and cars, so the people are not baked into this engine's scene.
        int (*crowdLoad)(const char* path) = nullptr;
        int (*overlapCount)(double x0, double y0, double z0, double x1, double y1, double z1) = nullptr;
    };

    ScriptHost() : state_(nullptr), active_(false), failed_(false) {}
    ~ScriptHost();

    bool Load(Platform& platform, const std::string& path, std::string* error);
    void Start();
    void Update(double deltaSeconds);
    void Shutdown();

    bool Active() const { return active_; }
    const std::string& Path() const { return path_; }
    const std::string& LastError() const { return lastError_; }

    // Set once by the engine, before Load.
    void SetContext(const Context& context) { context_ = context; }

private:
    bool ReportError(const char* stage);
    void PushContext();

    lua_State* state_;
    Context context_;
    bool active_;
    bool failed_;
    std::string path_;
    std::string lastError_;
};

} // namespace nawah
