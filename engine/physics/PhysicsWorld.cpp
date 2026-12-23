#include "physics/PhysicsWorld.h"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <vector>

JPH_SUPPRESS_WARNINGS

namespace nawah {
namespace {

using namespace JPH;

// Two layers are enough for a street: what stands still and what moves. Keeping
// them apart is what lets the broad phase skip the whole static street every
// step instead of re-testing it.
constexpr ObjectLayer kNonMoving = 0;
constexpr ObjectLayer kMoving = 1;

// The world's own step. Fixed, so a fall is the same fall on a fast phone and a
// slow one, and the same as the walker's step so the two never disagree about
// where the ground is.
constexpr double kFixedStep = 1.0 / 120.0;

// A hitch must not become a long fall: one frame may replay at most this much.
constexpr double kMaxCatchUp = 0.25;

// Mass is set from the box's volume so a crate is something a person can shove
// and a bench is heavier. 90 kg per cubic metre is a light wooden box.
constexpr float kDensity = 90.0f;

void TraceImpl(const char* inFMT, ...) {
    va_list list;
    va_start(list, inFMT);
    char buffer[1024];
    std::vsnprintf(buffer, sizeof(buffer), inFMT, list);
    va_end(list);
    std::fprintf(stderr, "nawah physics: %s\n", buffer);
}

#ifdef JPH_ENABLE_ASSERTS
bool AssertFailedImpl(const char* inExpression, const char* inMessage, const char* inFile, uint inLine) {
    std::fprintf(stderr, "nawah physics assert %s:%u: (%s) %s\n", inFile, inLine, inExpression,
                 inMessage != nullptr ? inMessage : "");
    return true;
}
#endif

}  // namespace

struct PhysicsWorld::Impl {
    bool ready = false;
    TempAllocatorImpl* tempAllocator = nullptr;
    JobSystemThreadPool* jobSystem = nullptr;
    PhysicsSystem* system = nullptr;
    BroadPhaseLayerInterfaceTable* broadPhaseLayers = nullptr;
    ObjectLayerPairFilterTable* objectPairs = nullptr;
    ObjectVsBroadPhaseLayerFilterTable* objectVsBroadPhase = nullptr;
    std::vector<BodyID> bodies;   // index -> body, in the order they were added
    // Seconds are accumulated in double: a frame of a sixtieth is not exactly
    // representable, and in float fifteen of them can land just under a quarter
    // second, which is a whole physics step lost at the boundary.
    double accumulator = 0.0;
    long steps = 0;

    void Destroy() {
        // Jolt's system is not deleted while bodies live in it; tearing the
        // world down is the page going away, so the order here is the reverse
        // of the order it was built.
        delete system;
        system = nullptr;
        delete objectVsBroadPhase;
        objectVsBroadPhase = nullptr;
        delete objectPairs;
        objectPairs = nullptr;
        delete broadPhaseLayers;
        broadPhaseLayers = nullptr;
        delete jobSystem;
        jobSystem = nullptr;
        delete tempAllocator;
        tempAllocator = nullptr;
        ready = false;
    }
};

PhysicsWorld::PhysicsWorld() : impl_(new Impl()) {}

PhysicsWorld::~PhysicsWorld() {
    impl_->Destroy();
}

bool PhysicsWorld::Init(std::string* error) {
    Impl& w = *impl_;
    if (w.ready) return true;

    // Jolt's own start up. The factory and the type registration are process
    // wide and happen once; a second world in the same process reuses them.
    static bool registered = false;
    if (!registered) {
        RegisterDefaultAllocator();
        Trace = TraceImpl;
#ifdef JPH_ENABLE_ASSERTS
        AssertFailed = AssertFailedImpl;
#endif
        Factory::sInstance = new Factory();
        RegisterTypes();
        registered = true;
    }

    w.tempAllocator = new TempAllocatorImpl(8 * 1024 * 1024);
    // No extra threads: the page runs on one, and a pool of threads here would
    // be threads the browser does not have.
    w.jobSystem = new JobSystemThreadPool(cMaxPhysicsJobs, cMaxPhysicsBarriers, 0);

    w.broadPhaseLayers = new BroadPhaseLayerInterfaceTable(2, 2);
    w.broadPhaseLayers->MapObjectToBroadPhaseLayer(kNonMoving, BroadPhaseLayer(0));
    w.broadPhaseLayers->MapObjectToBroadPhaseLayer(kMoving, BroadPhaseLayer(1));

    w.objectPairs = new ObjectLayerPairFilterTable(2);
    w.objectPairs->EnableCollision(kNonMoving, kMoving);
    w.objectPairs->EnableCollision(kMoving, kMoving);

    w.objectVsBroadPhase = new ObjectVsBroadPhaseLayerFilterTable(*w.broadPhaseLayers, 2, *w.objectPairs, 2);

    w.system = new PhysicsSystem();
    const uint maxBodies = 4096;
    const uint numBodyMutexes = 0;
    const uint maxBodyPairs = 8192;
    const uint maxContactConstraints = 4096;
    w.system->Init(maxBodies, numBodyMutexes, maxBodyPairs, maxContactConstraints, *w.broadPhaseLayers,
                   *w.objectVsBroadPhase, *w.objectPairs);
    w.system->SetGravity(JPH::Vec3(0.0f, -9.81f, 0.0f));

    w.ready = true;
    if (error != nullptr) error->clear();
    return true;
}

// A body slot is the engine's key: a piece's component holds the slot number,
// so a slot may never move. Removing a body leaves its slot empty rather than
// compacting the list, and the next body created takes that slot back. Without
// the reuse, every toggle leaked a slot and the count only ever grew.
int StoreBody(std::vector<BodyID>& bodies, BodyID id) {
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (bodies[i].IsInvalid()) {
            bodies[i] = id;
            return static_cast<int>(i);
        }
    }
    bodies.push_back(id);
    return static_cast<int>(bodies.size()) - 1;
}

