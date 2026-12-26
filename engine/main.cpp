#include "api/NawahCamera.h"
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <map>
#include <sstream>
#include <memory>
#include <string>
#include <deque>
#include <vector>

#include "asset/Gltf.h"
#include "platform/Platform.h"
#include "render/Camera.h"
#include "render/Model.h"
#include "render/Quality.h"
#include "render/Renderer.h"
#include "render/Texture.h"
#include "scene/Scene.h"
#include "scene/SceneFile.h"
#include "scene/CameraPath.h"
#include "render/Environment.h"
#include "script/Script.h"
#include "asset/Json.h"
#include "place/Placer.h"
#include "place/PieceCatalogue.h"
#include "place/SelectionLabel.h"
#include "place/StreetFile.h"

#if NAWAH_PHYSICS
#include "physics/PhysicsWorld.h"
#include "ecs/Components.h"
#endif

#if defined(__EMSCRIPTEN__)
#include <GLES3/gl3.h>
#endif

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#include <cstdint>
#endif

namespace {

// A file the scene named that was not there. A missing model or texture used to
// be one line in a log and a hole in the picture, which reads to whoever receives
// the build as a broken engine rather than as a missing file. They are collected
// during the load, reported once when it finishes, and the process leaves with a
// non-zero status so a script or a person notices.
struct MissingFile {
    std::string kind;
    std::string path;
};
std::vector<MissingFile> g_missing;
std::string g_missingReport;

// What the page reads its numbers from: every model that loaded, not just the
// last one through the loop.
std::vector<nawah::Model*>* g_loadedModels = nullptr;

// A node is one model instance in the scene, in the order the file lists them.
// Its name is `name <id>` when the scene gives one, and "<path>#<n>" otherwise,
// where n counts that path's earlier appearances in the same file. That is the
// identity the host page already has: it reads the same lines.
struct SceneNode {
    std::string name;
    nawah::ModelPlacement placement;
    nawah::Model* model = nullptr;
    nawah::Mat4 matrix;
    // Which node this one hangs from, as an index into g_nodes, or -1 for the
    // root. A child's matrix is its parent's matrix times its own placement, so
    // moving the parent moves everything under it and a piece keeps the numbers
    // the inspector shows.
    int parent = -1;
};
std::vector<SceneNode> g_nodes;

// Models loaded after start up. The renderer takes a vector of model pointers
// every frame, so a piece placed while the engine is running is a push_back and
// a node - the same three steps the scene loader takes for a whole file.
std::vector<std::unique_ptr<nawah::Model>> g_ownedModels;
std::vector<nawah::Model*> g_models;
// Set when any piece is inactive, so the frame loop only builds a filtered draw
// list for a scene that actually has something hidden in it.
bool g_anyInactive = false;
nawah::Platform* g_platform = nullptr;
int g_placedCount = 0;
// Where the camera is and which way it looks, kept here so a placement can be
// asked for from outside the frame loop.
nawah::Vec3 g_cameraPosition(0.0f, 1.65f, 0.0f);
nawah::Vec3 g_cameraForward(0.0f, 0.0f, 1.0f);
nawah::Vec3 g_cameraRight(1.0f, 0.0f, 0.0f);
nawah::Vec3 g_cameraUp(0.0f, 1.0f, 0.0f);
float g_cameraAspect = 1.0f;
float g_cameraFovY = 1.0f;

// Where a pointer on the screen meets the ground plane. Dragging a piece is
// this and nothing else: the ground is y = 0, so the ray meets it in one step.
bool RayToGround(double ndcX, double ndcY, nawah::Vec3* hit) {
    const float tanHalf = std::tan(g_cameraFovY * 0.5f);
    const nawah::Vec3 dir = nawah::Normalize(g_cameraForward
        + g_cameraRight * static_cast<float>(ndcX * tanHalf * g_cameraAspect)
        + g_cameraUp * static_cast<float>(ndcY * tanHalf));
    if (dir.y > -1.0e-4f) return false;          // looking level or up: no ground
    const float t = -g_cameraPosition.y / dir.y;
    if (t <= 0.0f) return false;
    *hit = g_cameraPosition + dir * t;
    return true;
}
int g_selectedNode = -1;

// The page records what it wants; the frame loop applies it between frames.
// Calling in from a click handler lands mid-frame, and growing the node and
// model vectors there faults the heap. This queue is the fix for that.
using nawah::PlacementRequest;
using nawah::PlacementQueue;
PlacementRequest g_request;
bool g_haveRequest = false;
// Placements queue up: at a slow frame rate two clicks can arrive inside one
// frame, and a single slot would drop the first one. Nudges, turns and drags
// keep the single slot, because for those the latest one is the right one.
PlacementQueue g_placeQueue;
// Transforms queue as well. The single request slot is right for a drag, where
// only the latest position matters, but wrong for anything that moves more than
// one piece in the same tick: turning a group about its centre writes every piece
// in one go, and a single slot left all but the last one standing where they were.
// A transform names its piece twice: by index, which is how the caller knows it,
// and by the node's own name, which does not move when another piece is deleted.
// Without the second, a delete and a transform in the same frame left the write
// pointing at whatever slid into the hole - a piece the person never touched.
struct TransformRequest {
    int index;
    double x;
    double y;
    double z;
    double turn;
    double scale;
    std::string key;
};
std::vector<TransformRequest> g_transformQueue;
// A street being opened: where each piece of the file landed (by file index, -1
// when it did not), and the parent links to hang once they all have.
std::vector<int> g_loadedNodes;
std::vector<int> g_pendingChild;
std::vector<int> g_pendingParent;
std::string g_placeError;
// The street the person is building: its name, and why a save or an open failed.
std::string g_streetName = "شارع 1";
std::string g_streetError;
// Defined below, beside the frame loop; declared here because the frame and play
// start both call it.
void KeepQueuedEdits();
int g_placeResult = 0;
int g_requestSerial = 0;      // bumped when a request is applied
int g_appliedSerial = 0;

// The street a saved piece belongs to. A clear starts a new one, so a placement
// still in the queue from before the clear is dropped instead of landing in the
// street that replaced it.
static int g_streetGen = 0;
// The ids of the placements that have been applied, newest last. The page waits
// for its own id, not for the applied counter, because another writer - the
// starter street, a second tab's load - moves that counter too.
static const int kAppliedIds = 64;
static int g_appliedIds[kAppliedIds] = {0};
static int g_appliedNext = 0;
static void MarkApplied(int id) {
    if (id == 0) return;
    g_appliedIds[g_appliedNext] = id;
    g_appliedNext = (g_appliedNext + 1) % kAppliedIds;
}
static bool WasApplied(int id) {
    if (id == 0) return false;
    for (int i = 0; i < kAppliedIds; ++i) if (g_appliedIds[i] == id) return true;
    return false;
}
// Buildings alternate sides of the road: the first goes on +x, the next on -x.
int g_buildingSide = 0;
// The scene's camera path is a showcase: it owns the camera and walks it on its
// own, which takes the camera away from the piece just placed and leaves WASD
// doing nothing. A page that builds turns it off and keeps the camera.
bool g_freeCamera = false;
// How many nodes the scene file itself placed. A project saves what came after.
int g_sceneNodeCount = 0;
// A walk the caller steps, in metres, rather than one the clock drives.
// How far a camera control may reach into the ground before it is pulled in: a
// point on the horizon is a point kilometres away, and moving about it turns a
// nudge into a leap. And how far a pan over the sky moves per unit of NDC.
constexpr float kGroundAnchorMetres = 60.0f;
constexpr float kPanAnchorMetres = 20.0f;    // how far a pan may reach for its anchor
constexpr float kPanMaxStepMetres = 3.0f;    // and the most one mouse move may carry it
constexpr float kPanMetresPerNdc = 8.0f;

bool g_walkCamera = false;
nawah::Vec3 g_walkPosition(0.0f, 0.0f, 0.0f);
// How wide a model out of the catalogue is allowed to land. A street is 20 m
// between kerbs; a piece wider than this is scaled to fit.
constexpr float kCatalogueFit = 12.0f;
// Where the next piece goes. The first one lands in front of the camera; after
// that the cursor walks along the camera's forward axis by the length of the
// piece just placed, so pieces line up instead of stacking in one spot.
nawah::Vec3 g_placeCursor(0.0f, 0.0f, 0.0f);
// A drag follows the hand; with the snap on it lands on the half-metre grid.
bool g_snapDrag = false;
// ---- the street, in metres, in one place -------------------------------
// Every distance the tool uses to decide where a piece belongs is here, so a
// car, a house, a pavement and a tree cannot disagree about where the street
// is. Nothing below this block may hold a second copy of one of these numbers.
const float kKerbLine = 2.75f;         // road centre to the kerb
const float kPavementWidth = 3.85f;    // kerb to the building line
const float kBuildingLine = kKerbLine + kPavementWidth;   // 6.6: a wall sits here
const float kCarClearance = 0.0f;      // a parked car's side sits on the kerb line
const float kFirstPlacement = 5.5f;    // far enough out to read the piece whole
const float kGrid = 0.5f;              // the grid a piece lands on when snapping
bool g_cursorSet = false;
std::string g_nodeError;

// Declared before the node helpers use it; defined with the rest of the page's
// state further down.
nawah::Renderer* g_renderer;

nawah::Vec3 g_boundsMin(0.0f, 0.0f, 0.0f);
nawah::Vec3 g_boundsMax(0.0f, 0.0f, 0.0f);
bool g_haveBounds = false;

int FindNode(const std::string& name) {
    for (size_t i = 0; i < g_nodes.size(); ++i) {
        if (g_nodes[i].name == name) return static_cast<int>(i);
    }
    return -1;
}

bool IsModeWord(const std::string& mode) {
    return mode == "solid" || mode == "ghost" || mode == "physical";
}

void ApplyNodeLook(SceneNode& node);

// A piece can only fall if the collision world is running, and the world is off
// until someone asks for it. Asking for a physical piece is that request: the
// mode is the person saying "this one should fall", so the world comes up with
// it. Without this, "physical" tinted the piece and created no body at all, and
// the piece hung in the air where it was put.
// Turns the collision world on when a piece is asked to be physical. Defined
// below, where the physics globals live.
void EnsurePhysicsForMode(const std::string& mode);

// Change how a placed instance behaves without touching where it is: the
// transform is left exactly as it was, because this is a behaviour change.
int SetNodeModeByName(const std::string& name, const char* mode) {
    const int index = FindNode(name);
    if (index < 0) {
        std::fprintf(stderr, "engine: setMode: no node named '%s' (scene has %d)\n",
                     name.c_str(), static_cast<int>(g_nodes.size()));
        g_nodeError = "no node named '" + name + "'";
        return 0;
    }
    const std::string wanted = (mode != nullptr) ? std::string(mode) : std::string();
    if (!IsModeWord(wanted)) {
        std::fprintf(stderr, "engine: setMode: '%s' is not solid, ghost or physical\n", wanted.c_str());
        g_nodeError = "'" + wanted + "' is not solid, ghost or physical";
        return 0;
    }
    EnsurePhysicsForMode(wanted);
    SceneNode& node = g_nodes[static_cast<size_t>(index)];
    node.placement.mode = wanted;
    ApplyNodeLook(node);
    if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
    std::fprintf(stderr, "engine: '%s' is now %s\n", name.c_str(), wanted.c_str());
    g_nodeError.clear();
    return 1;
}

// What each mode looks like. Solid is the piece as it was authored. A ghost is
// drawn see-through and cool, because "you can walk through this" is a fact
// about the piece that has to be visible before you walk into it. A physical
// piece is tinted warm, so the one that falls and can be pushed is not mistaken
// for the one that is bolted down.
// "#rrggbb" as a tint, or white when the text is empty. The setter refuses
// anything that is not this shape, so a half-written colour cannot reach here.
static nawah::Vec3 ColourFromHex(const std::string& text) {
    if (text.size() != 7 || text[0] != '#') return nawah::Vec3(1.0f, 1.0f, 1.0f);
    const auto nibble = [](char c) {
        if (c >= '0' && c <= '9') return static_cast<int>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<int>(c - 'a' + 10);
        if (c >= 'A' && c <= 'F') return static_cast<int>(c - 'A' + 10);
        return 0;
    };
    const auto channel = [&nibble, &text](size_t at) {
        return static_cast<float>(nibble(text[at]) * 16 + nibble(text[at + 1])) / 255.0f;
    };
    // A colour typed as a hex code is written the way a screen shows it: sRGB.
    // The shader works in linear light and encodes the result once at the end,
    // so feeding it the sRGB number straight through lifted every chosen colour
    // by a gamma step - a dark asphalt #3b3e42 came out mid grey and a pale wall
    // came out white. Decoding here is what makes the colour on screen the
    // colour that was typed.
    const auto linear = [](float value) { return std::pow(value, 2.2f); };
    return nawah::Vec3(linear(channel(1)), linear(channel(3)), linear(channel(5)));
}

void ApplyNodeLook(SceneNode& node) {
    if (node.model == nullptr) return;
    nawah::Vec3 tint(1.0f, 1.0f, 1.0f);
    float alpha = 1.0f;
    if (node.placement.mode == "ghost") {
        tint = nawah::Vec3(0.62f, 0.84f, 1.0f);
        alpha = 0.34f;
    } else if (node.placement.mode == "physical") {
        tint = nawah::Vec3(1.0f, 0.78f, 0.42f);
        alpha = 1.0f;
    }
    // The colour the person chose wins over the mode's own tint: they picked it,
    // and the mode's tint only says what the piece does. The mode still decides
    // whether it is see-through. The chosen colour REPLACES the model's own
    // albedo, because a field called colour that hands back a different colour
    // is a lie - the mode's own tint keeps multiplying, since that one is a cue
    // about behaviour rather than a colour anyone picked.
    const bool chosen = !node.placement.colour.empty();
    if (chosen) tint = ColourFromHex(node.placement.colour);
    node.model->SetLook(tint, alpha, chosen);
}

void RebuildNodeMatrix(SceneNode& node) {
    const nawah::Mat4 local = nawah::Mat4::Translation(node.placement.position) *
                  nawah::Mat4::RotationY(node.placement.rotationYDegrees * 3.14159265358979323846f / 180.0f) *
                  nawah::Mat4::Scale(nawah::Vec3(node.placement.scale, node.placement.scale, node.placement.scale));
    // A child stands where its parent stands. The parent's own matrix is rebuilt
    // first, so a chain of three is correct after one call on the deepest node.
    if (node.parent >= 0 && static_cast<size_t>(node.parent) < g_nodes.size() &&
        &g_nodes[static_cast<size_t>(node.parent)] != &node) {
        SceneNode& parent = g_nodes[static_cast<size_t>(node.parent)];
        RebuildNodeMatrix(parent);
        node.matrix = parent.matrix * local;
    } else {
        node.parent = -1;
        node.matrix = local;
    }
    node.model->SetPlacement(node.matrix);
    // Occlusion is baked against the geometry's position, so a move invalidates it.
    if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
}

// A queued edit is a promise the page made to the person, and it has to be kept
// before anything that depends on it. It used to be kept only inside the frame
// that drew it, and the page draws only when something asks it to, so an edit
// made while the page was idle could land after play had already started: the
// simulation then began from a scene the person did not set. Both the frame and
// play start call this now.
void KeepQueuedEdits() {
    if (!g_transformQueue.empty()) {
        for (const TransformRequest& move : g_transformQueue) {
            if (move.index < 0 || static_cast<size_t>(move.index) >= g_nodes.size()) continue;
            // The index was the piece when the request was made. If a delete
            // landed first it is now the piece that slid into the hole, and
            // writing there moves something the person never touched. The name is
            // what the piece is.
            if (!move.key.empty() && g_nodes[static_cast<size_t>(move.index)].name != move.key) continue;
            SceneNode& node = g_nodes[static_cast<size_t>(move.index)];
            node.placement.position.x = static_cast<float>(move.x);
            node.placement.position.y = static_cast<float>(move.y);
            node.placement.position.z = static_cast<float>(move.z);
            node.placement.rotationYDegrees = static_cast<float>(move.turn);
            node.placement.scale = static_cast<float>(move.scale > 0.0 ? move.scale : node.placement.scale);
            RebuildNodeMatrix(node);
        }
        g_transformQueue.clear();
        g_placeResult = 1;
        g_appliedSerial = g_requestSerial;
    }
    // The inspector's own write, which travels in the single request slot.
    if (g_haveRequest && g_request.action == 7 && g_request.a >= 0.0 &&
        static_cast<size_t>(g_request.a) < g_nodes.size()) {
        SceneNode& node = g_nodes[static_cast<size_t>(g_request.a)];
        node.placement.position.x = static_cast<float>(g_request.b);
        node.placement.position.y = static_cast<float>(g_request.f);
        node.placement.position.z = static_cast<float>(g_request.c);
        node.placement.rotationYDegrees = static_cast<float>(g_request.d);
        node.placement.scale = static_cast<float>(g_request.e > 0.0 ? g_request.e : node.placement.scale);
        RebuildNodeMatrix(node);
        g_haveRequest = false;
        g_request = PlacementRequest();
        g_placeResult = 1;
        g_appliedSerial = g_requestSerial;
    }
}

bool LoadExternalFile(void* user, const char* path, std::vector<unsigned char>* out);

// Add one piece to the running scene. Same steps as the loader at start up -
// read the file, build the model, push a node - done again for a single path,
// so a piece chosen from a list lands where it is asked to.
bool PlaceModel(const std::string& modelPath, const nawah::Vec3& position,
                float rotationYDegrees, std::string* error) {
    if (g_platform == nullptr) {
        if (error != nullptr) *error = "the engine is not running";
        return false;
    }
    std::vector<unsigned char> fileBytes;
    if (!g_platform->LoadFile(modelPath.c_str(), &fileBytes)) {
        if (error != nullptr) *error = "'" + modelPath + "' could not be read";
        return false;
    }
    std::string basePath = modelPath;
    const size_t slash = basePath.find_last_of('/');
    basePath = slash == std::string::npos ? std::string() : basePath.substr(0, slash + 1);

    nawah::GltfModel gltf;
    std::string loadError;
    if (!gltf.Load(std::move(fileBytes), basePath, LoadExternalFile, g_platform, &loadError)) {
        if (error != nullptr) *error = loadError;
        return false;
    }
    std::unique_ptr<nawah::Model> model(new nawah::Model());
    if (!model->Upload(gltf, 0, &loadError)) {
        if (error != nullptr) *error = loadError;
        return false;
    }

    SceneNode node;
    node.placement.path = modelPath;
    node.placement.position = position;
    node.placement.rotationYDegrees = rotationYDegrees;
    node.placement.scale = 1.0f;
    node.placement.mode = "solid";
    node.name = modelPath + "@" + std::to_string(g_placedCount++);
    node.model = model.get();
    RebuildNodeMatrix(node);

    g_models.push_back(node.model);
    g_ownedModels.push_back(std::move(model));
    g_nodes.push_back(node);
    std::fprintf(stderr, "nawah: placed '%s' at %.2f %.2f %.2f rot %.0f\n", node.name.c_str(),
                 static_cast<double>(position.x), static_cast<double>(position.y),
                 static_cast<double>(position.z), static_cast<double>(rotationYDegrees));
    return true;
}

// ---- collision and the walker ----------------------------------------------
//
// Boxes, not triangles: a placed instance collides as the model's own bounds
// after its transform, which is what keeps a scaled or rotated model from
// colliding as if it were the file at unit scale. A ghost is left out of every
// query here, not just the walker's, because an instance that is not there must
// not be there for anything that asks.

struct Walker {
    bool enabled = false;
    nawah::Vec3 feet;
    float radius = 0.35f;
    float height = 1.75f;
    float eye = 1.65f;
    float stepHeight = 0.32f;
    float vy = 0.0f;
    bool grounded = false;
    float driveX = 0.0f;   // metres per second in world axes
    float driveZ = 0.0f;
    double accumulator = 0.0;
    int steps = 0;         // fixed steps taken, for the log
};
Walker g_walker;

// The body that shows where the walker is. It is a placed instance like any
// other, named 'player-body' in the scene, and its mode is ghost so that the
// walker never collides with its own body.
bool g_playerFollow = true;

// The body is his to ask for. A block standing in every street he opens is not
// the look he asked for, so a fresh load draws none of it and the button in the
// bar is what puts it there.
bool g_bodyVisible = false;

#if NAWAH_PHYSICS
// The collision world behind the "physical" mode. Off until the page asks for
// it - ?physics=1 in the address, or NawahSetPhysics(1) - so a build with this
// in it is the same engine that shipped before it until someone turns it on.
nawah::PhysicsWorld g_physics;
bool g_physicsReady = false;
bool g_physicsOn = false;

// A piece can only fall if the collision world is running, and the world is off
// until someone asks for it. Asking for a physical piece is that request: the
// mode is the person saying "this one should fall", so the world comes up with
// it. Without this, "physical" tinted the piece and created no body at all, and
// the piece hung in the air where it was put.
extern "C" void NawahSetPhysics(int on);
extern "C" int NawahWalkerShow(int on);
extern "C" int NawahWalkerDrive(double dx, double dz);

void EnsurePhysicsForMode(const std::string& mode) {
    if (mode != "physical") return;
    if (g_physicsOn) return;
    NawahSetPhysics(1);
}

// The pieces are entities, and what a piece is made of lives in components: a
// Collider says how it behaves, a Body is the world's body for it. A piece with
// no Body is a piece the world has never seen, and the difference is a lookup
// rather than a diff of the whole street.
nawah::EntityStore g_entities;

nawah::Vec3 BodyTint() { return nawah::Vec3(1.0f, 0.52f, 0.12f); }

bool NodeWorldBox(const SceneNode& node, nawah::Vec3* low, nawah::Vec3* high) {
    if (node.model == nullptr) return false;
    const nawah::Vec3 lo = node.model->BoundsMin();
    const nawah::Vec3 hi = node.model->BoundsMax();
    nawah::Vec3 l(1e30f, 1e30f, 1e30f);
    nawah::Vec3 h(-1e30f, -1e30f, -1e30f);
    for (int corner = 0; corner < 8; ++corner) {
        const nawah::Vec3 point((corner & 1) ? hi.x : lo.x,
                                (corner & 2) ? hi.y : lo.y,
                                (corner & 4) ? hi.z : lo.z);
        const nawah::Vec3 world = node.matrix.TransformPoint(point);
        l.x = std::min(l.x, world.x); h.x = std::max(h.x, world.x);
        l.y = std::min(l.y, world.y); h.y = std::max(h.y, world.y);
        l.z = std::min(l.z, world.z); h.z = std::max(h.z, world.z);
    }
    // A plane model (a ground tile, a road slab) has no thickness, and a box with
    // no thickness is a knife edge for every overlap test downstream. Give it a
    // real slab so the degenerate case is never load-bearing: the top stays where
    // the surface is and the solid part goes downwards.
    if (h.y - l.y < 0.01f) l.y = h.y - 0.5f;
    *low = l;
    *high = h;
    return true;
}

// Reconcile the world with the components, one piece at a time.
//
// The old version rebuilt every body in the street whenever any piece changed,
// which made dragging one piece cost the whole map. Here a body is created when
// a piece has a Collider and none yet, moved when its piece moves, and removed
// when the piece becomes a ghost or goes away. Nothing else in the world is
// touched, and there is no shadow list to keep in step.
void SyncPhysicsComponents() {
    if (!g_physicsOn) return;
    if (!g_physicsReady) {
        std::string error;
        if (!g_physics.Init(&error)) {
            std::fprintf(stderr, "nawah: physics did not start: %s\n", error.c_str());
            g_physicsOn = false;
            return;
        }
        g_physicsReady = true;
        g_physics.AddGround(0.0f);
    }

    while (g_entities.Capacity() < g_nodes.size()) g_entities.Create();

    for (size_t i = 0; i < g_nodes.size(); ++i) {
        const nawah::Entity entity = static_cast<nawah::Entity>(i);
        const SceneNode& node = g_nodes[i];

        nawah::ColliderComponent* collider = g_entities.Colliders().Get(entity);
        if (collider == nullptr) collider = g_entities.Colliders().Add(entity);
        const bool ghost = node.placement.mode == "ghost";
        const bool physical = node.placement.mode == "physical";
        collider->mode = ghost ? nawah::CollisionMode::Ghost
                       : physical ? nawah::CollisionMode::Physical
                                  : nawah::CollisionMode::Solid;

        nawah::BodyComponent* body = g_entities.Bodies().Get(entity);
        nawah::Vec3 low, high;
        // An inactive piece is out of the world, not just off the screen: no
        // body, so nothing collides with it and nothing falls. A hidden piece
        // keeps its body - that is the whole difference between the two.
        const bool wantsBody = node.placement.active && !ghost && NodeWorldBox(node, &low, &high);

        if (!wantsBody) {
            if (body != nullptr) {
                if (body->body >= 0) g_physics.RemoveBody(body->body);
                g_entities.Bodies().Remove(entity);
            }
            continue;
        }

        const float yaw = node.placement.rotationYDegrees * 3.14159265358979323846f / 180.0f;
        const bool sameKind = body != nullptr && body->dynamic == physical;
        const bool transformChanged = body != nullptr &&
            (body->lastX != node.placement.position.x || body->lastY != node.placement.position.y ||
             body->lastZ != node.placement.position.z || body->lastTurn != node.placement.rotationYDegrees ||
             body->lastScale != node.placement.scale);

        if (body != nullptr && body->body >= 0 && sameKind) {
            if (transformChanged && g_physics.MoveBody(body->body, low, high, yaw)) {
                // A piece that moved keeps its body: one body is updated instead
                // of the whole world being rebuilt.
                body->lastX = node.placement.position.x;
                body->lastY = node.placement.position.y;
                body->lastZ = node.placement.position.z;
                body->lastTurn = node.placement.rotationYDegrees;
                body->lastScale = node.placement.scale;
                body->anchorCentre = nawah::Vec3((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f,
                                                 (low.z + high.z) * 0.5f);
                body->anchorYaw = yaw;
                body->anchorMatrix = node.matrix;
            }
            continue;
        }

        if (body != nullptr && body->body >= 0) g_physics.RemoveBody(body->body);
        if (body == nullptr) body = g_entities.Bodies().Add(entity);
        *body = nawah::BodyComponent();
        body->dynamic = physical;
        body->body = physical ? g_physics.AddDynamicBox(low, high, yaw) : g_physics.AddStaticBox(low, high);
        body->lastX = node.placement.position.x;
        body->lastY = node.placement.position.y;
        body->lastZ = node.placement.position.z;
        body->lastTurn = node.placement.rotationYDegrees;
        body->lastScale = node.placement.scale;
        body->anchorCentre = nawah::Vec3((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f,
                                         (low.z + high.z) * 0.5f);
        body->anchorYaw = yaw;
        body->anchorMatrix = node.matrix;
        body->bodyX = body->anchorCentre.x;
        body->bodyY = body->anchorCentre.y;
        body->bodyZ = body->anchorCentre.z;
    }

    static int lastReport = -1;
    const int bodies = g_physics.BodyCount();
    if (bodies != lastReport) {
        int physicalCount = 0;
        int solidCount = 0;
        for (size_t i = 0; i < g_entities.Capacity(); ++i) {
            const nawah::BodyComponent* b = g_entities.Bodies().Get(static_cast<nawah::Entity>(i));
            if (b == nullptr || b->body < 0) continue;
            if (b->dynamic) ++physicalCount; else ++solidCount;
        }
        std::fprintf(stderr, "nawah: physics world: %d physical, %d solid, %d bodies\n", physicalCount, solidCount, bodies);
        lastReport = bodies;
    }
}

// Where the falling pieces are this frame. The node's matrix is the one it had
// when the world was built, moved and turned by what the body did since - so the
// model keeps its own origin and the box does the colliding. No occlusion bump:
// a piece in the air moves every frame, and rebuilding baked occlusion every
// frame would cost more than the piece is worth.
void UpdatePhysicalNodes() {
    if (!g_physicsOn || !g_physicsReady) return;
    // A still cannot show a fall, so a run can print the height of every
    // physical piece about once a second. Off unless asked for.
    static const bool trace = std::getenv("NAWAH_PHYSICS_TRACE") != nullptr;
    static int traceFrame = 0;
    const bool traceNow = trace && (++traceFrame % 10) == 0;
    for (size_t i = 0; i < g_nodes.size(); ++i) {
        nawah::BodyComponent* body = g_entities.Bodies().Get(static_cast<nawah::Entity>(i));
        if (body == nullptr || body->body < 0 || !body->dynamic) continue;
        SceneNode& node = g_nodes[i];
        if (node.model == nullptr) continue;
        nawah::PhysicsBodyInfo info;
        if (!g_physics.BodyInfo(body->body, &info)) continue;
        const float dyaw = info.yaw - body->anchorYaw;
        const nawah::Mat4 moved = nawah::Mat4::Translation(info.position) *
                                  nawah::Mat4::RotationY(dyaw) *
                                  nawah::Mat4::Translation(nawah::Vec3(-body->anchorCentre.x,
                                                                       -body->anchorCentre.y,
                                                                       -body->anchorCentre.z));
        node.matrix = moved * body->anchorMatrix;
        node.model->SetPlacement(node.matrix);

        // One occlusion rebuild, on the frame the piece stops moving.
        const nawah::Vec3 was(body->bodyX, body->bodyY, body->bodyZ);
        const nawah::Vec3 step = info.position - was;
        body->bodyX = info.position.x;
        body->bodyY = info.position.y;
        body->bodyZ = info.position.z;
        const float speed = std::sqrt(step.x * step.x + step.y * step.y + step.z * step.z);
        if (speed > 0.002f) {
            body->settled = 0;
        } else if (body->settled == 0) {
            body->settled = 1;
            // Where it came to rest is where it now stands: the placement follows
            // the world, so a saved street keeps the piece on the ground instead
            // of putting it back in the air.
            node.placement.position.x = node.matrix.m[12];
            node.placement.position.y = node.matrix.m[13];
            node.placement.position.z = node.matrix.m[14];
            if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
        }
        if (traceNow) {
            std::fprintf(stderr, "nawah: physics '%s' y %.3f x %.3f z %.3f\n", node.name.c_str(),
                         static_cast<double>(info.position.y), static_cast<double>(info.position.x),
                         static_cast<double>(info.position.z));
        }
    }
}
#endif

bool BoxesOverlap(const nawah::Vec3& aLow, const nawah::Vec3& aHigh,
                  const nawah::Vec3& bLow, const nawah::Vec3& bHigh) {
    return !(aHigh.x <= bLow.x || aLow.x >= bHigh.x ||
             aHigh.y <= bLow.y || aLow.y >= bHigh.y ||
             aHigh.z <= bLow.z || aLow.z >= bHigh.z);
}

// Every placed instance a box overlaps, ghost instances left out.
int CollectOverlaps(const nawah::Vec3& low, const nawah::Vec3& high, std::vector<std::string>* names) {
    int count = 0;
    for (const SceneNode& node : g_nodes) {
        if (node.placement.mode == "ghost") continue;
        nawah::Vec3 nlow, nhigh;
        if (!NodeWorldBox(node, &nlow, &nhigh)) continue;
        if (!BoxesOverlap(low, high, nlow, nhigh)) continue;
        if (names != nullptr) names->push_back(node.name);
        ++count;
    }
    return count;
}

void WalkerBody(const nawah::Vec3& feet, nawah::Vec3* low, nawah::Vec3* high) {
    *low = nawah::Vec3(feet.x - g_walker.radius, feet.y, feet.z - g_walker.radius);
    *high = nawah::Vec3(feet.x + g_walker.radius, feet.y + g_walker.height, feet.z + g_walker.radius);
}

bool WalkerBlocked(const nawah::Vec3& feet) {
    nawah::Vec3 low, high;
    WalkerBody(feet, &low, &high);
    return CollectOverlaps(low, high, nullptr) > 0;
}

// The top of the highest floor under this body, or a very low number when there
// is nothing to stand on. Used to land exactly on a surface instead of sinking
// into it until the next step pushes the body back out.
float FloorUnder(const nawah::Vec3& feet, float reach) {
    nawah::Vec3 low, high;
    WalkerBody(feet, &low, &high);
    low.y -= reach;
    float top = -1.0e30f;
    int boxesSeen = 0;
    static int callNo = 0;
    const int thisCall = ++callNo;
    for (const SceneNode& node : g_nodes) {
        if (node.placement.mode == "ghost") continue;
        ++boxesSeen;
        nawah::Vec3 nlow, nhigh;
        const bool haveBox = NodeWorldBox(node, &nlow, &nhigh);
        if (std::getenv("NAWAH_WALK_DEBUG") != nullptr && feet.y < 0.06f && feet.y > -0.02f) {
            std::fprintf(stderr, "nawah:   node '%s' model %p box %d -> %.2f %.2f %.2f .. %.2f %.2f %.2f\n",
                         node.name.c_str(), static_cast<const void*>(node.model), haveBox ? 1 : 0,
                         static_cast<double>(nlow.x), static_cast<double>(nlow.y), static_cast<double>(nlow.z),
                         static_cast<double>(nhigh.x), static_cast<double>(nhigh.y), static_cast<double>(nhigh.z));
        }
        if (!haveBox) continue;
        if (std::getenv("NAWAH_WALK_DEBUG") != nullptr && feet.y < 0.06f && feet.y > -0.02f) {
            std::fprintf(stderr, "nawah:   call %d xz '%s' walker x %.2f..%.2f z %.2f..%.2f  node x %.2f..%.2f z %.2f..%.2f\n",
                         thisCall, node.name.c_str(), static_cast<double>(low.x), static_cast<double>(high.x),
                         static_cast<double>(low.z), static_cast<double>(high.z),
                         static_cast<double>(nlow.x), static_cast<double>(nhigh.x),
                         static_cast<double>(nlow.z), static_cast<double>(nhigh.z));
        }
        const bool sepX = (high.x <= nlow.x) || (low.x >= nhigh.x);
        const bool sepZ = (high.z <= nlow.z) || (low.z >= nhigh.z);
        const bool xzOverlap = !sepX && !sepZ;
        if (!xzOverlap) continue;
        if (std::getenv("NAWAH_WALK_DEBUG") != nullptr && feet.y < 0.06f && feet.y > -0.02f) {
            std::fprintf(stderr, "nawah:   call %d cand '%s' nlow.y %.3f nhigh.y %.3f feet.y %.3f reach %.3f xz-overlap %d\n",
                         thisCall, node.name.c_str(), static_cast<double>(nlow.y), static_cast<double>(nhigh.y),
                         static_cast<double>(feet.y), static_cast<double>(reach),
                         xzOverlap ? 1 : 0);
        }
        if (nhigh.y > feet.y + 0.001f) continue;      // above the feet: a ceiling, not a floor
        if (nhigh.y < feet.y - reach) continue;       // out of reach
        top = std::max(top, nhigh.y);
    }
    if (std::getenv("NAWAH_WALK_DEBUG") != nullptr && feet.y < 0.3f && feet.y > -0.3f) {
        std::fprintf(stderr, "nawah: call %d FloorUnder feet %.3f reach %.3f -> %.3f (%d node(s), %d with box)\n",
                     thisCall, static_cast<double>(feet.y), static_cast<double>(reach), static_cast<double>(top),
                     static_cast<int>(g_nodes.size()), boxesSeen);
    }
    return top;
}

// One fixed step. Fixed, because a slow frame must not let the body cross a wall
// in a single move: at 120 Hz a walking body moves under a centimetre a step,
// far less than its own radius.
void WalkerStep(float dt) {
    ++g_walker.steps;
    const nawah::Vec3 start = g_walker.feet;

    // Horizontal, one axis at a time, so a wall stops the body but does not stop
    // the other axis: that is what makes sliding along a wall work.
    nawah::Vec3 next = start;
    next.x += g_walker.driveX * dt;
    if (WalkerBlocked(next)) {
        // A kerb is a step, not a wall: try again from a step higher, and keep it
        // only if there is something to land on within that height.
        nawah::Vec3 lifted = next;
        lifted.y += g_walker.stepHeight;
        if (g_walker.grounded && !WalkerBlocked(lifted)) {
            next = lifted;
            g_walker.feet = next;
        } else {
            next.x = start.x;
        }
    }
    next.z += g_walker.driveZ * dt;
    if (WalkerBlocked(next)) {
        nawah::Vec3 lifted = next;
        lifted.y += g_walker.stepHeight;
        if (g_walker.grounded && !WalkerBlocked(lifted)) {
            next = lifted;
        } else {
            next.z = start.z;
        }
    }

    // Vertical: gravity, then a swept test against floors. A swept test, not an
    // overlap test: a body falling at 20 m/s covers 17 cm in a fixed step, which
    // is more than a road slab is thick, and an overlap test would step straight
    // through the ground.
    g_walker.vy -= 9.81f * dt;
    if (g_walker.vy < -40.0f) g_walker.vy = -40.0f;
    const float dy = g_walker.vy * dt;
    nawah::Vec3 falling = next;
    falling.y += dy;
    if (dy <= 0.0f) {
        const float top = FloorUnder(next, -dy + 0.05f);
        if (std::getenv("NAWAH_WALK_DEBUG") != nullptr && next.y < 0.15f && next.y > -0.2f) {
            std::fprintf(stderr, "nawah: landing test feet %.3f dy %.3f top %.3f -> %s\n",
                         static_cast<double>(next.y), static_cast<double>(dy), static_cast<double>(top),
                         (top > -1.0e29f && falling.y <= top) ? "LAND" : "no");
        }
        if (top > -1.0e29f && falling.y <= top) {
            falling.y = top;
            g_walker.vy = 0.0f;
            g_walker.grounded = true;
        } else {
            g_walker.grounded = false;
        }
    } else if (WalkerBlocked(falling)) {
        falling.y = next.y;       // head hit a ceiling
        g_walker.vy = 0.0f;
    }
    g_walker.feet = falling;

    // Standing on nothing within a step: fall, rather than hover.
    if (g_walker.grounded && g_walker.vy == 0.0f) {
        const float top = FloorUnder(g_walker.feet, 0.06f);
        if (top <= -1.0e29f) g_walker.grounded = false;
        else g_walker.feet.y = top;
    }
}

// The shadow volume is fitted to the placed bounds, so a piece that moves has to
// move the bounds with it or it walks out of its own shadow.
// ---- people on the pavement -------------------------------------------------
//
// A pedestrian is a placed model with a skeleton and a route. It walks from one
// point to the next, turns to face the way it is going, and stands still for a
// while at the points the scene marks as stops. Two people standing within a
// couple of metres of each other turn to face each other and talk. That is the
// whole behaviour: no steering, no pathfinding, no crowds. A scene that wants
// more writes it in the script, because the engine's job here is to walk a body
// and play a clip, and the script's job is to decide who goes where.
int SpawnActor(const char* path, double x, double y, double z, bool vehicle);

struct Pedestrian {
    nawah::Model* model = nullptr;
    int node = -1;
    std::vector<nawah::Vec3> route;
    size_t target = 0;
    float speed = 1.35f;      // metres per second, matched to the walk clip's stride
    // How far this person's walk clip carries them in one cycle. A scanned walk
    // and a hand-built one are not the same length, and the clip has to be played
    // at speed / stride or the feet slide: measured, never guessed.
    float stride = 1.13f;
    // A scan is one person; a street of them is a crowd of clones unless the
    // height and the cloth colour can be moved away from the original.
    float scale = 1.0f;
    // What the file itself needed (a scan in centimetres is 0.0094), kept apart
    // from the person's own height so the two multiply instead of replacing.
    float baseScale = 1.0f;
    nawah::Vec3 tint = nawah::Vec3(1.0f, 1.0f, 1.0f);
    float pauseSeconds = 0.0f;
    float pauseLeft = 0.0f;
    float yaw = 0.0f;
    bool vehicle = false;
    bool walking = false;
    bool talking = false;
    int clipWalk = -1;
    int clipIdle = -1;
    int clipTalk = -1;
    int clipSmoke = -1;
    // What this person is doing right now, and for how much longer. A city is not
    // a loop of walking: somebody stops for a cigarette, somebody meets somebody
    // and stands talking before walking on. All of it comes from a chance rolled
    // at the moment it can happen, seeded per person, so the same street plays out
    // the same way twice and a fault in the behaviour can be seen again.
    int behaviour = 0;          // 0 walk, 1 stand, 2 smoke, 3 greet
    float behaviourLeft = 0.0f;
    int partner = -1;
    float greetChance = 0.45f;
    unsigned int seed = 1u;
};
std::vector<Pedestrian> g_pedestrians;
// How close two people have to stand to be talking to each other.
const float kTalkDistance = 2.2f;
// How much ground one cycle of the walk clip covers: two steps of 0.85 m,
// measured off the skeleton with tools/check-walk.py rather than guessed from the
// leg length. Playing the clip at speed / this is what keeps the planted foot
// planted - get it wrong, as this did at first, and the whole pavement skates.
const float kWalkStrideMetres = 1.13f;

int SpawnPerson(const char* path, double x, double z, double y) {
    return SpawnActor(path, x, y, z, false);
}

int SpawnVehicle(const char* path, double x, double z) {
    return SpawnActor(path, x, 0.0, z, true);
}

int SpawnActor(const char* path, double x, double y, double z, bool vehicle) {
    if (g_platform == nullptr || path == nullptr || *path == '\0') return -1;
    std::string placeError;
    if (!PlaceModel(path, nawah::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)), 0.0f, &placeError)) {
        g_nodeError = placeError;
        return -1;
    }
    Pedestrian ped;
    ped.vehicle = vehicle;
    ped.node = static_cast<int>(g_nodes.size()) - 1;
    ped.model = g_models.back();
    // A scanned rig is authored in whatever unit the scanner worked in - one of
    // them is 186 units tall because it is in centimetres - so the person is put
    // at a human height rather than trusting the file's own scale.
    {
        const float height = ped.model->BoundsMax().y - ped.model->BoundsMin().y;
        if (height > 2.6f || height < 0.9f) {
            SceneNode& placed = g_nodes.back();
            placed.placement.scale = 1.75f / height;
            ped.baseScale = placed.placement.scale;
            RebuildNodeMatrix(placed);
            std::fprintf(stderr, "nawah: '%s' measures %.2f in its own units; scaled to a 1.75 m person\n",
                         path, static_cast<double>(height));
        }
    }
    ped.clipWalk = ped.model->FindClip("walk");
    // A scanned rig names its clip whatever the tool that exported it called it,
    // and a walking scan is usually the only clip it has: take it by position
    // when the name does not match, and say which clip the person is walking on.
    if (ped.clipWalk < 0 && ped.model->ClipCount() > 0) {
        ped.clipWalk = 0;
        std::fprintf(stderr, "nawah: %s has no 'walk' clip; walking on clip 0 ('%s')\n",
                     path, ped.model->ClipName(0));
    }
    ped.clipIdle = ped.model->FindClip("idle");
    ped.clipTalk = ped.model->FindClip("talk");
    ped.clipSmoke = ped.model->FindClip("smoke");
    // A seed from where they are standing, so two people on the same pavement do
    // not roll the same numbers in step with each other.
    ped.seed = static_cast<unsigned int>((static_cast<int>(x * 97.0) << 16) ^
                                         static_cast<int>(z * 131.0)) ^ 0x9E3779B9u;
    if (ped.seed == 0u) ped.seed = 1u;
    if (ped.clipIdle < 0) ped.clipIdle = ped.clipWalk;
    if (ped.clipTalk < 0) ped.clipTalk = ped.clipIdle;
    if (ped.clipWalk >= 0) ped.model->PlayClip(ped.clipWalk, true);
    g_pedestrians.push_back(ped);
    std::fprintf(stderr, "nawah: %s %d is '%s' at %.2f %.2f, clips walk %d idle %d talk %d\n",
                 vehicle ? "vehicle" : "person", static_cast<int>(g_pedestrians.size()) - 1,
                 path, x, z, ped.clipWalk, ped.clipIdle, ped.clipTalk);
    return static_cast<int>(g_pedestrians.size()) - 1;
}

bool SetPersonScale(int index, double metres) {
    if (index < 0 || static_cast<size_t>(index) >= g_pedestrians.size()) return false;
    if (!(metres > 0.5 && metres < 1.6)) return false;
    Pedestrian& ped = g_pedestrians[static_cast<size_t>(index)];
    if (ped.node < 0 || static_cast<size_t>(ped.node) >= g_nodes.size()) return false;
    ped.scale = static_cast<float>(metres);
    SceneNode& node = g_nodes[static_cast<size_t>(ped.node)];
    node.placement.scale = ped.baseScale * ped.scale;
    RebuildNodeMatrix(node);
    return true;
}

bool SetPersonTint(int index, double r, double g, double b) {
    if (index < 0 || static_cast<size_t>(index) >= g_pedestrians.size()) return false;
    Pedestrian& ped = g_pedestrians[static_cast<size_t>(index)];
    if (ped.model == nullptr) return false;
    ped.tint = nawah::Vec3(static_cast<float>(r), static_cast<float>(g), static_cast<float>(b));
    ped.model->SetLook(ped.tint, 1.0f);
    return true;
}

bool SetPersonStride(int index, double metres) {
    if (index < 0 || static_cast<size_t>(index) >= g_pedestrians.size()) return false;
    if (!(metres > 0.05)) return false;
    g_pedestrians[static_cast<size_t>(index)].stride = static_cast<float>(metres);
    return true;
}

bool SetPersonRoute(int index, const double* points, int count, double speed) {
    if (index < 0 || static_cast<size_t>(index) >= g_pedestrians.size()) return false;
    if (points == nullptr || count < 4 || (count % 2) != 0) return false;
    Pedestrian& ped = g_pedestrians[static_cast<size_t>(index)];
    ped.route.clear();
    for (int i = 0; i + 1 < count; i += 2) {
        ped.route.push_back(nawah::Vec3(static_cast<float>(points[i]), 0.0f, static_cast<float>(points[i + 1])));
    }
    ped.target = 0;
    // A route whose first point is where the person already stands counts as an
    // arrival on the very first frame: they roll one of the corner stops and
    // stand there with the walk clip running, which reads as walking in place.
    if (ped.route.size() >= 2 && ped.node >= 0 && static_cast<size_t>(ped.node) < g_nodes.size()) {
        nawah::Vec3 fromStart = ped.route[0] - g_nodes[static_cast<size_t>(ped.node)].placement.position;
        fromStart.y = 0.0f;
        if (nawah::Length(fromStart) < 0.5f) ped.target = 1;
    }
    ped.speed = speed > 0.05 ? static_cast<float>(speed) : 1.35f;
    return true;
}

// Put somebody into a behaviour now, whatever they were doing: a script can stage
// a moment - a man stopping for a cigarette on the corner - instead of waiting
// for the roll to come up.
bool SetPersonBehaviour(int index, const char* behaviour, double seconds) {
    if (index < 0 || static_cast<size_t>(index) >= g_pedestrians.size()) return false;
    Pedestrian& ped = g_pedestrians[static_cast<size_t>(index)];
    const std::string name = behaviour != nullptr ? behaviour : "";
    if (name == "smoke" && ped.clipSmoke < 0) return false;
    if (name == "smoke") ped.behaviour = 2;
    else if (name == "talk") ped.behaviour = 3;
    else if (name == "walk") ped.behaviour = 0;
    else ped.behaviour = 1;
    ped.behaviourLeft = seconds > 0.0 ? static_cast<float>(seconds) : 0.0f;
    ped.partner = -1;
    return true;
}

// Read a crowd file: where people stand, where they walk, and where the cars go.
//
// The city is built by another track, and the people cannot be written into this
// engine's own scene file: the map hands over a list of points and routes and
// this reads it.
//
//   { "models": ["scenes/player/person-a.glb", ...],
//     "walkers": [ {"speed": 1.25, "points": [[3.9, 92], [3.9, 134]]}, ... ],
//     "standing": [ [5.6, 104], [6.3, 104.6] ],
//     "cars": [ {"model": "scenes/player/car-a.glb", "speed": 7,
//                "points": [[-1.4, 90], [-1.4, 150]]}, ... ] }
int LoadCrowd(const char* path) {
    if (g_platform == nullptr || path == nullptr || *path == '\0') return -1;
    std::vector<unsigned char> bytes;
    if (!g_platform->LoadFile(path, &bytes)) {
        g_nodeError = std::string("'") + path + "' could not be read";
        return -1;
    }
    std::string error;
    const nawah::json::Value document =
        nawah::json::Value::Parse(std::string(bytes.begin(), bytes.end()), &error);
    if (document.IsNull()) {
        g_nodeError = std::string(path) + ": " + error;
        return -1;
    }

    std::vector<std::string> models;
    if (const nawah::json::Value* list = document.Find("models")) {
        for (size_t i = 0; i < list->Size(); ++i) models.push_back((*list)[i].String());
    }
    if (models.empty()) models.push_back("scenes/player/person-a.glb");

    int spawned = 0;
    auto readPoints = [](const nawah::json::Value& route, std::vector<double>* flat) {
        const nawah::json::Value* points = route.Find("points");
        if (points == nullptr) return false;
        for (size_t p = 0; p < points->Size(); ++p) {
            const nawah::json::Value& pair = (*points)[p];
            if (pair.Size() < 2) continue;
            flat->push_back(pair[0].Number());
            flat->push_back(pair[1].Number());
        }
        return flat->size() >= 4;
    };

    if (const nawah::json::Value* walkers = document.Find("walkers")) {
        for (size_t i = 0; i < walkers->Size(); ++i) {
            const nawah::json::Value& walker = (*walkers)[i];
            std::vector<double> points;
            if (!readPoints(walker, &points)) continue;
            const std::string& model = models[i % models.size()];
            const int index = SpawnPerson(model.c_str(), points[0], points[1], 0.0);
            if (index < 0) continue;
            SetPersonRoute(index, points.data(), static_cast<int>(points.size()), walker.MemberNumber("speed", 1.25));
            ++spawned;
        }
    }
    if (const nawah::json::Value* standing = document.Find("standing")) {
        for (size_t i = 0; i < standing->Size(); ++i) {
            const nawah::json::Value& point = (*standing)[i];
            if (point.Size() < 2) continue;
            const std::string& model = models[i % models.size()];
            if (SpawnPerson(model.c_str(), point[0].Number(), point[1].Number(), 0.0) >= 0) ++spawned;
        }
    }
    if (const nawah::json::Value* cars = document.Find("cars")) {
        for (size_t i = 0; i < cars->Size(); ++i) {
            const nawah::json::Value& car = (*cars)[i];
            std::vector<double> points;
            if (!readPoints(car, &points)) continue;
            const std::string model = car.MemberString("model", "scenes/player/car-a.glb");
            const int index = SpawnVehicle(model.c_str(), points[0], points[1]);
            if (index < 0) continue;
            SetPersonRoute(index, points.data(), static_cast<int>(points.size()), car.MemberNumber("speed", 6.0));
            ++spawned;
        }
    }
    std::fprintf(stderr, "nawah: crowd '%s': %d actor(s)\n", path, spawned);
    return spawned;
}

bool SetPersonPause(int index, double seconds) {
    if (index < 0 || static_cast<size_t>(index) >= g_pedestrians.size()) return false;
    g_pedestrians[static_cast<size_t>(index)].pauseSeconds = seconds > 0.0 ? static_cast<float>(seconds) : 0.0f;
    return true;
}

// Where a person stands, and which way they look. Written straight to the node
// and the model rather than through RebuildNodeMatrix, which would also say the
// geometry changed: a pavement full of people would then rebuild the shadow map
// and the occlusion term every single frame for a body that is a metre tall.
void PlacePerson(Pedestrian& ped, const nawah::Vec3& feet, float yawDegrees) {
    if (ped.node < 0 || static_cast<size_t>(ped.node) >= g_nodes.size()) return;
    SceneNode& node = g_nodes[static_cast<size_t>(ped.node)];
    node.placement.position = feet;
    if (std::getenv("NAWAH_POS_DEBUG") != nullptr) {
        std::fprintf(stderr, "pos person %d %.3f %.3f\n", ped.node, static_cast<double>(feet.x), static_cast<double>(feet.z));
    }
    node.placement.rotationYDegrees = yawDegrees;
    // The shadow map is cached, so a person who moves has to invalidate it or
    // their shadow stays where the first frame left it.
    if (g_renderer != nullptr) g_renderer->InvalidateShadow();
    // The scale has to be in this matrix too: a scanned rig is authored in
    // centimetres, and a person who walks out of their own scale turns into a
    // building-sized silhouette the moment they take a step.
    const float s = node.placement.scale;
    node.matrix = nawah::Mat4::Translation(feet) *
                  nawah::Mat4::RotationY(yawDegrees * 3.14159265358979323846f / 180.0f) *
                  nawah::Mat4::Scale(nawah::Vec3(s, s, s));
    if (ped.model != nullptr) ped.model->SetPlacement(node.matrix);
}

// A chance in [0, 1). xorshift: the whole random system for a street, and it
// needs no library, no state beyond one word per person, and no allocation.
// An angle folded into (-180, 180]: the shortest way round from one facing to
// another, so a turn of 350 degrees is a turn of -10 and not the long way.
float WrapDegrees(float degrees) {
    while (degrees > 180.0f) degrees -= 360.0f;
    while (degrees <= -180.0f) degrees += 360.0f;
    return degrees;
}

// How fast a person turns on the spot. Nobody pivots: they slow down, the body
// comes round over about half a second, and only then do they walk on at speed.
const float kTurnDegreesPerSecond = 210.0f;

float NextChance(unsigned int* state) {
    unsigned int value = *state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    *state = value;
    return static_cast<float>(value & 0xFFFFFFu) / 16777216.0f;
}

void UpdatePeople(float dt) {
    if (g_pedestrians.empty()) return;
    if (dt < 0.0f) dt = 0.0f;

    for (size_t i = 0; i < g_pedestrians.size(); ++i) {
        Pedestrian& ped = g_pedestrians[i];
        if (ped.model == nullptr || ped.node < 0 || static_cast<size_t>(ped.node) >= g_nodes.size()) continue;
        nawah::Vec3 here = g_nodes[static_cast<size_t>(ped.node)].placement.position;

        // A car has no behaviour: it drives its route and nothing else.
        if (ped.vehicle) {
            if (ped.route.size() >= 2) {
                const nawah::Vec3& target = ped.route[ped.target];
                nawah::Vec3 delta = target - here;
                delta.y = 0.0f;
                const float distance = nawah::Length(delta);
                if (distance < 0.2f) {
                    ped.target = (ped.target + 1) % ped.route.size();
                } else {
                    const nawah::Vec3 direction = delta / distance;
                    const float travel = ped.speed * dt < distance ? ped.speed * dt : distance;
                    const float yaw = std::atan2(direction.x, direction.z) * 180.0f / 3.14159265358979323846f;
                    PlacePerson(ped, here + direction * travel, yaw);
                }
            }
            continue;
        }

        ped.walking = false;
        if (ped.behaviour != 0) {
            ped.behaviourLeft -= dt;
            if (ped.behaviour == 3 && ped.partner >= 0 && static_cast<size_t>(ped.partner) < g_pedestrians.size()) {
                const Pedestrian& other = g_pedestrians[static_cast<size_t>(ped.partner)];
                if (other.node >= 0 && static_cast<size_t>(other.node) < g_nodes.size()) {
                    nawah::Vec3 between = g_nodes[static_cast<size_t>(other.node)].placement.position - here;
                    between.y = 0.0f;
                    if (nawah::Length(between) > 0.01f) {
                        const float wanted = std::atan2(between.x, between.z) * 180.0f / 3.14159265358979323846f;
                        const float error = WrapDegrees(wanted - ped.yaw);
                        const float maxTurn = kTurnDegreesPerSecond * dt;
                        ped.yaw = WrapDegrees(ped.yaw + (error > maxTurn ? maxTurn : (error < -maxTurn ? -maxTurn : error)));
                        PlacePerson(ped, here, ped.yaw);
                    }
                }
            }
            if (ped.behaviourLeft <= 0.0f) {
                ped.behaviour = 0;
                ped.partner = -1;
            }
        } else if (ped.route.size() >= 2) {
            const nawah::Vec3& target = ped.route[ped.target];
            nawah::Vec3 delta = target - here;
            delta.y = 0.0f;
            const float distance = nawah::Length(delta);
            if (distance < 0.12f) {
                ped.target = (ped.target + 1) % ped.route.size();
                // At a corner, a chance of doing something other than walking on.
                const float roll = NextChance(&ped.seed);
                if (roll < 0.22f) {
                    ped.behaviour = 1;                       // stand and look around
                    ped.behaviourLeft = 2.0f + NextChance(&ped.seed) * 4.0f;
                } else if (roll < 0.40f && ped.clipSmoke >= 0) {
                    ped.behaviour = 2;                       // stop for a cigarette
                    ped.behaviourLeft = 6.0f + NextChance(&ped.seed) * 6.0f;
                }
            } else {
                const nawah::Vec3 direction = delta / distance;
                const float wanted = std::atan2(direction.x, direction.z) * 180.0f / 3.14159265358979323846f;
                const float error = WrapDegrees(wanted - ped.yaw);
                const float maxTurn = kTurnDegreesPerSecond * dt;
                ped.yaw = WrapDegrees(ped.yaw + (error > maxTurn ? maxTurn : (error < -maxTurn ? -maxTurn : error)));
                // Walking round a corner is slower than walking straight: the
                // further the body still has to come round, the more it eases off,
                // and a person who is not facing the way they are going barely
                // moves at all.
                const float alignment = 1.0f - std::min(1.0f, std::fabs(error) / 90.0f);
                const float speed = ped.speed * (0.2f + 0.8f * alignment);
                const float travel = speed * dt < distance ? speed * dt : distance;
                nawah::Vec3 next = here + direction * travel;
                // The ground a person walks onto is not always the height they
                // started at: a kerb, a step, a pavement a few centimetres up.
                const float top = FloorUnder(next, 0.55f);
                if (top > -1.0e29f) next.y = top;
                PlacePerson(ped, next, ped.yaw);
                ped.walking = alignment > 0.35f;
                here = next;
            }
        }

        // Meeting somebody. Two people walking towards each other and close
        // enough roll for it; when it lands they both stop, turn to each other and
        // talk for a few seconds, then walk on. This is the whole of the social
        // behaviour, and it is what stops a pavement reading as a conveyor belt.
        if (ped.behaviour == 0 && ped.walking && ped.partner < 0) {
            for (size_t j = 0; j < g_pedestrians.size(); ++j) {
                if (j == i) continue;
                Pedestrian& other = g_pedestrians[j];
                if (other.vehicle || other.behaviour != 0 || other.partner >= 0) continue;
                if (other.node < 0 || static_cast<size_t>(other.node) >= g_nodes.size()) continue;
                nawah::Vec3 between = g_nodes[static_cast<size_t>(other.node)].placement.position - here;
                between.y = 0.0f;
                const float gap = nawah::Length(between);
                if (gap < 0.4f || gap > 3.2f) continue;
                const float yawRadians = ped.yaw * 3.14159265358979323846f / 180.0f;
                const nawah::Vec3 heading(std::sin(yawRadians), 0.0f, std::cos(yawRadians));
                if (nawah::Dot(heading, between / gap) < 0.55f) continue;   // walking towards each other
                if (NextChance(&ped.seed) > ped.greetChance) continue;
                ped.behaviour = 3;
                ped.partner = static_cast<int>(j);
                ped.behaviourLeft = 3.5f + NextChance(&ped.seed) * 3.0f;
                other.behaviour = 3;
                other.partner = static_cast<int>(i);
                other.behaviourLeft = ped.behaviourLeft;
                std::fprintf(stderr, "nawah: %zu and %zu stop to talk\n", i, j);
                break;
            }
        }

        const bool walking = ped.behaviour == 0;
        ped.talking = ped.behaviour == 3;
        int wanted = ped.clipIdle;
        if (ped.behaviour == 3) wanted = ped.clipTalk;
        else if (ped.behaviour == 2) wanted = ped.clipSmoke;
        else if (walking) wanted = ped.clipWalk;
        if (wanted >= 0) ped.model->PlayClip(wanted, true);
        ped.model->SetAnimationSpeed(walking ? ped.speed / (ped.stride > 0.05f ? ped.stride : kWalkStrideMetres) : 1.0f);
        // The pose is rebuilt every frame whether the person moved or not: an idle
        // clip breathes, and a body that stops updating freezes mid-stride.
        ped.model->UpdateAnimation(dt);
    }
}

void UpdateNodeBounds() {
    nawah::Vec3 low(1e30f, 1e30f, 1e30f);
    nawah::Vec3 high(-1e30f, -1e30f, -1e30f);
    bool any = false;
    for (const SceneNode& node : g_nodes) {
        if (node.model == nullptr) continue;
        for (int corner = 0; corner < 8; ++corner) {
            const nawah::Vec3 local((corner & 1) ? node.model->BoundsMax().x : node.model->BoundsMin().x,
                                    (corner & 2) ? node.model->BoundsMax().y : node.model->BoundsMin().y,
                                    (corner & 4) ? node.model->BoundsMax().z : node.model->BoundsMin().z);
            const nawah::Vec3 world = node.matrix.TransformPoint(local);
            low = nawah::Min(low, world);
            high = nawah::Max(high, world);
            any = true;
        }
    }
    if (any) {
        g_boundsMin = low;
        g_boundsMax = high;
        g_haveBounds = true;
    }
}

bool SetNodePositionByName(const std::string& name, double x, double y, double z) {
    const int index = FindNode(name);
    if (index < 0) {
        char line[512];
        std::snprintf(line, sizeof(line),
                      "no node named '%s'; this scene has %d node(s), NawahNodeName(0..%d) lists them",
                      name.c_str(), static_cast<int>(g_nodes.size()), static_cast<int>(g_nodes.size()) - 1);
        g_nodeError = line;
        std::fprintf(stderr, "engine: %s\n", line);
        return false;
    }
    SceneNode& node = g_nodes[static_cast<size_t>(index)];
    node.placement.position = nawah::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
    RebuildNodeMatrix(node);
    UpdateNodeBounds();
    g_nodeError.clear();
    return true;
}

bool SetNodeRotationByName(const std::string& name, double degrees) {
    const int index = FindNode(name);
    if (index < 0) {
        char line[512];
        std::snprintf(line, sizeof(line), "no node named '%s'; this scene has %d node(s)",
                      name.c_str(), static_cast<int>(g_nodes.size()));
        g_nodeError = line;
        std::fprintf(stderr, "engine: %s\n", line);
        return false;
    }
    SceneNode& node = g_nodes[static_cast<size_t>(index)];
    node.placement.rotationYDegrees = static_cast<float>(degrees);
    RebuildNodeMatrix(node);
    UpdateNodeBounds();
    g_nodeError.clear();
    return true;
}

bool SetNodeScaleByName(const std::string& name, double scale) {
    const int index = FindNode(name);
    if (index < 0) {
        char line[512];
        std::snprintf(line, sizeof(line), "no node named '%s'; this scene has %d node(s)",
                      name.c_str(), static_cast<int>(g_nodes.size()));
        g_nodeError = line;
        std::fprintf(stderr, "engine: %s\n", line);
        return false;
    }
    SceneNode& node = g_nodes[static_cast<size_t>(index)];
    node.placement.scale = static_cast<float>(scale);
    RebuildNodeMatrix(node);
    UpdateNodeBounds();
    g_nodeError.clear();
    return true;
}

// The renderer's counters are reset at the start of a frame, so a reader that
// arrives mid-frame sees half a frame. The page reads this snapshot instead,
// taken when the frame was finished.
nawah::Renderer::Stats g_lastFrameStats;

// The page can name a scene with ?scene=; the browser has no environment.
std::string g_sceneOverride;

// Which scene opens when nothing names one. The packed corner is the desktop
// default: it carries its own textures, so a fresh clone opens something real
// with no setup. The web build overrides this at build time (see CMakeLists)
// because the corner also pulls a 75 MB scan, and a phone is not going to wait
// for that; the kit scene is 8 MB of files and is the whole street kit.
#ifndef NAWAH_DEFAULT_SCENE
#define NAWAH_DEFAULT_SCENE "scenes/packed/corner.nawah"
#endif

// "scenes/lib/../../Assets/Library/x.png" is the same file as
// "Assets/Library/x.png", and the second one is the one a person can act on.
std::string TidyPath(const std::string& path) {
    std::vector<std::string> parts;
    std::string current;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            if (current == "..") {
                if (!parts.empty()) parts.pop_back();
            } else if (!current.empty() && current != ".") {
                parts.push_back(current);
            }
            current.clear();
        } else {
            current.push_back(path[i]);
        }
    }
    std::string tidy;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) tidy.push_back('/');
        tidy += parts[i];
    }
    return tidy;
}

