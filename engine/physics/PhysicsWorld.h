// The one collision world the engine has.
//
// A piece's mode says how it behaves: "solid" stands and blocks, "ghost" is not
// there at all, and "physical" falls, can be pushed and comes to rest. Until now
// that last word was only a colour; this is the world that makes it true.
//
// Jolt stays behind this header: main.cpp never sees a Jolt type, so the
// physics library can be swapped or dropped from a build without touching the
// loop. Everything here is in the engine's own units (metres, y up, radians).
#ifndef NAWAH_PHYSICS_WORLD_H
#define NAWAH_PHYSICS_WORLD_H

#include <memory>
#include <string>

#include "math/Math.h"

namespace nawah {

// What a body is doing, in engine terms. A box keeps its yaw and its scale;
// tipping and rolling are not in this first step, so a piece that falls lands
// upright, which is what a street of crates and benches does.
struct PhysicsBodyInfo {
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);   // centre of the box, world space
    Vec3 halfExtents = Vec3(0.5f, 0.5f, 0.5f);
    float yaw = 0.0f;                          // radians about +y
};

class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();

    // Builds the world. Called once, before any body is added. False means the
    // world could not start and the reason is in error; the caller carries on
    // without physics rather than failing to show the page.
    bool Init(std::string* error);

    // A body that never moves, given as a world-space box.
    int AddStaticBox(const Vec3& low, const Vec3& high);

    // A body that falls, can be pushed and comes to rest.
    int AddDynamicBox(const Vec3& low, const Vec3& high, float yawRadians);

    // The ground the whole street stands on: a large flat body at y = height.
    int AddGround(float height);

    // Removes every body and keeps the world itself up.
    void ClearBodies();

    // Removes one body. A piece that becomes a ghost, or is deleted, takes its
    // body with it; the rest of the world is untouched, which is the whole point
    // of not rebuilding the world when one piece changes.
    void RemoveBody(int index);

    // Moves an existing body to a new world-space box. Dragging a piece is a
    // move, not a new piece: the body keeps its identity and the broad phase
    // updates one entry instead of every entry.
    bool MoveBody(int index, const Vec3& low, const Vec3& high, float yawRadians);

    // Advances the world. Seconds, not frames: the world runs on its own fixed
    // step inside this call, so the same seconds give the same fall.
    void Step(float seconds);

    int BodyCount() const;
    bool BodyInfo(int index, PhysicsBodyInfo* out) const;

    // An impulse in newton-seconds at the body's centre, which is what a push
    // from the walker is.
    void Push(int index, const Vec3& impulse);

    // How many fixed steps the world has run, for the page to report.
    long Steps() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace nawah

#endif  // NAWAH_PHYSICS_WORLD_H