int PhysicsWorld::AddStaticBox(const Vec3& low, const Vec3& high) {
    Impl& w = *impl_;
    if (!w.ready) return -1;

    const JPH::Vec3 half(std::fabs(high.x - low.x) < 0.02f ? 0.01f : (high.x - low.x) * 0.5f,
                         std::fabs(high.y - low.y) < 0.02f ? 0.01f : (high.y - low.y) * 0.5f,
                         std::fabs(high.z - low.z) < 0.02f ? 0.01f : (high.z - low.z) * 0.5f);
    const JPH::Vec3 centre((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, (low.z + high.z) * 0.5f);

    BoxShapeSettings shapeSettings(half);
    shapeSettings.SetEmbedded();
    ShapeSettings::ShapeResult result = shapeSettings.Create();
    if (result.HasError()) {
        if (Trace) Trace("%s", result.GetError().c_str());
        return -1;
    }

    BodyCreationSettings settings(result.Get(), RVec3(centre), Quat::sIdentity(),
                                  EMotionType::Static, kNonMoving);
    settings.mFriction = 0.7f;
    BodyInterface& bodies = w.system->GetBodyInterface();
    BodyID id = bodies.CreateAndAddBody(settings, EActivation::DontActivate);
    if (id.IsInvalid()) return -1;
    return StoreBody(w.bodies, id);
}

int PhysicsWorld::AddDynamicBox(const Vec3& low, const Vec3& high, float yawRadians) {
    Impl& w = *impl_;
    if (!w.ready) return -1;

    const JPH::Vec3 half(std::fabs(high.x - low.x) < 0.02f ? 0.01f : (high.x - low.x) * 0.5f,
                         std::fabs(high.y - low.y) < 0.02f ? 0.01f : (high.y - low.y) * 0.5f,
                         std::fabs(high.z - low.z) < 0.02f ? 0.01f : (high.z - low.z) * 0.5f);
    const JPH::Vec3 centre((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, (low.z + high.z) * 0.5f);

    BoxShapeSettings shapeSettings(half);
    shapeSettings.SetEmbedded();
    ShapeSettings::ShapeResult result = shapeSettings.Create();
    if (result.HasError()) {
        if (Trace) Trace("%s", result.GetError().c_str());
        return -1;
    }

    BodyCreationSettings settings(result.Get(), RVec3(centre),
                                  JPH::Quat::sRotation(JPH::Vec3::sAxisY(), yawRadians), EMotionType::Dynamic, kMoving);
    const float volume = 8.0f * half.GetX() * half.GetY() * half.GetZ();
    settings.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
    settings.mMassPropertiesOverride.mMass = volume * kDensity < 1.0f ? 1.0f : volume * kDensity;
    settings.mFriction = 0.6f;
    settings.mRestitution = 0.05f;
    // A crate that has come to rest stays put; it wakes when something touches it.
    settings.mAllowSleeping = true;

    BodyInterface& bodies = w.system->GetBodyInterface();
    BodyID id = bodies.CreateAndAddBody(settings, EActivation::Activate);
    if (id.IsInvalid()) return -1;
    return StoreBody(w.bodies, id);
}

int PhysicsWorld::AddGround(float height) {
    // Big enough that nothing walks off it and thick enough that a fast fall
    // cannot pass through in one step.
    const float reach = 2000.0f;
    return AddStaticBox(Vec3(-reach, height - 2.0f, -reach), Vec3(reach, height, reach));
}

void PhysicsWorld::ClearBodies() {
    Impl& w = *impl_;
    if (!w.ready || w.system == nullptr) return;
    BodyInterface& bodies = w.system->GetBodyInterface();
    for (BodyID id : w.bodies) {
        if (!bodies.IsAdded(id)) continue;
        bodies.RemoveBody(id);
        bodies.DestroyBody(id);
    }
    w.bodies.clear();
}

void PhysicsWorld::RemoveBody(int index) {
    Impl& w = *impl_;
    if (!w.ready || w.system == nullptr) return;
    if (index < 0 || index >= static_cast<int>(w.bodies.size())) return;
    BodyInterface& bodies = w.system->GetBodyInterface();
    const BodyID id = w.bodies[static_cast<size_t>(index)];
    if (bodies.IsAdded(id)) {
        bodies.RemoveBody(id);
        bodies.DestroyBody(id);
    }
    // The slot stays empty so every other body keeps its index: the engine holds
    // those indices in its own components.
    w.bodies[static_cast<size_t>(index)] = BodyID();
}

bool PhysicsWorld::MoveBody(int index, const Vec3& low, const Vec3& high, float yawRadians) {
    Impl& w = *impl_;
    if (!w.ready || w.system == nullptr) return false;
    if (index < 0 || index >= static_cast<int>(w.bodies.size())) return false;
    BodyInterface& bodies = w.system->GetBodyInterface();
    const BodyID id = w.bodies[static_cast<size_t>(index)];
    if (!bodies.IsAdded(id)) return false;
    const RVec3 centre((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, (low.z + high.z) * 0.5f);
    const Quat yaw = Quat::sRotation(JPH::Vec3::sAxisY(), yawRadians);
    const bool dynamic = bodies.GetMotionType(id) == EMotionType::Dynamic;
    bodies.SetPositionAndRotation(id, centre, yaw, dynamic ? EActivation::Activate : EActivation::DontActivate);
    return true;
}

void PhysicsWorld::Step(float seconds) {
    Impl& w = *impl_;
    if (!w.ready || w.system == nullptr) return;
    if (seconds < 0.0f) seconds = 0.0f;

    w.accumulator += static_cast<double>(seconds);
    if (w.accumulator > kMaxCatchUp) w.accumulator = kMaxCatchUp;
    while (w.accumulator >= kFixedStep) {
        w.system->Update(static_cast<float>(kFixedStep), 1, w.tempAllocator, w.jobSystem);
        w.accumulator -= kFixedStep;
        ++w.steps;
    }
}

int PhysicsWorld::BodyCount() const {
    // Slots left empty by a removal are not bodies; counting the slots made a
    // switched-off piece look like it still had one.
    int live = 0;
    for (const BodyID& id : impl_->bodies) {
        if (!id.IsInvalid()) ++live;
    }
    return live;
}

bool PhysicsWorld::BodyInfo(int index, PhysicsBodyInfo* out) const {
    const Impl& w = *impl_;
    if (out == nullptr || index < 0 || index >= static_cast<int>(w.bodies.size())) return false;
    if (w.system == nullptr) return false;

    const BodyInterface& bodies = w.system->GetBodyInterface();
    const BodyID id = w.bodies[static_cast<size_t>(index)];
    if (!bodies.IsAdded(id)) return false;

    const RVec3 position = bodies.GetPosition(id);
    const Quat rotation = bodies.GetRotation(id);
    const JPH::Vec3 forward = rotation * JPH::Vec3(0.0f, 0.0f, 1.0f);

    out->position = Vec3(static_cast<float>(position.GetX()), static_cast<float>(position.GetY()),
                         static_cast<float>(position.GetZ()));
    out->yaw = std::atan2(forward.GetX(), forward.GetZ());
    return true;
}

void PhysicsWorld::Push(int index, const Vec3& impulse) {
    Impl& w = *impl_;
    if (index < 0 || index >= static_cast<int>(w.bodies.size()) || w.system == nullptr) return;
    BodyInterface& bodies = w.system->GetBodyInterface();
    const BodyID id = w.bodies[static_cast<size_t>(index)];
    if (!bodies.IsAdded(id)) return;
    bodies.ActivateBody(id);
    bodies.AddImpulse(id, JPH::Vec3(impulse.x, impulse.y, impulse.z));
}

long PhysicsWorld::Steps() const {
    return impl_->steps;
}

}  // namespace nawah