void NoteMissing(const char* kind, const std::string& path) {
    const std::string tidy = TidyPath(path);
    for (const MissingFile& entry : g_missing) {
        if (entry.kind == kind && entry.path == tidy) return;
    }
    g_missing.push_back({kind, tidy});
}

// Lets the glTF reader pull a texture that sits next to the model file.
bool LoadExternalFile(void* user, const char* path, std::vector<unsigned char>* out) {
    const bool loaded = static_cast<nawah::Platform*>(user)->LoadFile(path, out);
    if (!loaded) NoteMissing("texture", path);
    return loaded;
}

// The Hub page asks the engine what it is doing. These pointers are set once the
// engine is up; until then the page sees "not ready".
nawah::Scene* g_scene = nullptr;
nawah::Model* g_model = nullptr;
bool g_ready = false;
bool g_paused = false;
// Play runs the simulation and locks editing; stop puts everything back. Declared
// up here because the edit entry points check it before they touch a node.
bool g_playing = false;

// ---- idle ------------------------------------------------------------------
// The page must not pay for frames nobody asked for. A frame is drawn only when
// what it would draw differs from what is already on screen: the camera, the
// pieces, the applied request count. A phone left on the landing page, or an
// editor with nothing moving, then costs a wake-up and a comparison per tick
// instead of a shadow pass, an AO pass and a full PBR frame.
double g_framesDrawn = 0.0;
unsigned long long g_frameRequests = 0;
bool g_hidden = false;
struct FrameKey {
    float x = 1.0e30f, y = 0.0f, z = 0.0f, yaw = 0.0f, pitch = 0.0f;
    unsigned long long nodes = 0;
    int applied = -1;
    unsigned long long requests = 0;
    bool valid = false;
    unsigned long long serial = 0;
};
FrameKey g_lastFrameKey;
// One frame on request while paused: the Step button. Cleared by the frame that
// uses it, so a step is one frame and the next one is held again.
bool g_stepOnce = false;

#if defined(__EMSCRIPTEN__)
// A frame the page can read back: the engine copies the colour buffer into this
// array, and the page turns it into a PNG. Without it a screenshot of a WebGL
// canvas depends on the compositor, which is not something to build a check on.
unsigned char* g_captureBuffer = nullptr;
int g_captureWidth = 0;
int g_captureHeight = 0;
bool g_captureRequested = false;
bool g_captureReady = false;
#endif
double g_framesPerSecond = 0.0;
double g_loadMilliseconds = 0.0;
char g_lastError[512] = {0};

// The page's numbers, gathered in one place. Two readers use it: the exported
// NawahStats() for a page that can call into the module, and the per-frame push
// for a page that cannot, which is every page in WebKit.
static int FillStats(double* out) {
    const int count = 12;
    if (out == nullptr) return 0;
    out[0] = g_framesPerSecond;
    out[1] = g_loadMilliseconds;
    int vertices = 0;
    if (g_loadedModels != nullptr) {
        for (const nawah::Model* model : *g_loadedModels) {
            if (model == nullptr) continue;
            vertices += model->VertexCount();
        }
    }
    out[2] = static_cast<double>(g_lastFrameStats.triangles);
    out[3] = static_cast<double>(g_lastFrameStats.drawCalls);
    out[4] = static_cast<double>(vertices);
    // Distinct textures on the GPU, not the sum of what each model asks for.
    out[5] = static_cast<double>(nawah::TextureCache::Count());
    if (g_scene != nullptr) {
        const nawah::Vec3 position = g_scene->GetCamera().Position();
        out[6] = position.x;
        out[7] = position.y;
        out[8] = position.z;
        const nawah::Vec3 direction = g_scene->GetLight().direction;
        out[9] = direction.x;
        out[10] = direction.y;
        out[11] = direction.z;
    } else {
        for (int i = 6; i < 12; ++i) out[i] = 0.0;
    }
    return count;
}

void SetError(const char* stage, const std::string& message) {
    std::snprintf(g_lastError, sizeof(g_lastError), "%s: %s", stage, message.c_str());
    std::fprintf(stderr, "engine: %s\n", g_lastError);
}

double NowSeconds(nawah::Platform& platform) { return platform.TimeSeconds(); }

} // namespace

// The frame loop. It owns nothing: the platform supplies time, input and a
// surface, the renderer draws, the scene decides where the camera is.
int RunEngine(nawah::Platform& platform) {
    if (!platform.Init()) {
        SetError("platform", "init failed");
        return 1;
    }

    nawah::Renderer renderer;
    if (!renderer.Init()) {
        SetError("renderer", "init failed");
        platform.Shutdown();
        return 1;
    }

    // A real clock for the numbers the engine reports. Platform::TimeSeconds is
    // the scripted clock on the offscreen path, which makes every duration it
    // measures fiction: load time came out as "ready in 0 ms" and the frame rate
    // never printed at all.
    const std::chrono::steady_clock::time_point loadStart = std::chrono::steady_clock::now();

    // Which scene to open. The web page and the offscreen renderer both use the
    // same default, and both honour NAWAH_SCENE when it is set.
    const char* sceneEnvironment = std::getenv("NAWAH_SCENE");
    // The full street is one variable away (NAWAH_SCENE=scenes/street-real.nawah,
    // or ?scene= in the page).
    const std::string scenePath = (sceneEnvironment != nullptr && *sceneEnvironment != '\0')
                                ? sceneEnvironment
                                : (g_sceneOverride.empty() ? std::string(NAWAH_DEFAULT_SCENE)
                                                           : g_sceneOverride);

#if NAWAH_PHYSICS
    // The world is off unless something asks for it: NAWAH_PHYSICS=1 for a build
    // or a run, NawahSetPhysics(1) from the page. Nothing on the screen changes
    // until it is on.
    if (const char* physicsEnvironment = std::getenv("NAWAH_PHYSICS")) {
        g_physicsOn = physicsEnvironment[0] != '\0' && physicsEnvironment[0] != '0';
    }
#endif

    nawah::SceneDescription description;
    std::string error;
    if (!nawah::LoadSceneFile(platform, scenePath, &description, &error)) {
        SetError("scene", error);
        renderer.Shutdown();
        platform.Shutdown();
        return 1;
    }

    // Every model the scene names is loaded on its own. One bad file is a
    // warning and a skipped model, not a dead engine: the library this engine
    // reads from is filled with files from everywhere.
    g_platform = &platform;
    std::vector<std::unique_ptr<nawah::Model>>& ownedModels = g_ownedModels;
    std::vector<nawah::Model*>& models = g_models;
    nawah::Vec3 boundsMin(0.0f, 0.0f, 0.0f);
    nawah::Vec3 boundsMax(0.0f, 0.0f, 0.0f);
    bool haveBounds = false;
    int skipped = 0;
    std::map<std::string, int> pathCounts;

    for (const nawah::ModelPlacement& placement : description.models) {
        const std::string& modelPath = placement.path;
        std::vector<unsigned char> fileBytes;
        if (!platform.LoadFile(modelPath.c_str(), &fileBytes)) {
            std::fprintf(stderr, "engine: skipping '%s': could not be read\n", modelPath.c_str());
            NoteMissing("model", modelPath);
            ++skipped;
            continue;
        }

        // Files the model refers to are resolved next to it.
        std::string basePath = modelPath;
        const size_t slash = basePath.find_last_of('/');
        basePath = slash == std::string::npos ? std::string() : basePath.substr(0, slash + 1);

        nawah::GltfModel gltf;
        if (!gltf.Load(std::move(fileBytes), basePath, LoadExternalFile, &platform, &error)) {
            std::fprintf(stderr, "engine: skipping '%s': %s\n", modelPath.c_str(), error.c_str());
            NoteMissing("model", modelPath);
            ++skipped;
            continue;
        }

        std::unique_ptr<nawah::Model> model(new nawah::Model());
        int textureCap = placement.maxTextureSize > 0 ? placement.maxTextureSize : description.maxTextureSize;
        // The tier is a ceiling, not a target: a scene that asks for 1024 maps
        // on a phone that cannot hold them gets the phone's number instead.
        if (nawah::g_quality.textureMax > 0 && (textureCap <= 0 || textureCap > nawah::g_quality.textureMax)) {
            textureCap = nawah::g_quality.textureMax;
        }
        if (!model->Upload(gltf, textureCap, &error)) {
            std::fprintf(stderr, "engine: skipping '%s': %s\n", modelPath.c_str(), error.c_str());
            NoteMissing("model", modelPath);
            ++skipped;
            continue;
        }
        gltf.ReleaseSource();

        // Where the scene put this copy. Rotation is about Y, the only axis a
        // kit piece or a parked car needs; scale is uniform.
        const nawah::Mat4 instance =
            nawah::Mat4::Translation(placement.position) *
            nawah::Mat4::RotationY(placement.rotationYDegrees * 3.14159265358979323846f / 180.0f) *
            nawah::Mat4::Scale(nawah::Vec3(placement.scale, placement.scale, placement.scale));
        model->SetPlacement(instance);

        // The shadow map is fitted to the scene's bounds, so those bounds have
        // to be the placed bounds, not the file's own.
        nawah::Vec3 placedMin(1e30f, 1e30f, 1e30f);
        nawah::Vec3 placedMax(-1e30f, -1e30f, -1e30f);
        for (int corner = 0; corner < 8; ++corner) {
            const nawah::Vec3 local((corner & 1) ? model->BoundsMax().x : model->BoundsMin().x,
                                    (corner & 2) ? model->BoundsMax().y : model->BoundsMin().y,
                                    (corner & 4) ? model->BoundsMax().z : model->BoundsMin().z);
            const nawah::Vec3 world = instance.TransformPoint(local);
            placedMin = nawah::Min(placedMin, world);
            placedMax = nawah::Max(placedMax, world);
        }

        if (!haveBounds) {
            boundsMin = placedMin;
            boundsMax = placedMax;
            haveBounds = true;
        } else {
            boundsMin = nawah::Min(boundsMin, placedMin);
            boundsMax = nawah::Max(boundsMax, placedMax);
        }
        models.push_back(model.get());
        ownedModels.push_back(std::move(model));

        SceneNode node;
        node.placement = placement;
        node.model = models.back();
        node.matrix = instance;
        if (placement.name.empty()) {
            node.name = placement.path + "#" + std::to_string(pathCounts[placement.path]++);
        } else {
            node.name = placement.name;
        }
        g_nodes.push_back(node);
    {
        nawah::Vec3 low, high;
        if (NodeWorldBox(g_nodes.back(), &low, &high)) {
            std::fprintf(stderr, "nawah: node '%s' box %.1f %.1f %.1f .. %.1f %.1f %.1f mode %s\n",
                         g_nodes.back().name.c_str(), static_cast<double>(low.x), static_cast<double>(low.y),
                         static_cast<double>(low.z), static_cast<double>(high.x), static_cast<double>(high.y),
                         static_cast<double>(high.z), g_nodes.back().placement.mode.c_str());
        } else {
            std::fprintf(stderr, "nawah: node '%s' has no box\n", g_nodes.back().name.c_str());
        }
    }
    }

    // Everything above came from the scene file. Everything after it is a piece
    // the page put there, and those are what a project saves.
    g_sceneNodeCount = static_cast<int>(g_nodes.size());

    // A fresh load shows no body. The node is in the scene, so it has to be told
    // to draw nothing rather than be left to whatever look it was given.
    g_bodyVisible = false;
    {
        const int bodyIndex = FindNode("player-body");
        if (bodyIndex >= 0 && g_nodes[static_cast<size_t>(bodyIndex)].model != nullptr) {
            g_nodes[static_cast<size_t>(bodyIndex)].model->SetLook(BodyTint(), 0.0f);
        }
    }

    // One block, once, at the end of the load: what is missing, where each file was
    // expected, and what to do about it. A list of paths with no next step is only
    // half a fix.
    if (!g_missing.empty()) {
        int missingModels = 0;
        int missingTextures = 0;
        for (const MissingFile& entry : g_missing) {
            if (entry.kind == "model") ++missingModels; else ++missingTextures;
        }
        char line[512];
        g_missingReport = "scene '" + scenePath + "': ";
        std::snprintf(line, sizeof(line), "%d file(s) it names are not here (%d model(s), %d texture(s))\n",
                      static_cast<int>(g_missing.size()), missingModels, missingTextures);
        g_missingReport += line;
        for (const MissingFile& entry : g_missing) {
            std::snprintf(line, sizeof(line), "  %-7s %s\n", entry.kind.c_str(), entry.path.c_str());
            g_missingReport += line;
        }
        g_missingReport +=
            "what to do: every path above is relative to the top of the checkout, so run the\n"
            "  engine from there. The street scenes take their textures from Assets/Library,\n"
            "  which is part of this repository (33 files, 274 MB for the full street): if that\n"
            "  directory is missing, the checkout is partial. A scene that carries its own\n"
            "  textures needs none of it: try scenes/packed/corner.nawah.\n";
        std::fprintf(stderr, "engine: %s", g_missingReport.c_str());
        std::fflush(stderr);
    }

    if (models.empty()) {
        SetError("models", "none of the scene's models could be loaded");
        renderer.Shutdown();
        platform.Shutdown();
        return 1;
    }
    if (!g_nodes.empty()) {
        std::fprintf(stderr, "nawah: %d node(s), first: %s", static_cast<int>(g_nodes.size()),
                     g_nodes.front().name.c_str());
        if (g_nodes.size() > 1) std::fprintf(stderr, ", %s", g_nodes[1].name.c_str());
        if (g_nodes.size() > 2) std::fprintf(stderr, ", %s", g_nodes[2].name.c_str());
        std::fprintf(stderr, "\n");
    }
    g_loadedModels = &models;
    g_boundsMin = boundsMin;
    g_boundsMax = boundsMax;
    g_haveBounds = haveBounds;
    std::fprintf(stderr, "nawah: %d model(s) loaded, %d skipped\n",
                 static_cast<int>(models.size()), skipped);

    // Distance LOD scales are scene values: a multiple of each model's own
    // radius, so nothing here is one global distance.
    if (description.lodNearScale > 0.0f || description.lodFarScale > 0.0f) {
        renderer.SetLodScales(description.lodNearScale > 0.0f ? description.lodNearScale : 6.0f,
                              description.lodFarScale > 0.0f ? description.lodFarScale : 20.0f);
    }
    std::fprintf(stderr, "nawah: distance LOD at %.1f x / %.1f x model radius\n",
                 static_cast<double>(renderer.LodNearScale()), static_cast<double>(renderer.LodFarScale()));

    if (description.hasMaterialDetail) {
        nawah::MaterialDetail detail;
        detail.enabled = true;
        detail.nameMatch = description.materialDetailName;
        detail.repeatMetres = description.materialDetailRepeat > 0.0f ? description.materialDetailRepeat : 7.0f;
        detail.rotationRadians = description.materialDetailRotation;
        detail.tint = description.materialTint;
        detail.roughnessFloor = description.materialRoughnessFloor;
        renderer.SetMaterialDetail(detail);
        std::fprintf(stderr, "nawah: material detail on '%s', repeat every %.1f m, rotated %.2f rad, tint %.2f %.2f %.2f, roughness floor %.2f\n",
                     detail.nameMatch.c_str(), static_cast<double>(detail.repeatMetres),
                     static_cast<double>(detail.rotationRadians), static_cast<double>(detail.tint.x),
                     static_cast<double>(detail.tint.y), static_cast<double>(detail.tint.z),
                     static_cast<double>(detail.roughnessFloor));
    }

    if (description.materialWetness > 0.0f) {
        // The wet match is its own list. A scene that names a detail material
        // gets that one; a scene that does not gets every name a road surface
        // is called in the pieces we ship and in the user's own road model,
        // which says ROAD_NEW where ours says asphalt.
        const std::string wetName = !description.materialWetNames.empty()
            ? description.materialWetNames
            : (description.hasMaterialDetail
                ? description.materialDetailName
                : "asphalt,asphalt_bare,road_new,road_generic,road_worned,road_weartransparent");
        renderer.SetWetness(description.materialWetness, wetName);
        std::fprintf(stderr, "nawah: wetness %.2f on '%s'\n",
                     static_cast<double>(description.materialWetness), wetName.c_str());
    }

    if (!description.materialCoatNames.empty()) {
        renderer.SetCoatNames(description.materialCoatNames);
        std::fprintf(stderr, "nawah: clear coat on '%s'\n", description.materialCoatNames.c_str());
    }

    if (description.hasWater) {
        nawah::WaterSettings water;
        water.enabled = true;
        water.level = description.waterLevel;
        water.size = description.waterSize > 0.0f ? description.waterSize : 400.0f;
        water.waveStrength = description.waterWaveStrength;
        water.speed = description.waterSpeed;
        renderer.SetWater(water);
        std::fprintf(stderr, "nawah: water at y %.2f, %.0f m across, wave strength %.2f, speed %.2f\n",
                     static_cast<double>(water.level), static_cast<double>(water.size),
                     static_cast<double>(water.waveStrength), static_cast<double>(water.speed));
    }

    if (!description.environmentPath.empty()) {
        nawah::Environment environment;
        if (!environment.LoadFromHdr(platform, description.environmentPath, &error)) {
            // A missing HDRI is a warning: the scene still lights itself with the
            // hemisphere ambient. Nothing about a light should stop the engine.
            std::fprintf(stderr, "engine: environment not loaded: %s\n", error.c_str());
        } else {
        renderer.SetEnvironment(environment);
        renderer.SetEnvironmentIntensity(description.environmentIntensity);
        std::fprintf(stderr, "nawah: environment '%s', brightest %.1f at (%.2f %.2f %.2f)\n",
                     description.environmentPath.c_str(), environment.BrightestLuminance(),
                     environment.BrightestDirection().x, environment.BrightestDirection().y,
                     environment.BrightestDirection().z);
        }
    }

    nawah::CameraPath cameraPath;
    if (!description.pathPath.empty()) {
        if (!cameraPath.Load(platform, description.pathPath, &error)) {
            SetError("camera path", error);
            renderer.Shutdown();
            platform.Shutdown();
            return 1;
        }
        std::fprintf(stderr, "nawah: camera path '%s', %.1f s\n", description.pathPath.c_str(), cameraPath.Duration());
    }

    nawah::Scene scene;
    scene.Apply(description);
    if (!description.hasCamera) scene.FrameBounds(boundsMin, boundsMax);

    // The reflection probe is captured once, before the first frame: the street
    // does not move, and a pane that reflects the street it stands in is the
    // difference between glass and a pale panel. Shopfront height, mid-block,
    // where the shops the camera passes actually are.
    // NAWAH_PROBE=0 skips the capture, for measuring what the cube costs. A
    // frame rendered that way has no street in its glass and is not a frame to
    // look at, only a number.
    if (const char* probe = std::getenv("NAWAH_PROBE"); probe == nullptr || std::atoi(probe) != 0) {
        nawah::Vec3 probeOrigin(0.0f, 2.10f, 30.0f);
        renderer.RenderProbe(models, probeOrigin, scene.GetLight(), scene.GetSky(), boundsMin, boundsMax);
    }

    g_renderer = &renderer;
    g_scene = &scene;
    g_model = models.front();
    g_loadMilliseconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - loadStart).count() * 1000.0;
    g_ready = true;
#ifdef __EMSCRIPTEN__
    // Tell the page directly instead of waiting to be polled. Reading
    // NawahReady() from JavaScript re-enters a module that Asyncify has
    // suspended between frames, and in WebKit that read comes back zero
    // however long the page waits: the page sits on its loading screen with
    // the engine running behind it. This call goes the other way, out of the
    // module, so there is nothing to re-enter.
    EM_ASM({
        if (typeof window.nawahOnReady === 'function') window.nawahOnReady();
    });
#endif
    {
        int sceneTriangles = 0;
        for (const nawah::Model* model : models) sceneTriangles += model->TriangleCount();
        std::fprintf(stderr, "nawah: '%s' ready in %.0f ms, %d model(s), %d triangles\n",
                     scene.Name().c_str(), g_loadMilliseconds, static_cast<int>(models.size()),
                     sceneTriangles);
    }
    // One line for the texture cache: how many textures the scene asked for
    // against how many were actually uploaded. If those two numbers are equal,
    // nothing is being shared and every shared map is on the GPU once per model.
    std::fprintf(stderr, "nawah: texture cache: %ld request(s), %d upload(s), %.1f MB resident\n",
                 nawah::TextureCache::Requests(), nawah::TextureCache::Count(),
                 static_cast<double>(nawah::TextureCache::Bytes()) / (1024.0 * 1024.0));

    const double loopStart = NowSeconds(platform);
    // A scene can carry a Lua script. It runs after the scene has updated and
    // before the frame is drawn, so it sees this frame's input and can move the
    // camera or anything else the engine exposes.
    nawah::ScriptHost script;
    if (!description.scriptPath.empty()) {
        nawah::ScriptHost::Context scriptContext;
        scriptContext.scene = &scene;
        scriptContext.model = models.front();
        scriptContext.renderer = &renderer;
        scriptContext.input = &platform.GetInput();
        scriptContext.nodeMode = [](const char* name) -> const char* {
            const int index = FindNode(std::string(name != nullptr ? name : ""));
            if (index < 0) {
                g_nodeError = std::string("no node named '") + (name != nullptr ? name : "") + "'";
                return nullptr;
            }
            return g_nodes[static_cast<size_t>(index)].placement.mode.c_str();
        };
        scriptContext.setNodeMode = [](const char* name, const char* mode) -> bool {
            return SetNodeModeByName(std::string(name != nullptr ? name : ""), mode) != 0;
        };
        scriptContext.nodeError = []() -> const char* { return g_nodeError.c_str(); };
        scriptContext.walkerEnable = [](double x, double y, double z) {
            g_walker.enabled = true;
            g_walker.feet = nawah::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
            g_walker.vy = 0.0f;
            g_walker.grounded = false;
            g_walker.accumulator = 0.0;
        };
        scriptContext.walkerDrive = [](double dx, double dz) {
            g_walker.driveX = static_cast<float>(dx);
            g_walker.driveZ = static_cast<float>(dz);
        };
        scriptContext.walkerPosition = [](double* x, double* y, double* z) {
            *x = g_walker.feet.x; *y = g_walker.feet.y; *z = g_walker.feet.z;
        };
        scriptContext.walkerGrounded = []() -> bool { return g_walker.grounded; };
        scriptContext.walkerFollow = [](bool on) { g_playerFollow = on; };
        scriptContext.placeModel = [](const char* path, double x, double y, double z, double rot) -> bool {
            std::string placeError;
            const bool ok = PlaceModel(path != nullptr ? path : "",
                                       nawah::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)),
                                       static_cast<float>(rot), &placeError);
            if (!ok) g_nodeError = placeError;
            return ok;
        };
        scriptContext.personSpawn = [](const char* path, double x, double z, double y) -> int {
            return SpawnPerson(path, x, z, y);
        };
        scriptContext.personRoute = [](int index, const double* points, int count, double speed) -> bool {
            return SetPersonRoute(index, points, count, speed);
        };
        scriptContext.personScale = [](int index, double metres) -> bool {
            return SetPersonScale(index, metres);
        };
        scriptContext.personTint = [](int index, double r, double g, double b) -> bool {
            return SetPersonTint(index, r, g, b);
        };
        scriptContext.personStride = [](int index, double metres) -> bool {
            return SetPersonStride(index, metres);
        };
        scriptContext.personPause = [](int index, double seconds) -> bool {
            return SetPersonPause(index, seconds);
        };
        scriptContext.personCount = []() -> int { return static_cast<int>(g_pedestrians.size()); };
        scriptContext.vehicleSpawn = [](const char* path, double x, double z) -> int {
            return SpawnVehicle(path, x, z);
        };
        scriptContext.personBehaviour = [](int index, const char* behaviour, double seconds) -> bool {
            return SetPersonBehaviour(index, behaviour, seconds);
        };
        scriptContext.crowdLoad = [](const char* path) -> int { return LoadCrowd(path); };
        scriptContext.overlapCount = [](double x0, double y0, double z0, double x1, double y1, double z1) -> int {
            return CollectOverlaps(nawah::Vec3(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(z0)),
                                   nawah::Vec3(static_cast<float>(x1), static_cast<float>(y1), static_cast<float>(z1)),
                                   nullptr);
        };
        script.SetContext(scriptContext);
        if (!script.Load(platform, description.scriptPath, &error)) {
            // A broken script is a warning, not a crash: the scene still renders.
            std::fprintf(stderr, "engine: script not loaded: %s\n", error.c_str());
        } else {
            std::fprintf(stderr, "nawah: script '%s' loaded\n", description.scriptPath.c_str());
            script.Start();
        }
    }

    // A way to see the runtime transform working with nothing but a command line:
    //   NAWAH_MOVE_NODE="<name> <dx> <dy> <dz>" NAWAH_MOVE_AT=<frame index>
    // moves that node before the given frame is drawn, so two frames show it in
    // two places, and prints how long a move costs.
    std::string moveSpec;
    if (const char* moveEnvironment = std::getenv("NAWAH_MOVE_NODE")) moveSpec = moveEnvironment;
    int moveAtFrame = 1;
    if (const char* atEnvironment = std::getenv("NAWAH_MOVE_AT")) moveAtFrame = std::atoi(atEnvironment);
    int renderedFrames = 0;

    double previous = NowSeconds(platform);
    std::chrono::steady_clock::time_point fpsWindowStart = std::chrono::steady_clock::now();
    int fpsFrames = 0;
    // Time actually spent drawing, not time elapsed. With the loop asleep between
    // frames, frames divided by wall time reported a frame time that included the
    // sleep - a quiet editor claimed enormous frame times, and a busy one looked
    // the same as an idle one. This counts only the frames that were drawn and
    // only the time they took.
    double fpsBusySeconds = 0.0;

    while (platform.PumpEvents()) {
        // The page asks for the walker through NawahWalkerShow; a run asks the
        // same way, once the camera is on the scene's own position, and prints
        // what the call returned - so a missing walker is a number, not a note.
        static int walkerFrame = 0;
        ++walkerFrame;
        if (const char* walkEnvironment = std::getenv("NAWAH_WALK_FORWARD")) {
            // The update clears the drive every frame, so a headless walk has to
            // ask again every frame, the same as a held key does.
            NawahWalkerDrive(0.0, std::atof(walkEnvironment));
        }
        if (std::getenv("NAWAH_WALK_FORWARD") != nullptr && walkerFrame % 5 == 0) {
            const int bodyIndex = FindNode("player-body");
            const float bodyZ = bodyIndex >= 0 ? g_nodes[static_cast<size_t>(bodyIndex)].matrix.m[14] : 0.0f;
            std::fprintf(stderr, "nawah: walk frame %d feet z %.2f body z %.2f\n",
                         walkerFrame, static_cast<double>(g_walker.feet.z), static_cast<double>(bodyZ));
        }
        if (walkerFrame == 3) {
            if (std::getenv("NAWAH_MODEL_DEBUG") != nullptr) {
                for (const SceneNode& node : g_nodes) {
                    if (node.model == nullptr) continue;
                    std::fprintf(stderr, "nawah: model debug '%s' -> %p\n",
                                 node.name.c_str(), static_cast<const void*>(node.model));
                }
            }
            if (const char* walkEnvironment = std::getenv("NAWAH_WALK_FORWARD")) {
                // A run can walk him too, so "does the body follow" is measured
                // rather than assumed: metres per second, straight ahead.
                NawahWalkerDrive(0.0, std::atof(walkEnvironment));
                std::fprintf(stderr, "nawah: walk forward %.2f m/s\n", std::atof(walkEnvironment));
            }
            if (const char* walkerEnvironment = std::getenv("NAWAH_WALKER")) {
                const int shown = NawahWalkerShow(
                    walkerEnvironment[0] != '\0' && walkerEnvironment[0] != '0' ? 1 : 0);
                std::fprintf(stderr, "nawah: walker show -> %d%s\n", shown,
                             shown ? "" : (g_nodeError.empty() ? "" : (" (" + g_nodeError + ")").c_str()));
            }
        }
#if defined(__EMSCRIPTEN__)
        if (g_hidden) {
            // Nothing behind a locked screen: no draw, no physics, no uploads.
            emscripten_sleep(250);
            previous = NowSeconds(platform);
            continue;
        }
        if (g_paused && !g_stepOnce) {
            // Paused: keep yielding to the browser so the page stays responsive,
            // but do not touch the GPU. The last frame stays on screen.
            //
            // A queued edit is still a promise the page made to the person, and
            // the editor keeps the engine paused whenever it is idle, so this is
            // where an inspector write actually lands. Skipping it here is what
            // let an edit sit in the queue until something else woke the engine -
            // play, for instance, which then started from a scene the person had
            // already changed.
            KeepQueuedEdits();
            emscripten_sleep(16);
            previous = NowSeconds(platform);
            continue;
        }
        // A step is exactly one frame from a held state, then held again.
        if (g_paused && g_stepOnce) g_stepOnce = false;
#endif

        const double now = NowSeconds(platform);
        double dt = now - previous;
        previous = now;

        // A phone that was in the background can hand back a huge delta. The clamp
        // is 0.25 s, the same ceiling the walker's and the physics world's
        // accumulators use, so a resume replays at most a quarter second and never
        // teleports anything across the city.
        if (dt > 0.25) dt = 0.25;
        if (dt < 0.0) dt = 0.0;

        if (cameraPath.Empty() || !nawah::CameraPathOwns(g_freeCamera)) {
            scene.Update(dt, platform.GetInput());
        } else {
            // A path owns the camera: the move is a function of time, not of the
            // frame rate, so the same seconds give the same picture anywhere.
            const double pathTime = platform.HasScriptedTime() ? now : (now - loopStart);
            cameraPath.Sample(static_cast<float>(pathTime), &scene.GetCamera());
        }

        const int width = platform.Width();
        const int height = platform.Height();
        scene.GetCamera().SetAspect(height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f);

        if (script.Active()) script.Update(dt);

        KeepQueuedEdits();

#if NAWAH_PHYSICS
        if (g_physicsOn) {
            SyncPhysicsComponents();
            // The world only moves while the simulation is running. In edit mode
            // the bodies exist - so a piece really is physical, and the body count
            // is honest - but nothing is stepped: a piece put down stays where it
            // was put until Play is pressed. Stepping in edit mode was physics
            // running before anyone asked for it.
            if (g_playing) {
                g_physics.Step(static_cast<float>(dt));
                UpdatePhysicalNodes();
            }
        }
#endif
        UpdatePeople(static_cast<float>(dt));

        if (g_walker.enabled) {
            // Fixed timestep, with a cap on how much of a stall one frame may
            // replay: a two-second hitch must not turn into a two-second fall.
            const double fixedStep = 1.0 / 120.0;
            g_walker.accumulator += dt;
            if (g_walker.accumulator > 0.25) g_walker.accumulator = 0.25;
            while (g_walker.accumulator >= fixedStep) {
                WalkerStep(static_cast<float>(fixedStep));
                g_walker.accumulator -= fixedStep;
            }
            if (g_playerFollow) {
                scene.GetCamera().SetPosition(nawah::Vec3(g_walker.feet.x,
                                                          g_walker.feet.y + g_walker.eye,
                                                          g_walker.feet.z));
            }
            // The body follows the feet. No geometry-generation bump: the body
            // moves every frame, and invalidating baked occlusion every frame
            // would cost more than the body is worth.
            const int bodyIndex = FindNode("player-body");
            if (bodyIndex >= 0) {
                SceneNode& body = g_nodes[static_cast<size_t>(bodyIndex)];
                // The placement carries the node's own scale and turn: a rig
                // authored at 4.84 units is a 4.84 m body without them, and a
                // translation alone threw them away every frame.
                const float bodyScale = body.placement.scale > 0.0f ? body.placement.scale : 1.0f;
                body.matrix = nawah::Mat4::Translation(g_walker.feet) *
                              nawah::Mat4::RotationY(body.placement.rotationYDegrees *
                                                     3.14159265358979323846f / 180.0f) *
                              nawah::Mat4::Scale(nawah::Vec3(bodyScale, bodyScale, bodyScale));
                if (body.model != nullptr) {
                    body.model->SetPlacement(body.matrix);
                    body.model->MarkLivePlacement();
                    // A skinned model that never plays a clip keeps the empty
                    // palette it was built with, which collapses the mesh to a
                    // point: no clip, no draw. Stand it in its idle clip and
                    // rebuild the palette each frame the body moves.
                    if (!body.model->HasAnimation() || body.model->CurrentClip() < 0) {
                        const int idle = body.model->FindClip("idle");
                        if (idle >= 0) body.model->PlayClip(idle);
                    }
                    body.model->UpdateAnimation(0.0f);
                    // The body is the person, not a silhouette: its own maps and
                    // its own colours. Visibility is the only thing the walker
                    // state changes here. Its scene mode stays ghost so the
                    // walker never collides with the body it is standing in.
                    body.model->SetLook(nawah::Vec3(1.0f, 1.0f, 1.0f), g_bodyVisible ? 1.0f : 0.0f);
                }
            }
        }

        if (!moveSpec.empty() && renderedFrames == moveAtFrame) {
            std::string moveName;
            double dx = 0.0, dy = 0.0, dz = 0.0;
            std::istringstream moveStream(moveSpec);
            moveStream >> moveName >> dx >> dy >> dz;
            const int nodeIndex = FindNode(moveName);
            if (nodeIndex < 0) {
                std::fprintf(stderr, "engine: NAWAH_MOVE_NODE: no node named '%s' (scene has %d)\n",
                             moveName.c_str(), static_cast<int>(g_nodes.size()));
            } else {
                const nawah::Vec3 before = g_nodes[static_cast<size_t>(nodeIndex)].placement.position;
                const std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();
                const int repetitions = 20000;
                for (int i = 0; i < repetitions; ++i) {
                    SetNodePositionByName(moveName, before.x + dx, before.y + dy, before.z + dz);
                }
                const double elapsed = std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - startTime).count();
                std::fprintf(stderr,
                             "engine: moved '%s' from %.2f %.2f %.2f to %.2f %.2f %.2f, %.1f us per call "
                             "(%d calls), node %d of %d\n",
                             moveName.c_str(), static_cast<double>(before.x), static_cast<double>(before.y),
                             static_cast<double>(before.z), before.x + dx, before.y + dy, before.z + dz,
                             elapsed * 1e6 / repetitions, repetitions, nodeIndex,
                             static_cast<int>(g_nodes.size()));
            }
        }
        // What would be drawn now, compared with what was drawn last. Nothing
        // moved and nothing was asked for: the frame is skipped and the GPU is
        // left alone. This is the difference between a page that heats a phone
        // and a page that sits there.
        {
            FrameKey key;
            const nawah::Vec3 eye = scene.GetCamera().Position();
            key.x = eye.x;
            key.y = eye.y;
            key.z = eye.z;
            key.yaw = scene.GetCamera().Yaw();
            key.pitch = scene.GetCamera().Pitch();
            key.applied = g_appliedSerial;
            key.requests = g_frameRequests;
            // A placement, a transform or a mode change sitting in the queue is
            // work this frame has to do. Without it the loop could decide the
            // picture was unchanged and skip forever, leaving the request
            // unapplied - a piece that was placed and never appeared.
            key.serial = static_cast<unsigned long long>(g_requestSerial);
            for (const SceneNode& node : g_nodes) {
                key.nodes = key.nodes * 1099511628211ull + static_cast<unsigned long long>(node.placement.position.x * 1000.0f);
                key.nodes = key.nodes * 1099511628211ull + static_cast<unsigned long long>(node.placement.position.y * 1000.0f);
                key.nodes = key.nodes * 1099511628211ull + static_cast<unsigned long long>(node.placement.position.z * 1000.0f);
                key.nodes = key.nodes * 1099511628211ull + static_cast<unsigned long long>(node.placement.rotationYDegrees * 100.0f);
                key.nodes = key.nodes * 1099511628211ull + static_cast<unsigned long long>(node.placement.scale * 1000.0f);
            }
            const bool same = g_lastFrameKey.valid && key.x == g_lastFrameKey.x && key.y == g_lastFrameKey.y &&
                              key.z == g_lastFrameKey.z && key.yaw == g_lastFrameKey.yaw &&
                              key.pitch == g_lastFrameKey.pitch && key.nodes == g_lastFrameKey.nodes &&
                              key.applied == g_lastFrameKey.applied && key.requests == g_lastFrameKey.requests &&
                              key.serial == g_lastFrameKey.serial;
            // A running simulation is never "unchanged": the loop draws every
            // frame while play is on, because the next frame is the point.
            if (same && !g_playing) {
#if defined(__EMSCRIPTEN__)
                // Yield to the browser, or the page stops answering while the
                // frame is skipped. A native build has no page to yield to, and
                // this call was the one thing that stopped the native target
                // compiling at all - which is why it is guarded here and not
                // only in the two places above.
                emscripten_sleep(16);
#endif
                continue;
            }
            g_lastFrameKey = key;
            g_lastFrameKey.valid = true;
        }
        ++renderedFrames;
        g_framesDrawn += 1.0;
        const std::chrono::steady_clock::time_point frameStart = std::chrono::steady_clock::now();

        renderer.SetTime(now - loopStart);
        renderer.BeginFrame(width, height);

        // The camera for this frame is settled before anything is drawn, so the
        // sky and the geometry are shot from the same place.
        //
        // One owner. While the walker is shown and following, the camera is at
        // its eye; a walk position left over from an arrow chip used to be
        // applied afterwards, which snapped the camera away from the person and
        // stopped the follow dead.
        if (g_walkCamera && !(g_walker.enabled && g_playerFollow) && !NawahCameraOverrideActive()) {
            scene.GetCamera().SetPosition(g_walkPosition);
        }
        // A camera override is a platform asking for a particular shot. The
        // walker keeps walking underneath it - its own state, unseen - so the
        // pose handed back on Clear is asked for at that moment, not captured
        // when the override began.
        static nawah::Vec3 walkerViewForward(0.0f, 0.0f, 1.0f);
        static nawah::Vec3 walkerLastEye(0.0f, 1.65f, -9.0f);
        static nawah::Vec3 walkerLastLook(0.0f, 1.65f, -10.0f);
        static bool overrideAttached = false;
        if (!overrideAttached) {
            overrideAttached = true;
            nawah::CameraOverrideAttach(&scene.GetCamera());
            nawah::CameraOverrideAttachWalkerPose([](nawah::Vec3& eye, nawah::Vec3& look) {
                if (g_walker.enabled && g_playerFollow) {
                    eye = nawah::Vec3(g_walker.feet.x, g_walker.feet.y + g_walker.eye, g_walker.feet.z);
                } else {
                    // No walker in play - a fresh editor session, a camera being
                    // framed before anyone walks. The view to give back is the
                    // one the editor was looking through, not the walker's feet
                    // at the origin, which is underground.
                    eye = walkerLastEye;
                    look = walkerLastLook;
                    return;
                }
                look = nawah::Vec3(eye.x + walkerViewForward.x, eye.y + walkerViewForward.y, eye.z + walkerViewForward.z);
            });
        }
        if (!NawahCameraOverrideActive()) {
            walkerViewForward = scene.GetCamera().Forward();
            const nawah::Vec3 eye = scene.GetCamera().Position();
            walkerLastEye = eye;
            walkerLastLook = nawah::Vec3(eye.x + walkerViewForward.x, eye.y + walkerViewForward.y, eye.z + walkerViewForward.z);
            nawah::CameraOverrideRemember(eye, nawah::Vec3(eye.x + walkerViewForward.x, eye.y + walkerViewForward.y, eye.z + walkerViewForward.z));
        }
        nawah::CameraOverrideApply();
        renderer.DrawSky(scene.GetCamera(), scene.GetSky(), scene.GetLight());
        g_cameraPosition = scene.GetCamera().Position();
        g_cameraForward = scene.GetCamera().Forward();
        g_cameraRight = scene.GetCamera().Right();
        g_cameraUp = nawah::Normalize(nawah::Cross(g_cameraRight, g_cameraForward));
        g_cameraFovY = scene.GetCamera().FovY();
        g_cameraAspect = height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f;

        // One owner. While the walker is shown and following, the camera is at
        // its eye (set above, every frame); a walk position left over from an
        // arrow chip used to be applied here afterwards, which snapped the
        // camera away from the person and stopped the follow dead.
        if (g_walkCamera && !(g_walker.enabled && g_playerFollow)) {
            scene.GetCamera().SetPosition(g_walkPosition);
            g_cameraPosition = g_walkPosition;
        }

        // Every click waiting is applied in this frame, not one of them: a queue
        // drained one request per frame is a click that never lands on a slow
        // machine, and the person watching has no way to tell it was dropped.
        auto applyRequest = [&](const PlacementRequest& request) -> bool {
            if (request.action == 5) {
                // A piece asked for by a street that has since been cleared
                // belongs to that street, not this one: drop it and say so.
                if (request.gen != g_streetGen) { g_placeResult = 0; return false; }
                // A saved piece goes back exactly where it was: no cursor, no
                // selection, no fitting, no building line. It is a fact, not a
                // new click.
                std::string placeError;
                if (PlaceModel(request.path, nawah::Vec3(static_cast<float>(request.a),
                                                         static_cast<float>(request.f),
                                                         static_cast<float>(request.b)),
                               static_cast<float>(request.c), &placeError)) {
                    SceneNode& node = g_nodes.back();
                    node.placement.scale = static_cast<float>(request.d);
                    if (!request.mode.empty()) node.placement.mode = request.mode;
                    if (request.hasState) {
                        node.placement.active = request.stateActive;
                        node.placement.visible = request.stateVisible;
                        node.placement.colour = request.stateColour;
                        node.placement.layer = request.stateLayer;
                        if (!node.placement.active || !node.placement.visible) g_anyInactive = true;
                    }
                    RebuildNodeMatrix(node);
                    ApplyNodeLook(node);
                    // A caller that asked for a fit rather than a size gets the
                    // same fit a click gets, on the same rule.
                    if (request.d <= 0.0 && request.path.find("nawah-store") != std::string::npos) {
                        nawah::Vec3 low, high;
                        if (NodeWorldBox(node, &low, &high)) {
                            const float widest = std::max(high.x - low.x, high.z - low.z);
                            if (widest > kCatalogueFit) {
                                node.placement.scale = kCatalogueFit / widest;
                                RebuildNodeMatrix(node);
                            }
                        }
                    }
                    // Where this piece of the file actually landed. A model that
                    // will not load moves every index after it, so the file's own
                    // numbering is what the parent links are hung on.
                    if (request.pieceIndex >= 0 &&
                        static_cast<size_t>(request.pieceIndex) < g_loadedNodes.size()) {
                        g_loadedNodes[static_cast<size_t>(request.pieceIndex)] =
                            static_cast<int>(g_nodes.size()) - 1;
                    }
                    g_placeResult = 1;
                    MarkApplied(request.id);
                } else {
                    g_placeError = placeError;
                    g_placeResult = 0;
                }
            } else if (request.action == 11) {
                // The end of a street being opened: every piece that was going to
                // land has landed, so the tree the file carried is hung on the
                // pieces it names. A parent that did not land leaves its child
                // standing alone rather than hanging from a piece that is not
                // there - and the open says so instead of failing silently.
                if (request.gen != g_streetGen) { return false; }
                int missing = 0;
                for (size_t i = 0; i < g_pendingChild.size() && i < g_pendingParent.size(); ++i) {
                    const int child = g_pendingChild[i];
                    const int parent = g_pendingParent[i];
                    if (child < 0 || parent < 0 ||
                        static_cast<size_t>(child) >= g_loadedNodes.size() ||
                        static_cast<size_t>(parent) >= g_loadedNodes.size()) continue;
                    const int childNode = g_loadedNodes[static_cast<size_t>(child)];
                    const int parentNode = g_loadedNodes[static_cast<size_t>(parent)];
                    if (childNode < 0 || parentNode < 0) { ++missing; continue; }
                    if (static_cast<size_t>(childNode) >= g_nodes.size() ||
                        static_cast<size_t>(parentNode) >= g_nodes.size()) { ++missing; continue; }
                    g_nodes[static_cast<size_t>(childNode)].parent = parentNode;
                }
                // Parents before children: a child's matrix is built from its
                // parent's, so one pass in node order is enough for a chain.
                for (size_t i = 0; i < g_nodes.size(); ++i) RebuildNodeMatrix(g_nodes[i]);
                if (missing > 0) {
                    g_streetError = "the street opened, but " + std::to_string(missing) +
                                    " piece(s) hang from a piece that is not here and stand alone";
                }
                g_loadedNodes.clear();
                g_pendingChild.clear();
                g_pendingParent.clear();
                g_placeResult = 1;
            } else if (request.action == 1) {
                if (!g_cursorSet) {
                    // Far enough out that the piece is readable whole: at three
                    // metres the first thing placed fills the lens and reads as
                    // a wall of colour rather than as an object in a street.
                    g_placeCursor = nawah::Vec3(g_cameraPosition.x + g_cameraForward.x * kFirstPlacement,
                                                0.0f,
                                                g_cameraPosition.z + g_cameraForward.z * kFirstPlacement);
                    g_placeCursor.x = std::round(g_placeCursor.x * 2.0f) * 0.5f;
                    g_placeCursor.z = std::round(g_placeCursor.z * 2.0f) * 0.5f;
                    g_cursorSet = true;
                }
                std::string placeError;
                if (PlaceModel(request.path, g_placeCursor, 0.0f, &placeError)) {
                    g_selectedNode = static_cast<int>(g_nodes.size()) - 1;
                    g_placeResult = 1;
                    ApplyNodeLook(g_nodes.back());
                    // A model out of the catalogue is authored at whatever size
                    // its maker used: a farm house is 25 m across, a car 45 m
                    // long. Fit it to the street it is standing in, and say so
                    // in the label, rather than dropping a building that covers
                    // the road. Pieces from the street kit keep their own size.
                    if (request.path.find("nawah-store") != std::string::npos) {
                        SceneNode& fitted = g_nodes.back();
                        nawah::Vec3 low, high;
                        if (NodeWorldBox(fitted, &low, &high)) {
                            const float widest = std::max(high.x - low.x, high.z - low.z);
                            if (widest > kCatalogueFit) {
                                fitted.placement.scale = kCatalogueFit / widest;
                                RebuildNodeMatrix(fitted);
                            }
                        }
                        // Anything with a footprint wider than a doorway is a
                        // building, and a building stands on the building line
                        // facing the road, not in the middle of the lane. The
                        // sides alternate, so two of them make a street.
                        if (NodeWorldBox(fitted, &low, &high) &&
                            nawah::IsBuilding(high.x - low.x, high.z - low.z)) {
                            const float side = (g_buildingSide++ % 2 == 0) ? 1.0f : -1.0f;
                            fitted.placement.rotationYDegrees = side > 0.0f ? 90.0f : -90.0f;
                            RebuildNodeMatrix(fitted);
                            if (NodeWorldBox(fitted, &low, &high)) {
                                const float inner = side > 0.0f ? low.x : high.x;
                                const float line = side * kBuildingLine;
                                fitted.placement.position.x += line - inner;
                                RebuildNodeMatrix(fitted);
                            }
                        }
                    }
                    // A car goes to the kerb rather than the middle of the lane.
                    if (request.path.find("CarKit") != std::string::npos ||
                        request.path.find("vehicles") != std::string::npos) {
                        SceneNode& placed = g_nodes.back();
                        nawah::Vec3 low, high;
                        const float halfWidth = NodeWorldBox(placed, &low, &high)
                                              ? (high.x - low.x) * 0.5f : 0.9f;
                        placed.placement.position.x = g_placeCursor.x + (kKerbLine + kCarClearance - halfWidth);
                        RebuildNodeMatrix(placed);
                    }
                    // A model arrives with whatever origin its maker chose. The
                    // street kit puts the origin at the contact point, so a kit
                    // piece sits on the road as authored; a model from elsewhere
                    // is often authored around its centre or its own idea of the
                    // floor, and the Rolls Royce came in with its lowest wheel
                    // point 0.747 m below its origin, which is a car sunk to the
                    // axles. The ground is the contract here, not the origin, so
                    // a placed piece is seated by its bounds: the lowest point
                    // goes to y = 0. A piece whose origin is already there does
                    // not move.
                    {
                        SceneNode& seated = g_nodes.back();
                        nawah::Vec3 low, high;
                        if (NodeWorldBox(seated, &low, &high) && std::fabs(low.y) > 0.001f) {
                            seated.placement.position.y -= low.y;
                            RebuildNodeMatrix(seated);
                        }
                    }
                    // Walk the cursor past the piece just placed, along the way
                    // the camera is facing, so the next one sits beside it.
                    nawah::Vec3 low, high;
                    if (NodeWorldBox(g_nodes.back(), &low, &high)) {
                        const nawah::Vec3 size = high - low;
                        float stepX = 0.0f;
                        float stepZ = 0.0f;
                        nawah::CursorAdvance(g_cameraForward.x, g_cameraForward.z, size.x, size.z,
                                             &stepX, &stepZ);
                        g_placeCursor.x += stepX;
                        g_placeCursor.z += stepZ;
                    }
                } else {
                    g_placeError = placeError;
                    g_placeResult = 0;
                }
            } else if (request.action == 2 && g_selectedNode >= 0 &&
                       static_cast<size_t>(g_selectedNode) < g_nodes.size()) {
                SceneNode& node = g_nodes[static_cast<size_t>(g_selectedNode)];
                node.placement.position.x = std::round((node.placement.position.x + static_cast<float>(request.a)) * 2.0f) * 0.5f;
                node.placement.position.z = std::round((node.placement.position.z + static_cast<float>(request.b)) * 2.0f) * 0.5f;
                RebuildNodeMatrix(node);
                g_placeResult = 1;
            } else if (request.action == 4 && g_selectedNode >= 0 &&
                       static_cast<size_t>(g_selectedNode) < g_nodes.size()) {
                nawah::Vec3 hit;
                if (RayToGround(request.a, request.b, &hit)) {
                    SceneNode& node = g_nodes[static_cast<size_t>(g_selectedNode)];
                    node.placement.position.x = g_snapDrag ? std::round(hit.x * 2.0f) * 0.5f : hit.x;
                    node.placement.position.z = g_snapDrag ? std::round(hit.z * 2.0f) * 0.5f : hit.z;
                    RebuildNodeMatrix(node);
                    g_placeResult = 1;
                }
            } else if (request.action == 3 && g_selectedNode >= 0 &&
                       static_cast<size_t>(g_selectedNode) < g_nodes.size()) {
                SceneNode& node = g_nodes[static_cast<size_t>(g_selectedNode)];
                node.placement.rotationYDegrees = std::fmod(node.placement.rotationYDegrees + static_cast<float>(request.a), 360.0f);
                RebuildNodeMatrix(node);
                g_placeResult = 1;
            } else if (request.action == 6 && g_selectedNode >= 0 &&
                       static_cast<size_t>(g_selectedNode) < g_nodes.size()) {
                // محاذاة: the piece goes onto the grid it was dropped near. The
                // half metre is the one the cursor and a nudge use, so a snapped
                // piece and a nudged one stand on the same lines.
                SceneNode& node = g_nodes[static_cast<size_t>(g_selectedNode)];
                node.placement.position.x = std::round(node.placement.position.x * 2.0f) * 0.5f;
                node.placement.position.z = std::round(node.placement.position.z * 2.0f) * 0.5f;
                RebuildNodeMatrix(node);
                g_placeResult = 1;
            } else if (request.action == 7 && request.a >= 0.0 &&
                       static_cast<size_t>(request.a) < g_nodes.size()) {
                // The inspector writing a value: one piece, named by its index,
                // put exactly where the fields say. Applied here with every other
                // request, so the node vector is never touched mid-frame.
                SceneNode& node = g_nodes[static_cast<size_t>(request.a)];
                node.placement.position.x = static_cast<float>(request.b);
                node.placement.position.y = static_cast<float>(request.f);
                node.placement.position.z = static_cast<float>(request.c);
                node.placement.rotationYDegrees = static_cast<float>(request.d);
                node.placement.scale = static_cast<float>(request.e > 0.0 ? request.e : node.placement.scale);
                RebuildNodeMatrix(node);
                g_placeResult = 1;
            } else if (request.action == 8 && request.a >= 0.0) {
                // Delete: the node and its model leave together, and the
                // selection follows the piece that is now where the old one was
                // rather than pointing at whatever slid into its slot.
                const int index = static_cast<int>(request.a);
                if (index >= 0 && static_cast<size_t>(index) < g_nodes.size()) {
                    // A child of the node being removed takes its place under the
                    // removed node's own parent, and every index above the hole
                    // moves down one. Without this a child keeps a parent index
                    // that now points at whatever slid into the slot, which draws
                    // correctly and is wrong the moment anything else moves.
                    const int inherits = g_nodes[static_cast<size_t>(index)].parent;
                    for (SceneNode& node : g_nodes) {
                        if (node.parent == index) node.parent = (inherits > index) ? inherits - 1 : inherits;
                        else if (node.parent > index) node.parent -= 1;
                    }
                    g_nodes.erase(g_nodes.begin() + index);
                    if (static_cast<size_t>(index) < g_models.size()) {
                        g_models.erase(g_models.begin() + index);
                        g_ownedModels.erase(g_ownedModels.begin() + index);
                    }
                    if (g_selectedNode == index) g_selectedNode = -1;
                    else if (g_selectedNode > index) --g_selectedNode;
                    if (g_selectedNode >= static_cast<int>(g_nodes.size())) g_selectedNode = -1;
                    if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
                    g_placeResult = 1;
                } else {
                    g_placeResult = 0;
                }
            } else if (request.action == 10) {
                // Reparent: hang node `a` from node `b`, or from nothing when b is
                // negative. A cycle is refused here rather than drawn: walking up
                // from the new parent must never reach the node itself.
                const int child = static_cast<int>(request.a);
                const int parent = static_cast<int>(request.b);
                bool ok = child >= 0 && static_cast<size_t>(child) < g_nodes.size();
                if (ok && parent >= 0) {
                    if (static_cast<size_t>(parent) >= g_nodes.size() || parent == child) {
                        ok = false;
                    } else {
                        for (int walk = parent, guard = 0; walk >= 0 && guard < 4096; walk = g_nodes[static_cast<size_t>(walk)].parent, ++guard) {
                            if (walk == child) { ok = false; break; }
                        }
                    }
                }
                if (ok) {
                    SceneNode& node = g_nodes[static_cast<size_t>(child)];
                    // What the piece looks like in the world right now, read from
                    // its matrix before the parent changes.
                    const nawah::Vec3 worldPos(node.matrix.m[12], node.matrix.m[13], node.matrix.m[14]);
                    const float worldScale = std::sqrt(node.matrix.m[0] * node.matrix.m[0] +
                                                       node.matrix.m[1] * node.matrix.m[1] +
                                                       node.matrix.m[2] * node.matrix.m[2]);
                    const float worldYaw = std::atan2(-node.matrix.m[2], node.matrix.m[0]);
                    // Where the new parent stands, or the world itself at the root.
                    nawah::Vec3 parentPos(0.0f, 0.0f, 0.0f);
                    float parentYaw = 0.0f;
                    float parentScale = 1.0f;
                    if (parent >= 0 && static_cast<size_t>(parent) < g_nodes.size()) {
                        const SceneNode& up = g_nodes[static_cast<size_t>(parent)];
                        parentPos = nawah::Vec3(up.matrix.m[12], up.matrix.m[13], up.matrix.m[14]);
                        parentScale = std::sqrt(up.matrix.m[0] * up.matrix.m[0] +
                                                up.matrix.m[1] * up.matrix.m[1] +
                                                up.matrix.m[2] * up.matrix.m[2]);
                        parentYaw = std::atan2(-up.matrix.m[2], up.matrix.m[0]);
                    }
                    if (parentScale < 1.0e-6f) parentScale = 1.0f;
                    node.parent = parent;
                    if (request.c != 0.0) {
                        // Keep-world: solve the local numbers that put the piece
                        // back exactly where it already stood.
                        const nawah::Vec3 offset = worldPos - parentPos;
                        const float c = std::cos(parentYaw);
                        const float s = std::sin(parentYaw);
                        // The inverse of the parent's own yaw, then its scale.
                        node.placement.position.x = (c * offset.x - s * offset.z) / parentScale;
                        node.placement.position.y = offset.y / parentScale;
                        node.placement.position.z = (s * offset.x + c * offset.z) / parentScale;
                        node.placement.scale = worldScale / parentScale;
                        float yaw = (worldYaw - parentYaw) * 180.0f / 3.14159265358979323846f;
                        while (yaw < 0.0f) yaw += 360.0f;
                        while (yaw >= 360.0f) yaw -= 360.0f;
                        node.placement.rotationYDegrees = yaw;
                    }
                    // The piece and everything hanging from it: a child of the
                    // piece is drawn through its parent's matrix, so both have to
                    // be rebuilt or the child is drawn where it used to be.
                    for (size_t i = 0; i < g_nodes.size(); ++i) RebuildNodeMatrix(g_nodes[i]);
                    g_placeResult = 1;
                } else {
                    g_placeError = "that would make a node its own ancestor";
                    g_placeResult = 0;
                }
            } else if (request.action == 9) {
                // F: frame the selected piece. The camera keeps its direction and
                // backs off to where the piece fills a comfortable part of the
                // view, which is the same rule for a lamp post and a building.
                if (g_selectedNode >= 0 && static_cast<size_t>(g_selectedNode) < g_nodes.size() &&
                    g_scene != nullptr) {
                    nawah::Vec3 low;
                    nawah::Vec3 high;
                    if (NodeWorldBox(g_nodes[static_cast<size_t>(g_selectedNode)], &low, &high)) {
                        const nawah::Vec3 centre = (low + high) * 0.5f;
                        const float size = std::max(std::max(high.x - low.x, high.z - low.z), high.y - low.y);
                        const float distance = std::max(size * 2.2f, 3.0f);
                        nawah::Vec3 back = g_cameraForward;
                        if (nawah::Length(back) < 1.0e-4f) back = nawah::Vec3(0.0f, 0.0f, 1.0f);
                        const nawah::Vec3 eye(centre.x - back.x * distance,
                                              centre.y + distance * 0.55f,
                                              centre.z - back.z * distance);
                        g_walkCamera = true;
                        g_walkPosition = eye;
                        g_scene->GetCamera().SetPosition(eye);
                        g_scene->GetCamera().LookAt(centre);
                        g_placeResult = 1;
                    } else {
                        g_placeResult = 0;
                    }
                } else {
                    g_placeResult = 0;
                }
            }
            g_appliedSerial = g_requestSerial;
            return g_placeResult == 1;
        };
        if (!g_placeQueue.Empty()) {
            nawah::ApplyAll(g_placeQueue, applyRequest);
        } else if (g_haveRequest) {
            g_haveRequest = false;
            PlacementRequest single = g_request;
            g_request = PlacementRequest();
            applyRequest(single);
        }
        if (!g_transformQueue.empty()) {
            for (const TransformRequest& move : g_transformQueue) {
                if (move.index < 0 || static_cast<size_t>(move.index) >= g_nodes.size()) continue;
                SceneNode& node = g_nodes[static_cast<size_t>(move.index)];
                node.placement.position.x = static_cast<float>(move.x);
                node.placement.position.y = static_cast<float>(move.y);
                node.placement.position.z = static_cast<float>(move.z);
                node.placement.rotationYDegrees = static_cast<float>(move.turn);
                node.placement.scale = static_cast<float>(move.scale > 0.0 ? move.scale : node.placement.scale);
                RebuildNodeMatrix(node);
            }
            g_transformQueue.clear();
            g_placeResult = 1;
            g_appliedSerial = g_requestSerial;
        }

        // An inactive piece is not drawn. The list is rebuilt only when a piece
        // is inactive, so an all-active scene pays nothing for the feature.
        //
        // This one filter is also the answer to "does a hidden piece still cast
        // a shadow or darken the ground?": no, because DrawModels hands this same
        // filtered list to RenderShadowMap and BuildAmbientOcclusion. That is a
        // structural guarantee, not a reading of a screenshot.
        //
        // The screenshot test was tried and is inconclusive on purpose: hiding
        // the lamp changed 319 pixels, all inside the post's own silhouette, and
        // left the ground where its shadow would fall flat (mean 191.44 before
        // and after). A shadow that leaves and a shadow that was never visible
        // there look exactly the same, so the picture cannot settle it and is
        // not asked to.
        if (g_anyInactive) {
            std::vector<nawah::Model*> shown;
            shown.reserve(models.size());
            for (size_t i = 0; i < models.size(); ++i) {
                if (i < g_nodes.size() && (!g_nodes[i].placement.active || !g_nodes[i].placement.visible)) continue;
                shown.push_back(models[i]);
            }
            renderer.DrawModels(shown, scene.GetCamera(), scene.GetLight(), scene.GetSky(), g_boundsMin, g_boundsMax);
        } else {
            renderer.DrawModels(models, scene.GetCamera(), scene.GetLight(), scene.GetSky(), g_boundsMin, g_boundsMax);
        }
        renderer.EndFrame();
        g_lastFrameStats = renderer.GetStats();
#if defined(__EMSCRIPTEN__)
        // Push the numbers out to the page instead of waiting to be asked.
        // Reading them from JavaScript asks the module a question while Asyncify
        // has it suspended between frames, and WebKit answers with nothing: a HUD
        // full of dashes over a scene that is drawing perfectly well. This call
        // goes out of the module, so there is nothing to suspend.
        {
            static double pushed[12];
            if (FillStats(pushed) > 0) {
                const int namePointer = g_scene != nullptr
                    ? static_cast<int>(reinterpret_cast<std::intptr_t>(g_scene->Name().c_str())) : 0;
                EM_ASM({
                    if (typeof window.nawahStats === 'function') {
                        window.nawahStats({
                            fps: $0, loadMs: $1, triangles: $2, draws: $3,
                            vertices: $4, textures: $5,
                            camera: [$6, $7, $8], sun: [$9, $10, $11],
                            scene: $12 ? UTF8ToString($12) : ''
                        });
                    }
                }, pushed[0], pushed[1], pushed[2], pushed[3], pushed[4], pushed[5],
                   pushed[6], pushed[7], pushed[8], pushed[9], pushed[10], pushed[11],
                   namePointer);
            }
        }
#endif
#if defined(__EMSCRIPTEN__)
        if (g_captureRequested && g_captureBuffer != nullptr) {
            g_captureRequested = false;
            glReadPixels(0, 0, g_captureWidth, g_captureHeight, GL_RGBA, GL_UNSIGNED_BYTE, g_captureBuffer);
            g_captureReady = true;
        }
#endif
        platform.SwapBuffers();

        ++fpsFrames;
        fpsBusySeconds += std::chrono::duration<double>(
            std::chrono::steady_clock::now() - frameStart).count();
        const double fpsElapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - fpsWindowStart).count();
        if (fpsElapsed >= 0.5) {
            g_framesPerSecond = (fpsBusySeconds > 1e-6)
                ? static_cast<double>(fpsFrames) / fpsBusySeconds
                : 0.0;
            const nawah::Renderer::Stats& frameStats = renderer.GetStats();
            std::fprintf(stderr,
                         "nawah: %.1f fps, %d triangles, %d draws (%d decimated, %d culled by distance)\n"
                         "nawah: passes: main %d draws / %d tris, shadow %d draws / %d tris (%d culled by the shadow sphere), sky %d, ao %d\n",
                         g_framesPerSecond, frameStats.triangles, frameStats.drawCalls,
                         frameStats.distantDraws, frameStats.culledDraws,
                         frameStats.mainDraws, frameStats.mainTriangles, frameStats.shadowDraws,
                         frameStats.shadowTriangles, frameStats.shadowCulled,
                         frameStats.skyDraws, frameStats.aoPasses);
            if (g_walker.enabled && std::getenv("NAWAH_WALK_DEBUG") != nullptr && g_walker.steps < 2) {
                for (const SceneNode& node : g_nodes) {
                    nawah::Vec3 low, high;
                    if (!NodeWorldBox(node, &low, &high)) continue;
                    std::fprintf(stderr, "nawah: node '%s' box %.2f %.2f %.2f .. %.2f %.2f %.2f mode %s\n",
                                 node.name.c_str(), static_cast<double>(low.x), static_cast<double>(low.y),
                                 static_cast<double>(low.z), static_cast<double>(high.x),
                                 static_cast<double>(high.y), static_cast<double>(high.z),
                                 node.placement.mode.c_str());
                }
            }
            if (g_walker.enabled) {
                std::fprintf(stderr, "nawah: walker at %.2f %.2f %.2f (%s), %d fixed step(s)\n",
                             static_cast<double>(g_walker.feet.x), static_cast<double>(g_walker.feet.y),
                             static_cast<double>(g_walker.feet.z),
                             g_walker.grounded ? "grounded" : "in the air", g_walker.steps);
            }
            fpsFrames = 0;
            fpsBusySeconds = 0.0;
            fpsWindowStart = std::chrono::steady_clock::now();
        }
    }

    g_ready = false;
    script.Shutdown();
    ownedModels.clear();
    renderer.Shutdown();
    platform.Shutdown();
    // 2, not 1: the engine ran, the picture is there, and files it needed were
    // missing. A caller can tell that apart from a failure to start.
    return g_missing.empty() ? 0 : 2;
}

#if !defined(__ANDROID__)
// Desktop entry point. On a machine with no window it renders offscreen; on the
// web the same loop is started by the page.
int main(int argc, char** argv) {
    // A scene named on the command line is the scene that opens. It used to be
    // ignored: `nawah_native scenes/street-life.nawah` rendered the default
    // scene and printed its draw and triangle counts, which reads as a
    // measurement of the file on the line and is not one.
    if (argc > 1 && argv[1] != nullptr && argv[1][0] != '\0') {
        g_sceneOverride = argv[1];
    }
    nawah::Platform* platform = nawah::CreatePlatform();
    const int result = RunEngine(*platform);
    delete platform;
    return result;
}
#endif

// The engine's front door. The page calls these, and so does the phone: they
// are plain C functions over the engine's own state, not a web surface. Only
// the keep-alive attribute is a browser thing, so it is defined away elsewhere
// rather than the whole block being compiled out.
#if !defined(__EMSCRIPTEN__)
#define EMSCRIPTEN_KEEPALIVE
#endif

// The page and the platform layer read the engine's state through these. They
// return plain numbers and C strings so a caller needs no bindings.
extern "C" {

EMSCRIPTEN_KEEPALIVE int NawahReady() { return g_ready ? 1 : 0; }

// ---- placing, for the page -------------------------------------------------
// None of these touch the scene. They record a request, or read a value, so a
// click handler never mutates the node vectors in the middle of a frame.

EMSCRIPTEN_KEEPALIVE const char* NawahPlaceError() { return g_placeError.c_str(); }

// Called by a page that is building rather than watching: the camera stops
// following the scene's path and answers to the pointer and the keys again.
EMSCRIPTEN_KEEPALIVE void NawahFreeCamera() { g_freeCamera = true; }

// One step of a walk, of a length the caller chooses. The keys move the camera
// by wall time, which on a machine that renders a frame a second means a metre
// and a half per frame; a caller that films a walk asks for small steps and gets
// a distance it chose. The camera keeps its height and moves along the way it is
// looking, so the picture stays level.
// Where the camera actually is, so a test can read the move instead of trusting
// the picture. Three doubles, in metres.
EMSCRIPTEN_KEEPALIVE double* NawahCameraPointBuffer() {
    static double buffer[3] = {0.0, 0.0, 0.0};
    return buffer;
}

EMSCRIPTEN_KEEPALIVE int NawahCameraPosition() {
    double* out = NawahCameraPointBuffer();
    if (g_scene == nullptr) return 0;
    const nawah::Vec3 position = g_scene->GetCamera().Position();
    out[0] = static_cast<double>(position.x);
    out[1] = static_cast<double>(position.y);
    out[2] = static_cast<double>(position.z);
    return 1;
}

// The view's angles, in degrees, so a test can say what a drag did to the camera.
EMSCRIPTEN_KEEPALIVE double* NawahCameraAngleBuffer() {
    static double buffer[2] = {0.0, 0.0};
    return buffer;
}

EMSCRIPTEN_KEEPALIVE int NawahCameraAngles() {
    double* out = NawahCameraAngleBuffer();
    if (g_scene == nullptr) return 0;
    const nawah::Camera& camera = g_scene->GetCamera();
    out[0] = static_cast<double>(camera.Yaw() * 57.29577951308232f);
    out[1] = static_cast<double>(camera.Pitch() * 57.29577951308232f);
    return 1;
}

EMSCRIPTEN_KEEPALIVE void NawahSetPitchLimits(double minDegrees, double maxDegrees) {
    if (g_scene == nullptr) return;
    g_scene->GetCamera().SetPitchLimits(static_cast<float>(minDegrees * 0.017453292519943295),
                                        static_cast<float>(maxDegrees * 0.017453292519943295));
}

// What is under a point, without selecting it. NawahPickAt selects as a side
// effect, which is right for a tap and wrong for a touch-down that only has to
// decide whether this finger is on the piece or on the ground.
EMSCRIPTEN_KEEPALIVE int NawahPickTest(double ndcX, double ndcY) {
    const float tanHalf = std::tan(g_cameraFovY * 0.5f);
    const nawah::Vec3 dir = nawah::Normalize(g_cameraForward
        + g_cameraRight * static_cast<float>(ndcX * tanHalf * g_cameraAspect)
        + g_cameraUp * static_cast<float>(ndcY * tanHalf));
    const float origin[3] = {g_cameraPosition.x, g_cameraPosition.y, g_cameraPosition.z};
    const float ray[3] = {dir.x, dir.y, dir.z};
    int best = -1;
    float bestT = 1.0e30f;
    for (size_t i = 0; i < g_nodes.size(); ++i) {
        // A piece that is switched off or hidden is not on the screen, so the
        // pointer must not land on it: you cannot aim at what is not drawn. It
        // stays selectable from the tree, which is where you find it again.
        if (!g_nodes[i].placement.active || !g_nodes[i].placement.visible) continue;
        nawah::Vec3 low, high;
        if (!NodeWorldBox(g_nodes[i], &low, &high)) continue;
        const float lo[3] = {low.x, low.y, low.z};
        const float hi[3] = {high.x, high.y, high.z};
        float near = 0.0f;
        float far = 1.0e30f;
        bool hit = true;
        for (int axis = 0; axis < 3 && hit; ++axis) {
            if (std::fabs(ray[axis]) < 1.0e-8f) {
                if (origin[axis] < lo[axis] || origin[axis] > hi[axis]) hit = false;
                continue;
            }
            const float inv = 1.0f / ray[axis];
            float t0 = (lo[axis] - origin[axis]) * inv;
            float t1 = (hi[axis] - origin[axis]) * inv;
            if (t0 > t1) { const float swap = t0; t0 = t1; t1 = swap; }
            if (t0 > near) near = t0;
            if (t1 < far) far = t1;
            if (near > far) hit = false;
        }
        if (!hit || far <= 0.0f) continue;
        const float distance = near > 0.0f ? near : 0.0f;
        if (distance < bestT) { bestT = distance; best = static_cast<int>(i); }
    }
    if (best < 0) return 0;
    if (best < g_sceneNodeCount) return 0;
    return best - g_sceneNodeCount + 1;
}

// A step of the person, not of a piece: forward along the view, right across it,
// on the ground plane. This is what the four arrow chips do when nothing is
// selected, and it is the only camera control the bar has.
EMSCRIPTEN_KEEPALIVE void NawahWalkMove(double forward, double right) {
    if (g_scene == nullptr) return;
    // In play, with the body shown, the camera rides at the person's eye and the
    // person is the one who moves. A chip that moved the camera here would be a
    // second owner of the same camera.
    if (g_walker.enabled && g_playerFollow) return;
    const nawah::Camera& camera = g_scene->GetCamera();
    if (!g_walkCamera) {
        g_walkCamera = true;
        g_walkPosition = camera.Position();
    }
    const nawah::Vec3 f = camera.Forward();
    const nawah::Vec3 r = camera.Right();
    g_walkPosition.x += f.x * static_cast<float>(forward) + r.x * static_cast<float>(right);
    g_walkPosition.z += f.z * static_cast<float>(forward) + r.z * static_cast<float>(right);
    // The frame loop puts the camera where the walk says it is; doing it here too
    // means a reader that asks in the same tick sees the move.
    g_scene->GetCamera().SetPosition(g_walkPosition);
    g_cameraPosition = g_walkPosition;
}

EMSCRIPTEN_KEEPALIVE void NawahWalkStep(double meters) {
    if (g_platform == nullptr || meters == 0.0) return;
    if (!g_walkCamera) {
        g_walkCamera = true;
        g_walkPosition = g_cameraPosition;
    }
    g_walkPosition.x += g_cameraForward.x * static_cast<float>(meters);
    g_walkPosition.z += g_cameraForward.z * static_cast<float>(meters);
}

// A click that arrives twice: the page asks again when a slow frame has not
// applied the request yet, and both asks used to land - two roads in the same
// spot. A request carries the click's own id, and an id already seen is a
// repeat of a click that was already taken, not a second click.
EMSCRIPTEN_KEEPALIVE int NawahPlaceInFront(const char* path);

static nawah::RequestIds g_requestIds;


EMSCRIPTEN_KEEPALIVE int NawahPlaceInFrontId(const char* path, int id) {
    if (!g_requestIds.FirstSight(id)) return 1;   // already taken: say yes, place nothing
    return NawahPlaceInFront(path);
}

EMSCRIPTEN_KEEPALIVE int NawahPlaceInFront(const char* path) {
    if (path == nullptr) { g_placeError = "no piece named"; return 0; }
    PlacementRequest request;
    request.action = 1;
    request.path = path;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

// 1-based index of the piece the buttons act on, 0 when nothing is selected.
// The selection as the page counts it: a piece index, not a node index. The
// engine keeps every node in one list, scene nodes first, so the raw index is the
// piece's index plus the scene's node count. The page has always been handed that
// raw index, which is why a tap on the third piece showed the fifth in the
// inspector and a drag moved a different piece from the one the ring marked.
EMSCRIPTEN_KEEPALIVE int NawahSelected() {
    if (g_selectedNode < g_sceneNodeCount) return 0;
    return g_selectedNode - g_sceneNodeCount + 1;
}

EMSCRIPTEN_KEEPALIVE int NawahNudge(double dx, double dz) {
    if (g_playing) return 0;
    PlacementRequest request;
    request.action = 2; request.a = dx; request.b = dz;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahTurn(double degrees) {
    if (g_playing) return 0;
    PlacementRequest request;
    request.action = 3; request.a = degrees;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

// Pick the piece under the pointer. The ray from the eye through the pointer is
// tested against every piece's box and the nearest hit wins, so a piece standing
// behind another can be picked: the far piece is under the pointer, the near one
// is not. Distance along the ray, never distance from the camera - those differ
// exactly when one piece stands in front of another.
EMSCRIPTEN_KEEPALIVE int NawahPickAt(double ndcX, double ndcY) {
    const float tanHalf = std::tan(g_cameraFovY * 0.5f);
    const nawah::Vec3 dir = nawah::Normalize(g_cameraForward
        + g_cameraRight * static_cast<float>(ndcX * tanHalf * g_cameraAspect)
        + g_cameraUp * static_cast<float>(ndcY * tanHalf));
    const float origin[3] = {g_cameraPosition.x, g_cameraPosition.y, g_cameraPosition.z};
    const float ray[3] = {dir.x, dir.y, dir.z};
    int best = -1;
    float bestT = 1.0e30f;
    for (size_t i = 0; i < g_nodes.size(); ++i) {
        // A piece that is switched off or hidden is not on the screen, so the
        // pointer must not land on it: you cannot aim at what is not drawn. It
        // stays selectable from the tree, which is where you find it again.
        if (!g_nodes[i].placement.active || !g_nodes[i].placement.visible) continue;
        nawah::Vec3 low, high;
        if (!NodeWorldBox(g_nodes[i], &low, &high)) continue;
        const float lo[3] = {low.x, low.y, low.z};
        const float hi[3] = {high.x, high.y, high.z};
        float near = 0.0f;
        float far = 1.0e30f;
        bool hit = true;
        for (int axis = 0; axis < 3 && hit; ++axis) {
            if (std::fabs(ray[axis]) < 1.0e-6f) {
                if (origin[axis] < lo[axis] || origin[axis] > hi[axis]) hit = false;
                continue;
            }
            float t1 = (lo[axis] - origin[axis]) / ray[axis];
            float t2 = (hi[axis] - origin[axis]) / ray[axis];
            if (t1 > t2) std::swap(t1, t2);
            near = std::max(near, t1);
            far = std::min(far, t2);
            if (near > far) hit = false;
        }
        // A box the ray starts inside is the piece you are standing in, and it
        // used to be skipped outright - the click then selected whatever stood
        // behind it, which is how a road came back from behind a building. A box
        // wholly behind the camera is still no hit.
        if (!hit || far <= 0.0f) continue;
        const float distance = near > 0.0f ? near : 0.0f;
        if (distance < bestT) { bestT = distance; best = static_cast<int>(i); }
    }
    // The street the scene file brought is not the user's piece, and a ray to the
    // ground lands on the floor node: it was selectable here while NawahPickTest
    // already refused it, so pressing the pavement returned 0 from the test and a
    // hit from the pick, and the drag that followed moved the floor out from
    // under the street. The same rule in both places, and it is the scene-node
    // one, not the active/visible one - those are separate and both hold.
    if (best < 0 || best < g_sceneNodeCount) return 0;
    g_selectedNode = best;
    return best + 1;
}

// Move the selected piece to where the pointer is, unsnapped: a drag should
// follow the hand, and the nudge buttons are there for exact steps.
EMSCRIPTEN_KEEPALIVE int NawahDragTo(double ndcX, double ndcY) {
    if (g_playing) return 0;
    PlacementRequest request;
    request.action = 4; request.a = ndcX; request.b = ndcY;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahSetSnap(int on) { g_snapDrag = on != 0; return g_snapDrag ? 1 : 0; }

// ---- what a project saves --------------------------------------------------
// The page keeps the list; the engine says what is in it. Only the pieces the
// page placed are listed: the street the scene file brings is not the user's.

EMSCRIPTEN_KEEPALIVE int NawahPieceCount() {
    const int count = static_cast<int>(g_nodes.size()) - g_sceneNodeCount;
    return count > 0 ? count : 0;
}
static const SceneNode* PieceAt(int index) {
    const int real = g_sceneNodeCount + index;
    if (index < 0 || real < 0 || static_cast<size_t>(real) >= g_nodes.size()) return nullptr;
    return &g_nodes[static_cast<size_t>(real)];
}
EMSCRIPTEN_KEEPALIVE const char* NawahPiecePath(int index) {
    const SceneNode* node = PieceAt(index);
    return node != nullptr ? node->placement.path.c_str() : "";
}
EMSCRIPTEN_KEEPALIVE const char* NawahPieceMode(int index) {
    const SceneNode* node = PieceAt(index);
    return node != nullptr ? node->placement.mode.c_str() : "";
}
EMSCRIPTEN_KEEPALIVE double NawahPieceX(int index) { const SceneNode* n = PieceAt(index); return n ? n->placement.position.x : 0.0; }
EMSCRIPTEN_KEEPALIVE double NawahPieceZ(int index) { const SceneNode* n = PieceAt(index); return n ? n->placement.position.z : 0.0; }
// Where the piece's lowest point actually sits, which is the number that says
// whether it is standing on the ground or buried in it.
EMSCRIPTEN_KEEPALIVE double NawahPieceLowY(int index) {
    if (index < 0 || index >= NawahPieceCount()) return 0.0;
    const SceneNode& node = g_nodes[static_cast<size_t>(g_sceneNodeCount + index)];
    nawah::Vec3 low, high;
    if (!NodeWorldBox(node, &low, &high)) return 0.0;
    return static_cast<double>(low.y);
}
EMSCRIPTEN_KEEPALIVE double NawahPieceTurn(int index) { const SceneNode* n = PieceAt(index); return n ? n->placement.rotationYDegrees : 0.0; }
EMSCRIPTEN_KEEPALIVE double NawahPieceScale(int index) { const SceneNode* n = PieceAt(index); return n ? n->placement.scale : 1.0; }

// Put a piece back exactly where the project left it: no cursor, no selection,
// no fitting and no building line. A saved piece is a fact, not a new click.
EMSCRIPTEN_KEEPALIVE int NawahPlaceAt(const char* path, double x, double z, double turn,
                                      double scale, const char* mode) {
    if (path == nullptr || path[0] == '\0') return 0;
    PlacementRequest request;
    request.action = 5;
    request.path = path;
    request.mode = (mode != nullptr) ? mode : "";
    request.a = x;
    request.b = z;
    request.c = turn;
    // Zero means fit it to the street: the catalogue is authored at whatever
    // size its maker used - a farm house 25 m across - and a caller that only
    // knows where the piece goes should not have to work that out first.
    request.d = scale;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

// A placement that carries a height. A piece has its own Y now: a crate that
// fell and came to rest is saved where it landed, and this is how it goes back
// there. The plain NawahPlaceAt is this with a height of zero.
EMSCRIPTEN_KEEPALIVE int NawahPlaceAtHeight(const char* path, double x, double y, double z,
                                            double turn, double scale, const char* mode) {
    if (path == nullptr || path[0] == '\0') return 0;
    // A piece placed as physical is a piece that should fall, so the collision
    // world comes up with it.
    if (mode != nullptr) EnsurePhysicsForMode(std::string(mode));
    PlacementRequest request;
    request.action = 5;
    request.path = path;
    request.mode = (mode != nullptr) ? mode : "";
    request.a = x;
    request.f = y;
    request.b = z;
    request.c = turn;
    request.d = scale;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

// The same placement, carrying an id so the caller can wait for this piece and
// not for "something happened".
EMSCRIPTEN_KEEPALIVE int NawahPlaceAtId(const char* path, double x, double z, double turn,
                                        double scale, const char* mode, int id) {
    if (path == nullptr || path[0] == '\0') return 0;
    PlacementRequest request;
    request.action = 5;
    request.path = path;
    request.mode = (mode != nullptr) ? mode : "";
    request.a = x;
    request.b = z;
    request.c = turn;
    request.d = scale;
    request.gen = g_streetGen;
    request.id = id;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahAppliedId(int id) { return WasApplied(id) ? 1 : 0; }

// ---- the pieces a bar can offer -------------------------------------------
// The list itself lives in engine/place/PieceCatalogue.cpp: one list, in the
// engine, so the page and the phone cannot drift apart. A path is relative to
// the app root; the store house is served next to the web build, so the phone
// provides that file itself.
EMSCRIPTEN_KEEPALIVE int NawahPieceKindCount() { return nawah::PieceKindCount(); }

EMSCRIPTEN_KEEPALIVE const char* NawahPieceKindLabel(int index) {
    return nawah::PieceKindAt(index).label;
}

EMSCRIPTEN_KEEPALIVE const char* NawahPieceKindPath(int index) {
    return nawah::PieceKindAt(index).path;
}

// Place a piece from the bar by its number, at a spot the caller chose. It
// queues exactly the request a click queues, so there is one way in.
EMSCRIPTEN_KEEPALIVE int NawahPlaceKind(int kind, double x, double z, double yawDegrees,
                                        double scale) {
    if (kind < 0 || kind >= NawahPieceKindCount()) return 0;
    return NawahPlaceAt(nawah::PieceKindAt(kind).path, x, z, yawDegrees, scale, "solid");
}

// Empty the pieces the page placed, leaving the scene file's own street alone.
EMSCRIPTEN_KEEPALIVE void NawahClearPieces() {
    // A new street: whatever was queued for the old one is stale from here on,
    // and the ids that were applied no longer mean anything.
    ++g_streetGen;
    for (int i = 0; i < kAppliedIds; ++i) g_appliedIds[i] = 0;
    g_appliedNext = 0;
    if (g_sceneNodeCount <= 0 || static_cast<size_t>(g_sceneNodeCount) >= g_nodes.size()) return;
    g_nodes.resize(static_cast<size_t>(g_sceneNodeCount));
    g_models.resize(g_nodes.size());
    g_selectedNode = -1;
    g_cursorSet = false;
    g_placeCursor = nawah::Vec3(0.0f, 0.0f, 0.0f);
    if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
}
EMSCRIPTEN_KEEPALIVE int NawahSnap() { return g_snapDrag ? 1 : 0; }

// ---- the editor's own calls -----------------------------------------------
// The panels need four things the bar never did: pick a piece by its place in
// the list, write a transform, remove one, and frame one. All four are requests
// applied by the frame loop, like every other change, so the node vector is
// never grown or shrunk inside a UI callback.

// Select piece `index` (0-based, as the list reads it). Returns index+1, or 0
// when there is no such piece, which is the same shape NawahSelected uses.
EMSCRIPTEN_KEEPALIVE int NawahSelectIndex(int index) {
    if (index < 0 || index >= NawahPieceCount()) { g_selectedNode = -1; return 0; }
    g_selectedNode = g_sceneNodeCount + index;
    return index + 1;
}

// Put piece `index` at exactly (x, z), turned and scaled. scale <= 0 keeps the
// piece's own scale, so a caller that only moves something cannot reset it.
EMSCRIPTEN_KEEPALIVE int NawahSetPieceTransform(int index, double x, double z, double turn,
                                                double scale) {
    if (g_playing) return 0;
    if (index < 0 || index >= NawahPieceCount()) return 0;
    const int real = g_sceneNodeCount + index;
    // The four-argument form moves a piece on the ground; it does not drop it,
    // so the height it already has is carried through untouched.
    g_transformQueue.push_back(TransformRequest{real, x,
        static_cast<double>(g_nodes[static_cast<size_t>(real)].placement.position.y), z, turn, scale,
        g_nodes[static_cast<size_t>(real)].name});
    ++g_requestSerial;
    g_haveRequest = true;
    ++g_requestSerial;
    return 1;
}

// A piece's height, and a way to set it without touching the rest of the
// transform. The inspector's Y field is this pair.
EMSCRIPTEN_KEEPALIVE double NawahPieceY(int index) {
    if (index < 0 || index >= NawahPieceCount()) return 0.0;
    const SceneNode& node = g_nodes[static_cast<size_t>(g_sceneNodeCount + index)];
    return static_cast<double>(node.placement.position.y);
}

EMSCRIPTEN_KEEPALIVE int NawahSetPieceY(int index, double y) {
    if (index < 0 || index >= NawahPieceCount()) {
        g_nodeError = "missing";
        return 0;
    }
    const int real = g_sceneNodeCount + index;
    PlacementRequest request;
    request.action = 7;
    request.a = static_cast<double>(real);
    request.b = static_cast<double>(g_nodes[static_cast<size_t>(real)].placement.position.x);
    request.c = static_cast<double>(g_nodes[static_cast<size_t>(real)].placement.position.z);
    request.d = static_cast<double>(g_nodes[static_cast<size_t>(real)].placement.rotationYDegrees);
    request.e = static_cast<double>(g_nodes[static_cast<size_t>(real)].placement.scale);
    request.f = y;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

// The whole transform including the height: index, x, y, z, turn, scale.
EMSCRIPTEN_KEEPALIVE int NawahSetPieceTransformAt(int index, double x, double y, double z, double turn,
                                                  double scale) {
    if (g_playing) return 0;
    if (index < 0 || index >= NawahPieceCount()) return 0;
    const int real = g_sceneNodeCount + index;
    g_transformQueue.push_back(TransformRequest{real, x, y, z, turn, scale,
                                                g_nodes[static_cast<size_t>(real)].name});
    ++g_requestSerial;
    return 1;
}

// Delete piece `index`. Only the pieces the page placed can go: the scene file's
// own street is not the editor's to delete.
EMSCRIPTEN_KEEPALIVE int NawahRemovePiece(int index) {
    if (g_playing) return 0;
    if (index < 0 || index >= NawahPieceCount()) return 0;
    // A piece that something hangs from takes what hangs from it. The other
    // choices were to leave the children floating where they stood - which
    // silently changes a building into a pile of pieces - or to refuse the
    // delete, which is a piece nobody can remove once something is hung on it.
    // A subtree is what "delete this" means in every editor a person has used,
    // so it is what it means here, and the count comes back so the bar can say
    // how many went rather than how many were asked for.
    const int root = g_sceneNodeCount + index;
    std::vector<int> doomed;
    doomed.push_back(root);
    for (size_t i = 0; i < doomed.size(); ++i) {
        for (size_t node = 0; node < g_nodes.size(); ++node) {
            if (g_nodes[node].parent != doomed[i]) continue;
            if (static_cast<int>(node) < g_sceneNodeCount) continue;
            bool seen = false;
            for (int existing : doomed) if (existing == static_cast<int>(node)) { seen = true; break; }
            if (!seen) doomed.push_back(static_cast<int>(node));
        }
    }
    // Highest index first: the engine removes by index, and removing a low one
    // shifts every index above it.
    std::sort(doomed.begin(), doomed.end(), [](int a, int b) { return a > b; });
    for (int node : doomed) {
        PlacementRequest request;
        request.action = 8;
        request.a = static_cast<double>(node);
        request.gen = g_streetGen;
        g_placeQueue.Push(request);
        ++g_requestSerial;
    }
    return static_cast<int>(doomed.size());
}

// F: frame the selection.
// Hang piece `index` from piece `parentIndex`, or from the scene root when
// parentIndex is negative. Refused when it would make a cycle; NawahPlaceResult
// says so and NawahPlaceError says why.
// The mode of a placed piece, by index. The name-keyed call above only finds a
// node whose name is exactly the path it was given, which stops being true as
// soon as two instances of the same model are on the ground - and a piece added
// from the shop is placed by path, never by name. A piece is addressed by its
// index everywhere else, so it is addressed by its index here too.
// Why the last refused call was refused, as a short code the interface turns
// into a sentence. A 0 on its own only says "no", which the editor used to read
// as "the piece is gone" even when the real reason was that the scene was
// playing - a message that tells someone their work vanished when it did not.
EMSCRIPTEN_KEEPALIVE const char* NawahNodeError(void) {
    return g_nodeError.c_str();
}

// Every piece setter refuses for the same few reasons. One place decides, and
// says which reason it was.
static bool RefusedPieceEdit(int index, int* real) {
    if (g_playing) {
        g_nodeError = "playing";
        return true;
    }
    if (index < 0 || index >= NawahPieceCount()) {
        g_nodeError = "missing";
        return true;
    }
    const int at = g_sceneNodeCount + index;
    if (at < 0 || at >= static_cast<int>(g_nodes.size())) {
        g_nodeError = "missing";
        return true;
    }
    *real = at;
    return false;
}

EMSCRIPTEN_KEEPALIVE int NawahSetPieceMode(int index, const char* mode) {
    int real = 0;
    if (RefusedPieceEdit(index, &real)) return 0;
    const std::string wanted = (mode != nullptr) ? std::string(mode) : std::string();
    if (!IsModeWord(wanted)) {
        std::fprintf(stderr, "engine: setPieceMode: '%s' is not solid, ghost or physical\n", wanted.c_str());
        g_nodeError = "bad-mode";
        return 0;
    }
    EnsurePhysicsForMode(wanted);
    SceneNode& node = g_nodes[static_cast<size_t>(real)];
    node.placement.mode = wanted;
    ApplyNodeLook(node);
    if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
    std::fprintf(stderr, "engine: piece %d is now %s\n", index, wanted.c_str());
    ++g_requestSerial;  // the mode is part of the picture; see NawahSetPieceColour
    g_nodeError.clear();
    return 1;
}

// Whether a piece is there at all: the inspector's Active box. An inactive
// piece keeps its place, its transform and its layer; it is simply not drawn
// and not simulated.
EMSCRIPTEN_KEEPALIVE int NawahPieceActive(int index) {
    const SceneNode* node = PieceAt(index);
    return (node != nullptr && node->placement.active) ? 1 : 0;
}
EMSCRIPTEN_KEEPALIVE int NawahSetPieceActive(int index, int on) {
    int real = 0;
    if (RefusedPieceEdit(index, &real)) return 0;
    SceneNode& node = g_nodes[static_cast<size_t>(real)];
    node.placement.active = (on != 0);
    if (!node.placement.active || !node.placement.visible) g_anyInactive = true;
    else {
        g_anyInactive = false;
        for (const SceneNode& other : g_nodes) if (!other.placement.active || !other.placement.visible) { g_anyInactive = true; break; }
    }
    ApplyNodeLook(node);
    if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
    // The collision world follows these flags once per frame from
    // SyncPhysicsComponents in the loop, so a toggle needs no call of its own: a
    // switched-off piece loses its body on the next frame and gets it back when
    // it is switched on again. (It used to look like it leaked one; the leak was
    // a freed slot never being reused, fixed in PhysicsWorld::StoreBody.)
    std::fprintf(stderr, "engine: piece %d is now %s\n", index, node.placement.active ? "active" : "inactive");
    ++g_requestSerial;  // active or not decides whether it is drawn at all
    g_nodeError.clear();
    return 1;
}

// Hidden: not drawn, still there. The piece keeps colliding, falling and
// blocking, which is the difference between hiding a lamp to see past it and
// turning it off.
EMSCRIPTEN_KEEPALIVE int NawahPieceVisible(int index) {
    const SceneNode* node = PieceAt(index);
    return (node != nullptr && node->placement.visible) ? 1 : 0;
}
EMSCRIPTEN_KEEPALIVE int NawahSetPieceVisible(int index, int on) {
    int real = 0;
    if (RefusedPieceEdit(index, &real)) return 0;
    SceneNode& node = g_nodes[static_cast<size_t>(real)];
    node.placement.visible = (on != 0);
    g_anyInactive = false;
    for (const SceneNode& other : g_nodes) {
        if (!other.placement.active || !other.placement.visible) { g_anyInactive = true; break; }
    }
    std::fprintf(stderr, "engine: piece %d is now %s\n", index, node.placement.visible ? "shown" : "hidden");
    ++g_requestSerial;  // showing and hiding changes the frame, not just the file
    g_nodeError.clear();
    return 1;
}

// A colour override on top of the .glb's own material: "#rrggbb", or "" to go
// back to the material as authored. Anything else is refused, not guessed at.
static bool IsColourWord(const std::string& text) {
    if (text.empty()) return true;
    if (text.size() != 7 || text[0] != '#') return false;
    for (size_t i = 1; i < text.size(); ++i) {
        const char c = text[i];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) return false;
    }
    return true;
}
EMSCRIPTEN_KEEPALIVE const char* NawahPieceColour(int index) {
    const SceneNode* node = PieceAt(index);
    return node != nullptr ? node->placement.colour.c_str() : "";
}
EMSCRIPTEN_KEEPALIVE int NawahSetPieceColour(int index, const char* colour) {
    int real = 0;
    if (RefusedPieceEdit(index, &real)) return 0;
    const std::string wanted = (colour != nullptr) ? std::string(colour) : std::string();
    if (!IsColourWord(wanted)) {
        std::fprintf(stderr, "engine: setPieceColour: '%s' is not #rrggbb\n", wanted.c_str());
        g_nodeError = "bad-colour";
        return 0;
    }
    SceneNode& node = g_nodes[static_cast<size_t>(real)];
    node.placement.colour = wanted;
    ApplyNodeLook(node);
    if (g_renderer != nullptr) g_renderer->BumpGeometryGeneration();
    // A colour is part of the picture, and the frame-skip decision keys on
    // FrameKey, which carries positions, camera and the request serial but not
    // colour. Without this the loop decides the frame is unchanged and a colour
    // set while the engine is idle does not appear until something else moves.
    ++g_requestSerial;
    g_nodeError.clear();
    return 1;
}

// Which collision layer a piece is on. Stored, saved and reported; the physics
// filter that reads it is the layer system's own work.
EMSCRIPTEN_KEEPALIVE int NawahPieceLayer(int index) {
    const SceneNode* node = PieceAt(index);
    return node != nullptr ? node->placement.layer : 0;
}
EMSCRIPTEN_KEEPALIVE int NawahSetPieceLayer(int index, int layer) {
    int real = 0;
    if (RefusedPieceEdit(index, &real)) return 0;
    if (layer < 0 || layer > 31) {
        g_nodeError = "bad-layer";
        return 0;
    }
    g_nodes[static_cast<size_t>(real)].placement.layer = layer;
    ++g_requestSerial;  // a layer changes what collides and what draws
    g_nodeError.clear();
    return 1;
}

// Hang piece `index` under piece `parentIndex`. keepWorld says which of the two
// things a drop can mean: the piece stays where it stands and only its place in
// the tree changes (1), or it keeps its local numbers and therefore moves with
// the new parent (0). Staying put is the default, because a drop that teleports
// the piece is a drop that looks broken.
EMSCRIPTEN_KEEPALIVE int NawahSetPieceParentKeeping(int index, int parentIndex, int keepWorld) {
    if (g_playing) return 0;
    if (index < 0 || index >= NawahPieceCount()) return 0;
    int real = -1;
    if (parentIndex >= 0) {
        if (parentIndex >= NawahPieceCount()) return 0;
        real = g_sceneNodeCount + parentIndex;
    }
    PlacementRequest request;
    request.action = 10;
    request.a = static_cast<double>(g_sceneNodeCount + index);
    request.b = static_cast<double>(real);
    request.c = keepWorld != 0 ? 1.0 : 0.0;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahSetPieceParent(int index, int parentIndex) {
    return NawahSetPieceParentKeeping(index, parentIndex, 1);
}

// Which piece `index` hangs from, or -1 for the root. The scene file's own nodes
// are not pieces, so a parent outside the placed list reads as the root.
EMSCRIPTEN_KEEPALIVE int NawahPieceParent(int index) {
    const SceneNode* node = PieceAt(index);
    if (node == nullptr || node->parent < 0) return -1;
    const int piece = node->parent - g_sceneNodeCount;
    return piece >= 0 ? piece : -1;
}

EMSCRIPTEN_KEEPALIVE int NawahFocusSelected() {
    if (g_selectedNode < 0) return 0;
    PlacementRequest request;
    request.action = 9;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

// One frame while paused, for the Step button. Returns 0 when the engine is not
// paused, because stepping a running engine is not a step.
EMSCRIPTEN_KEEPALIVE int NawahStepOnce() {
    if (!g_paused) return 0;
    g_stepOnce = true;
    return 1;
}

// How many requests the frame loop has applied: the page waits for this to move
// before it reads the position back, so it never reports a stale answer.
EMSCRIPTEN_KEEPALIVE int NawahApplied() { return g_appliedSerial; }

// 1 if the last request landed, 0 if it did not. A caller waits for
// NawahApplied() to move, then asks this.
EMSCRIPTEN_KEEPALIVE int NawahPlaceResult() { return g_placeResult; }

EMSCRIPTEN_KEEPALIVE double NawahSelectedX() {
    if (g_selectedNode < 0 || static_cast<size_t>(g_selectedNode) >= g_nodes.size()) return 0.0;
    return g_nodes[static_cast<size_t>(g_selectedNode)].placement.position.x;
}
EMSCRIPTEN_KEEPALIVE double NawahSelectedZ() {
    if (g_selectedNode < 0 || static_cast<size_t>(g_selectedNode) >= g_nodes.size()) return 0.0;
    return g_nodes[static_cast<size_t>(g_selectedNode)].placement.position.z;
}
EMSCRIPTEN_KEEPALIVE double NawahSelectedTurn() {
    if (g_selectedNode < 0 || static_cast<size_t>(g_selectedNode) >= g_nodes.size()) return 0.0;
    return g_nodes[static_cast<size_t>(g_selectedNode)].placement.rotationYDegrees;
}
// The factor a catalogue model was fitted by, so the page can show it.
// Where the selected piece is on the screen, so a page can draw a marker on it:
// out = [ndcX, ndcY, radiusInNdc]. Returns 0 when nothing is selected, the
// piece has no box, or it is behind the camera.
// The three numbers live in one buffer the page reads by address, the same way
// it reads the stats: no allocation on the page side.
EMSCRIPTEN_KEEPALIVE double* NawahSelectedScreenBuffer() {
    static double buffer[3] = {0.0, 0.0, 0.0};
    return buffer;
}

// Where a screen point meets the ground. The gesture layer drags a piece by the
// difference between two of these, so the piece keeps the offset it was grabbed
// with instead of jumping to the finger. Returns 0 when the ray goes level or up
// and never reaches the ground.
EMSCRIPTEN_KEEPALIVE double* NawahGroundPointBuffer() {
    static double buffer[3] = {0.0, 0.0, 0.0};
    return buffer;
}

EMSCRIPTEN_KEEPALIVE int NawahGroundAt(double ndcX, double ndcY) {
    double* out = NawahGroundPointBuffer();
    if (g_scene == nullptr) return 0;
    nawah::Vec3 hit;
    if (!RayToGround(ndcX, ndcY, &hit)) return 0;
    out[0] = static_cast<double>(hit.x);
    out[1] = static_cast<double>(hit.y);
    out[2] = static_cast<double>(hit.z);
    return 1;
}

// Where a screen point meets the ground, read from the camera as it is now rather
// than from the copy the last frame left behind. Two zoom steps can arrive inside
// one frame, and a step computed from a stale pose lands the camera back where it
// already was: the pinch then zooms less the slower the page runs.
bool RayToGroundLive(double ndcX, double ndcY, nawah::Vec3* origin, nawah::Vec3* hit) {
    if (g_scene == nullptr) return false;
    const nawah::Camera& camera = g_scene->GetCamera();
    const nawah::Vec3 from = camera.Position();
    const nawah::Vec3 forward = camera.Forward();
    const nawah::Vec3 right = camera.Right();
    const nawah::Vec3 up = nawah::Normalize(nawah::Cross(right, forward));
    const float tanHalf = std::tan(camera.FovY() * 0.5f);
    const nawah::Vec3 dir = nawah::Normalize(forward
        + right * static_cast<float>(ndcX * tanHalf * g_cameraAspect)
        + up * static_cast<float>(ndcY * tanHalf));
    if (dir.y > -1.0e-4f) return false;
    const float t = -from.y / dir.y;
    if (t <= 0.0f) return false;
    *origin = from;
    *hit = from + dir * t;
    return true;
}

// Zoom about a point on the screen, which is the only zoom a hand expects: the
// ground point under that pixel is the anchor, and it has to stay on that pixel.
// The camera moves along the ray to the anchor by (1 - 1/factor) of the way, so
// the anchor stays on the same ray out of the camera, which is the same pixel.
// factor > 1 moves in, factor < 1 moves out. A camera that passed the anchor or
// went under the ground would lose the anchor and the world, so both are cut off.
EMSCRIPTEN_KEEPALIVE int NawahZoomAt(double ndcX, double ndcY, double factor) {
    if (g_scene == nullptr) return 0;
    if (!(factor > 0.05) || !(factor < 20.0)) return 0;
    nawah::Vec3 from;
    nawah::Vec3 anchor;
    if (!RayToGroundLive(ndcX, ndcY, &from, &anchor)) {
        // Above the horizon there is no ground point to hold on to, and a wheel
        // or a pinch over the sky still has to do something: dolly along the
        // view instead of refusing to move.
        const float step = 3.0f * (1.0f - 1.0f / static_cast<float>(factor));
        const nawah::Vec3 next = g_scene->GetCamera().Position() + g_scene->GetCamera().Forward() * step;
        if (!(next.y > 0.3f)) return 0;
        g_scene->GetCamera().SetPosition(next);
        g_walkPosition = next;
        g_cameraPosition = next;
        return 1;
    }
    // A ground point a kilometre away turns one notch of a wheel into a leap.
    // The anchor is pulled in to a reach the eye can judge, so a zoom at the
    // horizon is a step rather than a jump.
    const float reach = nawah::Length(anchor - from);
    if (reach > kGroundAnchorMetres) {
        anchor = from + (anchor - from) * (kGroundAnchorMetres / reach);
    }
    const nawah::Vec3 to = anchor - from;
    if (nawah::Length(to) < 1.0e-3f) return 0;
    float t = 1.0f - 1.0f / static_cast<float>(factor);
    if (t > 0.92f) t = 0.92f;               // never arrive at the anchor itself
    if (t < -8.0f) t = -8.0f;               // a bounded step out, not a launch
    // The editor's camera stands at eye level, so the floor is what limits a zoom
    // in, not the factor: it stops a hand's width above the ground and no lower.
    if (to.y < -1.0e-4f) {
        const float aboveGround = (0.35f - from.y) / to.y;  // the t that leaves 0.35 m
        if (aboveGround > -8.0f && t > aboveGround) t = aboveGround;
    }
    const nawah::Vec3 next = from + to * t;
    if (!(next.y > 0.3f)) return 0;
    g_scene->GetCamera().SetPosition(next);
    g_walkPosition = next;                  // keep the walking camera in step
    g_cameraPosition = next;
    return 1;
}

// Move the camera so the ground point under one pixel arrives under another. That
// is what a two-finger drag means: the world sticks to the fingers. Both ends have
// to meet the ground or there is nothing to hold on to, and the camera may not be
// pushed under the floor by it.
EMSCRIPTEN_KEEPALIVE int NawahPanNdc(double ndcX, double ndcY, double dxNdc, double dyNdc) {
    if (g_scene == nullptr) return 0;
    // The eye is read here, not from the ray: when a ray misses the ground it
    // leaves its origin untouched, and a pan over the sky then moved the camera
    // from the world origin instead of from where it stands.
    const nawah::Vec3 origin = g_scene->GetCamera().Position();
    nawah::Vec3 from;
    nawah::Vec3 to;
    nawah::Vec3 rayOrigin;
    const bool onGround = RayToGroundLive(ndcX, ndcY, &rayOrigin, &from) &&
                          RayToGroundLive(ndcX + dxNdc, ndcY + dyNdc, &rayOrigin, &to);
    nawah::Vec3 next;
    if (onGround) {
        // A point at the horizon is kilometres away, and moving about it turns a
        // nudge into a leap, so the anchor is pulled in to a reach the eye can
        // judge. The pull is horizontal and keeps each point on the ground it was
        // found on: scaling the whole vector instead lifts the near point and
        // drops the far one, and the camera then climbs out of the street.
        auto pullIn = [&](nawah::Vec3 point) {
            nawah::Vec3 flat(point.x - origin.x, 0.0f, point.z - origin.z);
            const float reach = nawah::Length(flat);
            if (reach <= kPanAnchorMetres) return point;
            const float scale = kPanAnchorMetres / reach;
            point.x = origin.x + flat.x * scale;
            point.z = origin.z + flat.z * scale;
            return point;
        };
        from = pullIn(from);
        to = pullIn(to);
        next = origin + (from - to);
        // One mouse move carries the camera a bounded step, so no single event
        // can throw the view across the map however far the ground is.
        const nawah::Vec3 step = next - origin;
        const float length = nawah::Length(step);
        if (length > kPanMaxStepMetres) next = origin + step * (kPanMaxStepMetres / length);
    } else {
        // Nothing under one end: pan across the view at a fixed rate, so a drag
        // over the sky still moves the camera by a distance the eye can follow.
        // Across the ground, not across the screen: this camera walks at eye
        // height, and a pan that lifted it would leave the person floating.
        nawah::Vec3 right(g_cameraRight.x, 0.0f, g_cameraRight.z);
        nawah::Vec3 ahead(g_cameraForward.x, 0.0f, g_cameraForward.z);
        const float rightLength = nawah::Length(right);
        const float aheadLength = nawah::Length(ahead);
        if (rightLength > 1.0e-4f) right = right * (1.0f / rightLength);
        if (aheadLength > 1.0e-4f) ahead = ahead * (1.0f / aheadLength);
        next = origin - right * static_cast<float>(dxNdc) * kPanMetresPerNdc
                      + ahead * static_cast<float>(dyNdc) * kPanMetresPerNdc;
    }
    if (!(next.y > 0.3f)) return 0;
    g_scene->GetCamera().SetPosition(next);
    g_walkPosition = next;
    g_cameraPosition = next;
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahSelectedScreen() {
    double* out = NawahSelectedScreenBuffer();
    if (g_scene == nullptr) return 0;
    if (g_selectedNode < 0 || static_cast<size_t>(g_selectedNode) >= g_nodes.size()) return 0;
    const SceneNode& node = g_nodes[static_cast<size_t>(g_selectedNode)];
    nawah::Vec3 low;
    nawah::Vec3 high;
    if (!NodeWorldBox(node, &low, &high)) return 0;
    const nawah::Mat4 vp = g_scene->GetCamera().ViewProjection();
    const float* m = vp.m;
    auto project = [&m](const nawah::Vec3& p, float* x, float* y) -> bool {
        const float cx = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
        const float cy = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
        const float cw = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
        if (cw <= 0.0001f) return false;
        *x = cx / cw;
        *y = cy / cw;
        return true;
    };
    const nawah::Vec3 centre = (low + high) * 0.5f;
    float cx = 0.0f;
    float cy = 0.0f;
    if (!project(centre, &cx, &cy)) return 0;
    const nawah::Vec3 edge(high.x, centre.y, centre.z);
    float ex = cx;
    float ey = cy;
    if (!project(edge, &ex, &ey)) return 0;
    const float radius = std::sqrt((ex - cx) * (ex - cx) + (ey - cy) * (ey - cy));
    out[0] = cx;
    out[1] = cy;
    out[2] = radius > 0.002f ? radius : 0.002f;
    return 1;
}

// Nothing selected: a click on the sky is a click on nothing, and it should
// leave nothing selected rather than keeping the last piece armed.
EMSCRIPTEN_KEEPALIVE void NawahDeselect() { g_selectedNode = -1; }

EMSCRIPTEN_KEEPALIVE double NawahSelectedScale() {
    if (g_selectedNode < 0 || static_cast<size_t>(g_selectedNode) >= g_nodes.size()) return 1.0;
    return g_nodes[static_cast<size_t>(g_selectedNode)].placement.scale;
}

// ---- the selection, in words ----------------------------------------------
// The label under the bar is built here, from the piece the engine itself
// placed. A caller cannot hand it a name it does not have, which is how the
// label used to keep saying "pick a piece" after a piece had landed.
EMSCRIPTEN_KEEPALIVE const char* NawahSelectedLabel() {
    static std::string text;
    nawah::SelectionView view;
    if (g_selectedNode >= 0 && static_cast<size_t>(g_selectedNode) < g_nodes.size()) {
        const SceneNode& node = g_nodes[static_cast<size_t>(g_selectedNode)];
        view.hasSelection = true;
        view.name = nawah::PieceNameForPath(node.placement.path);
        view.x = node.placement.position.x;
        view.z = node.placement.position.z;
        view.turnDegrees = node.placement.rotationYDegrees;
        view.scale = node.placement.scale;
    }
    text = nawah::FormatSelectionLabel(view);
    return text.c_str();
}

// محاذاة: put the piece the buttons act on back on the grid.
EMSCRIPTEN_KEEPALIVE int NawahSnapSelected() {
    if (g_playing) return 0;
    if (g_selectedNode < 0 || static_cast<size_t>(g_selectedNode) >= g_nodes.size()) return 0;
    PlacementRequest request;
    request.action = 6;
    request.a = 0.0;
    request.b = 0.0;
    request.gen = g_streetGen;
    g_placeQueue.Push(request);
    ++g_requestSerial;
    return 1;
}

// ---- the street a person saves --------------------------------------------
// Same JSON the page writes, written and read by the engine, so a street built
// in the browser opens on the phone and the other way round.
EMSCRIPTEN_KEEPALIVE void NawahSetStreetName(const char* name) {
    g_streetName = (name != nullptr) ? name : "";
}
EMSCRIPTEN_KEEPALIVE const char* NawahStreetName() { return g_streetName.c_str(); }
EMSCRIPTEN_KEEPALIVE const char* NawahStreetError() { return g_streetError.c_str(); }

// A saved piece goes back as it was: transform, mode, and the state that says
// whether it was switched off, hidden, coloured or on a layer.
static void QueuePlacementWithState(const nawah::StreetPiece& piece, int pieceIndex = -1) {
    if (piece.path.empty()) return;
    EnsurePhysicsForMode(piece.mode);
    PlacementRequest request;
    request.action = 5;
    request.path = piece.path;
    request.mode = piece.mode;
    request.a = piece.x;
    request.f = piece.y;
    request.b = piece.z;
    request.c = piece.turn;
    request.d = piece.scale;
    request.gen = g_streetGen;
    request.pieceIndex = pieceIndex;
    request.hasState = true;
    request.stateActive = piece.active;
    request.stateVisible = piece.visible;
    request.stateColour = piece.colour;
    request.stateLayer = piece.layer;
    g_placeQueue.Push(request);
    ++g_requestSerial;
}

EMSCRIPTEN_KEEPALIVE int NawahSaveStreet(const char* path) {
    if (path == nullptr || path[0] == '\0') { g_streetError = "no file named"; return 0; }
    nawah::Street street;
    street.name = g_streetName;
    const int count = NawahPieceCount();
    for (int i = 0; i < count; ++i) {
        const SceneNode* node = PieceAt(i);
        if (node == nullptr) continue;
        nawah::StreetPiece piece;
        piece.path = node->placement.path;
        piece.x = node->placement.position.x;
        piece.y = node->placement.position.y;
        piece.z = node->placement.position.z;
        piece.turn = node->placement.rotationYDegrees;
        piece.scale = node->placement.scale;
        piece.mode = node->placement.mode;
        // The three per-piece properties the inspector edits are part of the
        // piece: a street saved with a lamp switched off must open with the lamp
        // switched off, not silently back on.
        piece.active = node->placement.active;
        piece.visible = node->placement.visible;
        piece.colour = node->placement.colour;
        piece.layer = node->placement.layer;
        // The piece this one hangs from, counted the way the file counts: a
        // parent that is part of the scene rather than part of the street is not
        // in the file, so a piece hanging from it is saved as standing alone.
        piece.parent = (node->parent >= g_sceneNodeCount) ? node->parent - g_sceneNodeCount : -1;
        street.pieces.push_back(piece);
    }
    std::string error;
    if (!nawah::SaveStreetFile(path, street, &error)) { g_streetError = error; return 0; }
    g_streetError.clear();
    return 1;
}

// Empty the street and put a saved one back, one piece per frame, exactly where
// it stood. The name comes from the file.
EMSCRIPTEN_KEEPALIVE int NawahLoadStreet(const char* path) {
    if (path == nullptr || path[0] == '\0') { g_streetError = "no file named"; return 0; }
    nawah::Street street;
    std::string error;
    if (!nawah::LoadStreetFile(path, &street, &error)) { g_streetError = error; return 0; }
    // Every model the file names is checked once before the street that is open
    // is touched. A file that needs a model this build does not have used to
    // empty the street first and leave the person staring at the gap: one read
    // per distinct model is a price worth paying for not losing their work.
    if (g_platform != nullptr) {
        std::vector<std::string> checked;
        for (const nawah::StreetPiece& piece : street.pieces) {
            bool seen = false;
            for (const std::string& name : checked) {
                if (name == piece.path) { seen = true; break; }
            }
            if (seen) continue;
            checked.push_back(piece.path);
            std::vector<unsigned char> probe;
            if (!g_platform->LoadFile(piece.path.c_str(), &probe)) {
                g_streetError = "this street needs '" + piece.path +
                                "', which is not here; the street you have was left alone";
                return 0;
            }
        }
    }
    NawahClearPieces();
    g_streetName = street.name;
    g_loadedNodes.assign(street.pieces.size(), -1);
    g_pendingChild.clear();
    g_pendingParent.clear();
    for (size_t i = 0; i < street.pieces.size(); ++i) {
        const nawah::StreetPiece& piece = street.pieces[i];
        // The state travels on the request: the node does not exist yet, so a
        // write here would land on the previous piece. The file's own index goes
        // with it, so the parent links can be hung once the load has landed.
        QueuePlacementWithState(piece, static_cast<int>(i));
        if (piece.parent >= 0 && piece.parent != static_cast<int>(i)) {
            g_pendingChild.push_back(static_cast<int>(i));
            g_pendingParent.push_back(piece.parent);
        }
    }
    // One request at the end of the queue: by the time it is applied, every piece
    // that was going to land has landed, and the tree can be hung.
    {
        PlacementRequest finish;
        finish.action = 11;
        finish.gen = g_streetGen;
        g_placeQueue.Push(finish);
        ++g_requestSerial;
    }
    g_streetError.clear();
    return 1;
}

// Pausing is for the page, not the player: a screenshot or a resize is easier to
// take when the frame is not being redrawn under it.
EMSCRIPTEN_KEEPALIVE void NawahSetPaused(int paused) { g_paused = paused != 0; }

#if NAWAH_PHYSICS
// The physical mode's switch. Off by default: a build that has the world in it
// still shows the street it showed before until the page asks for the world.
EMSCRIPTEN_KEEPALIVE void NawahSetPhysics(int on) {
    const bool wanted = on != 0;
    if (wanted == g_physicsOn) return;
    g_physicsOn = wanted;
    if (g_physicsOn) {
        SyncPhysicsComponents();
    } else {
        g_physics.ClearBodies();
        std::fprintf(stderr, "nawah: physics off\n");
    }
}

EMSCRIPTEN_KEEPALIVE int NawahPhysicsOn(void) { return g_physicsOn ? 1 : 0; }

// ---- play and stop --------------------------------------------------------
// Play starts the simulation; stop puts the street back exactly as it was when
// play was pressed. The snapshot is every node's placement and parent, plus which
// piece was selected and whether physics was running, because a stop that leaves
// a piece half fallen, a mode flipped, or the wrong piece ringed is a stop that
// lost the person's work.
struct NodeSnapshot {
    nawah::ModelPlacement placement;
    int parent = -1;
};
std::vector<NodeSnapshot> g_playSnapshot;
int g_playSelection = -1;
bool g_playPhysicsWasOn = false;

EMSCRIPTEN_KEEPALIVE int NawahPlaying() { return g_playing ? 1 : 0; }

// How many frames the engine has actually drawn, so a test can say what the idle
// page costs instead of guessing from a picture.
EMSCRIPTEN_KEEPALIVE double NawahFramesDrawn() { return g_framesDrawn; }

// What the device can hold, decided once at startup by the page and read by
// everything that costs memory. Called before the renderer exists, so the
// shadow map and the canvas are made the right size the first time instead of
// being remade smaller afterwards.
EMSCRIPTEN_KEEPALIVE void NawahSetQuality(int shadowSize, int textureMax, int ratioCapX100, const char* tier) {
    if (shadowSize >= 256 && shadowSize <= 8192) nawah::g_quality.shadowSize = shadowSize;
    if (textureMax >= 0 && textureMax <= 8192) nawah::g_quality.textureMax = textureMax;
    if (ratioCapX100 >= 50 && ratioCapX100 <= 400) nawah::g_quality.ratioCap = static_cast<float>(ratioCapX100) / 100.0f;
    if (tier != nullptr) {
        nawah::g_quality.tier = tier;
        nawah::g_quality.tierNumber = std::strcmp(tier, "low") == 0 ? 0 : (std::strcmp(tier, "mid") == 0 ? 1 : 2);
    }
    std::fprintf(stderr, "nawah: quality tier %s: shadow %d, textures %d, canvas ratio cap %.2f\n",
                 nawah::g_quality.tier, nawah::g_quality.shadowSize, nawah::g_quality.textureMax,
                 static_cast<double>(nawah::g_quality.ratioCap));
}

// Every byte of GPU memory this build asks for, added up, so a phone's budget
// is a number instead of a worry. Written once when the scene is ready.
EMSCRIPTEN_KEEPALIVE const char* NawahMemoryReport() {
    static std::string report;
    static bool built = false;
    if (built) return report.c_str();
    built = true;

    const long textures = nawah::TextureCache::Bytes();
    const long shadow = static_cast<long>(nawah::g_quality.shadowSize) * nawah::g_quality.shadowSize * 4L;
    long ao = 0;
    long canvas = 0;
    int width = 0, height = 0;
    if (g_platform != nullptr) {
        width = g_platform->Width();
        height = g_platform->Height();
        canvas = static_cast<long>(width) * height * 4L * 2L;   // colour + depth
        ao = static_cast<long>(width) * height * 4L * 2L;       // packed colour + depth float
    }
    // The reflection probe: six faces at 256 px, half-float RGB.
    const long probe = 256L * 256L * 6L * 6L;
    const long total = textures + shadow + ao + canvas + probe;

    char buffer[512];
    std::snprintf(buffer, sizeof(buffer),
                  "textures %.1f MB, shadow %.1f MB, ao %.1f MB, canvas %dx%d %.1f MB, probe %.1f MB, total %.1f MB",
                  static_cast<double>(textures) / 1048576.0, static_cast<double>(shadow) / 1048576.0,
                  static_cast<double>(ao) / 1048576.0, width, height,
                  static_cast<double>(canvas) / 1048576.0, static_cast<double>(probe) / 1048576.0,
                  static_cast<double>(total) / 1048576.0);
    report = buffer;
    return report.c_str();
}


EMSCRIPTEN_KEEPALIVE long NawahTextureBytes() { return nawah::TextureCache::Bytes(); }
EMSCRIPTEN_KEEPALIVE int NawahShadowBytes() { return nawah::g_quality.shadowSize * nawah::g_quality.shadowSize * 4; }
EMSCRIPTEN_KEEPALIVE int NawahQualityTier() { return nawah::g_quality.tierNumber; }

// A page that changes something the engine draws without touching the camera or a
// piece asks for one frame.
EMSCRIPTEN_KEEPALIVE void NawahRequestFrame() { ++g_frameRequests; }

// A hidden tab draws nothing and simulates nothing. A phone in a pocket was
// paying for a full scene behind a locked screen.
EMSCRIPTEN_KEEPALIVE void NawahSetHidden(int hidden) { g_hidden = hidden != 0; }


EMSCRIPTEN_KEEPALIVE int NawahPlayStart() {
    if (g_playing) return 1;
    // Whatever the page has queued is part of the scene the person set: keep it
    // before the snapshot, before the stand-up below, and before the first step.
    KeepQueuedEdits();
    g_playSnapshot.clear();
    g_playSnapshot.reserve(g_nodes.size());
    for (const SceneNode& node : g_nodes) {
        NodeSnapshot snapshot;
        snapshot.placement = node.placement;
        snapshot.parent = node.parent;
        g_playSnapshot.push_back(snapshot);
    }
    g_playSelection = g_selectedNode;
    g_playPhysicsWasOn = g_physicsOn;
    g_playing = true;
    g_paused = false;
    if (!g_physicsOn) NawahSetPhysics(1);
    // A physical piece standing in the ground cannot be simulated honestly: its
    // box starts inside the ground box, and the solver resolves a deep overlap by
    // throwing it out - which sent a road piece to -3 m. Standing every physical
    // piece on the ground once, as play begins, is the one moment where the edit
    // state and the simulation state have to agree. The snapshot was taken above,
    // so stop still puts the piece back where the person put it.
    for (SceneNode& node : g_nodes) {
        if (node.placement.mode != "physical" || node.model == nullptr) continue;
        nawah::Vec3 low, high;
        if (!NodeWorldBox(node, &low, &high)) continue;
        if (low.y < -0.001f) {
            node.placement.position.y -= low.y;
            RebuildNodeMatrix(node);
        }
    }
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahPlayStop() {
    if (!g_playing) return 0;
    g_playing = false;
    g_paused = true;
    std::fprintf(stderr, "nawah: stop 1 nodes=%d snapshot=%d\n", static_cast<int>(g_nodes.size()), static_cast<int>(g_playSnapshot.size()));
    const size_t count = g_nodes.size() < g_playSnapshot.size() ? g_nodes.size() : g_playSnapshot.size();
    for (size_t i = 0; i < count; ++i) {
        g_nodes[i].placement = g_playSnapshot[i].placement;
        g_nodes[i].parent = g_playSnapshot[i].parent;
    }
    // Parents first: a child's matrix is built from its parent's, so rebuilding in
    // node order after the parent list is restored is enough for a chain.
    std::fprintf(stderr, "nawah: stop 2 placements restored\n");
    for (SceneNode& node : g_nodes) {
        RebuildNodeMatrix(node);
    }
    std::fprintf(stderr, "nawah: stop 3 matrices rebuilt\n");
    for (SceneNode& node : g_nodes) {
        ApplyNodeLook(node);
    }
    std::fprintf(stderr, "nawah: stop 4 looks applied\n");
    if (g_playSelection >= 0 && static_cast<size_t>(g_playSelection) < g_nodes.size()) {
        g_selectedNode = g_playSelection;
    } else {
        g_selectedNode = -1;
    }
    // No explicit physics resync here: the frame loop reconciles every piece
    // against its node once per frame (SyncPhysicsComponents, called in the loop),
    // and doing it inside a call that arrives mid-frame is what walked the body
    // list out of bounds.
    // Physics is left exactly as it was found. The frame loop reconciles every
    // piece against its node once per frame, and that reconcile is what carries
    // the restored positions into the bodies.
    if (g_physicsOn != g_playPhysicsWasOn) NawahSetPhysics(g_playPhysicsWasOn ? 1 : 0);
    g_playSnapshot.clear();
    ++g_requestSerial;
    g_appliedSerial = g_requestSerial;
    return 1;
}


// How many bodies the world holds, ground included. A number the page can print
// instead of guessing whether the world was built.
EMSCRIPTEN_KEEPALIVE int NawahPhysicsBodyCount(void) {
    return (g_physicsOn && g_physicsReady) ? g_physics.BodyCount() : 0;
}

// How many fixed steps the world has run. A still cannot show motion; this can.
EMSCRIPTEN_KEEPALIVE int NawahPhysicsSteps(void) {
    return (g_physicsOn && g_physicsReady) ? static_cast<int>(g_physics.Steps()) : 0;
}

// Where a piece's body is right now, by node name. The page reads this to see a
// fall as a number, and -1 means there is no such body.
EMSCRIPTEN_KEEPALIVE double NawahPhysicsNodeY(const char* name) {
    if (!g_physicsOn || !g_physicsReady || name == nullptr) return -1.0;
    const int node = FindNode(std::string(name));
    if (node < 0) return -1.0;
    const nawah::BodyComponent* body = g_entities.Bodies().Get(static_cast<nawah::Entity>(node));
    if (body == nullptr || body->body < 0) return -1.0;
    nawah::PhysicsBodyInfo info;
    if (!g_physics.BodyInfo(body->body, &info)) return -1.0;
    return static_cast<double>(info.position.y);
}
#endif

// Ask for one frame, read bottom-up RGBA at the given size. The page allocates
// the buffer through NawahCaptureBuffer and reads HEAPU8 after NawahCaptureReady.
// Capturing a frame to a buffer is the page's own need: it is the only caller
// that asks for pixels back, and the buffer lives with the web platform.
#if defined(__EMSCRIPTEN__)
EMSCRIPTEN_KEEPALIVE unsigned char* NawahCaptureBuffer(int width, int height) {
    if (g_captureBuffer != nullptr) { std::free(g_captureBuffer); g_captureBuffer = nullptr; }
    g_captureWidth = width;
    g_captureHeight = height;
    g_captureBuffer = static_cast<unsigned char*>(std::malloc(static_cast<size_t>(width) * height * 4));
    g_captureReady = false;
    return g_captureBuffer;
}

EMSCRIPTEN_KEEPALIVE void NawahCaptureRequest() {
    if (g_captureBuffer != nullptr) g_captureRequested = true;
}

EMSCRIPTEN_KEEPALIVE int NawahCaptureReady() { return g_captureReady ? 1 : 0; }
#endif

EMSCRIPTEN_KEEPALIVE const char* NawahSceneName() {
    return g_scene != nullptr ? g_scene->Name().c_str() : "";
}

EMSCRIPTEN_KEEPALIVE const char* NawahLastError() { return g_lastError; }

// What the scene asked for and did not get, with the path each file was expected
// at. Empty when the load was clean.
EMSCRIPTEN_KEEPALIVE void NawahSetSceneOverride(const char* path) {
    g_sceneOverride = (path != nullptr) ? path : "";
}

EMSCRIPTEN_KEEPALIVE const char* NawahMissingReport() { return g_missingReport.c_str(); }
EMSCRIPTEN_KEEPALIVE int NawahMissingCount() { return static_cast<int>(g_missing.size()); }

// The scene's nodes, for a host page that wants to move one. Index order is the
// order the scene file lists them, which is the order the page already reads.
EMSCRIPTEN_KEEPALIVE int NawahNodeCount() { return static_cast<int>(g_nodes.size()); }

EMSCRIPTEN_KEEPALIVE const char* NawahNodeName(int index) {
    if (index < 0 || index >= static_cast<int>(g_nodes.size())) return "";
    return g_nodes[static_cast<size_t>(index)].name.c_str();
}

// Move a node. 1 when the node was found and the next frame draws it there, 0
// when it was not, with NawahLastNodeError() saying which name was asked for.
EMSCRIPTEN_KEEPALIVE int NawahSetNodePosition(const char* name, double x, double y, double z) {
    return SetNodePositionByName(name != nullptr ? name : "", x, y, z) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int NawahSetNodeRotation(const char* name, double degrees) {
    return SetNodeRotationByName(name != nullptr ? name : "", degrees) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int NawahSetNodeScale(const char* name, double scale) {
    return SetNodeScaleByName(name != nullptr ? name : "", scale) ? 1 : 0;
}

// The mode of the selected piece, read from the node the selection actually is.
// A page that maps a node index into the placed-pieces list has to know how many
// nodes the scene file placed, and getting that wrong reads as an empty answer
// rather than as a wrong index.
EMSCRIPTEN_KEEPALIVE const char* NawahSelectedMode() {
    if (g_selectedNode < 0 || static_cast<size_t>(g_selectedNode) >= g_nodes.size()) return "";
    return g_nodes[static_cast<size_t>(g_selectedNode)].placement.mode.c_str();
}

// Select a piece by name: after a mode change the piece stays the one the
// buttons are talking about, instead of the selection quietly moving.
EMSCRIPTEN_KEEPALIVE int NawahSelectByName(const char* name) {
    if (name == nullptr) return 0;
    const int index = FindNode(name);
    if (index < 0) return 0;
    g_selectedNode = index;
    return index + 1;
}

EMSCRIPTEN_KEEPALIVE int NawahSetNodeMode(const char* name, const char* mode) {
    return SetNodeModeByName(name != nullptr ? name : "", mode);
}

// The mode of a placed instance, or "" and a loud error when there is no such node.
EMSCRIPTEN_KEEPALIVE const char* NawahNodeMode(const char* name) {
    const int index = FindNode(std::string(name != nullptr ? name : ""));
    if (index < 0) {
        g_nodeError = std::string("no node named '") + (name != nullptr ? name : "") + "'";
        return "";
    }
    g_nodeError.clear();
    return g_nodes[static_cast<size_t>(index)].placement.mode.c_str();
}

// The walker: place it, drive it, ask where it is. The page and the editor use
// these; the demo scene drives it from Lua.
EMSCRIPTEN_KEEPALIVE int NawahWalkerEnable(double x, double y, double z) {
    g_walker.enabled = true;
    g_walker.feet = nawah::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
    g_walker.vy = 0.0f;
    g_walker.grounded = false;
    g_walker.accumulator = 0.0;
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahWalkerDrive(double dx, double dz) {
    g_walker.driveX = static_cast<float>(dx);
    g_walker.driveZ = static_cast<float>(dz);
    return 1;
}

EMSCRIPTEN_KEEPALIVE double NawahWalkerX() { return static_cast<double>(g_walker.feet.x); }
EMSCRIPTEN_KEEPALIVE double NawahWalkerY() { return static_cast<double>(g_walker.feet.y); }
EMSCRIPTEN_KEEPALIVE double NawahWalkerZ() { return static_cast<double>(g_walker.feet.z); }
EMSCRIPTEN_KEEPALIVE int NawahWalkerGrounded() { return g_walker.grounded ? 1 : 0; }

// Show or hide the body. Showing it for the first time puts the walker three
// and a half metres ahead of the camera on the ground, so the body lands in
// view in whatever street is open, and leaves the camera where it is: a camera
// riding inside the body is a view you cannot see the body from.
EMSCRIPTEN_KEEPALIVE int NawahWalkerShow(int on) {
    if (FindNode("player-body") < 0) {
        g_nodeError = "this scene has no node named 'player-body'";
        return 0;
    }
    g_bodyVisible = on != 0;
    if (g_bodyVisible) {
        if (!g_walker.enabled) {
            nawah::Vec3 forward = g_cameraForward;
            forward.y = 0.0f;
            const float length = std::sqrt(forward.x * forward.x + forward.z * forward.z);
            if (length > 0.001f) { forward.x /= length; forward.z /= length; }
            else { forward = nawah::Vec3(0.0f, 0.0f, 1.0f); }
            // Where he is looking, on the ground, and not inside a piece: walk the
            // spot back along that line until the body fits. A body dropped into
            // a wall is a body he cannot see.
            // The feet start at the ground the camera is standing on, not at
            // y 0: a street whose surface is above zero would otherwise drop
            // him underneath it, where no floor is below him to catch him.
            const float groundY = g_cameraPosition.y - g_walker.eye;
            const float startY = groundY > 0.0f ? groundY : 0.0f;
            nawah::Vec3 spot(g_cameraPosition.x + forward.x * 3.5f, startY,
                             g_cameraPosition.z + forward.z * 3.5f);
            for (float distance = 3.5f; distance >= 0.6f; distance -= 0.4f) {
                const nawah::Vec3 candidate(g_cameraPosition.x + forward.x * distance, startY,
                                            g_cameraPosition.z + forward.z * distance);
                if (!WalkerBlocked(candidate)) { spot = candidate; break; }
            }
            g_walker.enabled = true;
            g_walker.feet = spot;
            g_walker.vy = 0.0f;
            g_walker.grounded = false;
            g_walker.accumulator = 0.0;
            g_walker.driveX = 0.0f;
            g_walker.driveZ = 0.0f;
            g_playerFollow = false;
            std::fprintf(stderr, "engine: walker shown at %.2f %.2f %.2f\n",
                         static_cast<double>(g_walker.feet.x), static_cast<double>(g_walker.feet.y),
                         static_cast<double>(g_walker.feet.z));
        }
    } else {
        g_walker.driveX = 0.0f;
        g_walker.driveZ = 0.0f;
        std::fprintf(stderr, "engine: walker hidden at %.2f %.2f %.2f\n",
                     static_cast<double>(g_walker.feet.x), static_cast<double>(g_walker.feet.y),
                     static_cast<double>(g_walker.feet.z));
    }
    return 1;
}

EMSCRIPTEN_KEEPALIVE int NawahWalkerVisible() { return g_bodyVisible ? 1 : 0; }

// How many placed instances a box overlaps, ghosts left out, and their names.
EMSCRIPTEN_KEEPALIVE int NawahOverlapBox(double x0, double y0, double z0, double x1, double y1, double z1) {
    std::vector<std::string> names;
    return CollectOverlaps(nawah::Vec3(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(z0)),
                           nawah::Vec3(static_cast<float>(x1), static_cast<float>(y1), static_cast<float>(z1)),
                           &names);
}

EMSCRIPTEN_KEEPALIVE const char* NawahLastNodeError() { return g_nodeError.c_str(); }

// The page reads the numbers out of this buffer. Handing out a fixed address
// keeps the JavaScript free of allocation and the ABI of one pointer.
EMSCRIPTEN_KEEPALIVE double* NawahStatsBuffer() {
    // Twelve, not nine: the page asks for twelve and FillStats writes twelve.
    // Nine left three numbers landing past the end of the array, in whatever
    // globals follow it.
    static double buffer[12] = {0};
    return buffer;
}

// fps, load ms, triangles, draw calls, vertices, textures, camera x, y, z
// 12 numbers: frame rate, load time, triangles, draw calls, vertices, textures,
// camera position, sun direction. Everything here is read from the engine's own
// state on the frame the page asks; nothing is a constant.
EMSCRIPTEN_KEEPALIVE int NawahStats(double* out, int capacity) {
    if (out == nullptr || capacity < 12) return 0;
    return FillStats(out);
}

} // extern "C"
