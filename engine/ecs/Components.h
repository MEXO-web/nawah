// Components: what a piece is made of.
//
// The engine used to carry a piece's facts in one wide struct and keep a second
// list beside it for physics bodies, rebuilt from the whole scene whenever any
// piece changed. That works at ten pieces and falls over at a thousand: the
// cost of moving one piece was the cost of the street.
//
// This is the smallest structure that fixes it, and the same shape Unity, Godot
// and Unreal use: an entity is an id, a component is a plain struct, and each
// component type is a dense array addressed directly by the id. Nothing is
// searched for, nothing is rebuilt, and a body is created once, moved when its
// piece moves, and destroyed when its piece goes away.
#ifndef NAWAH_ECS_COMPONENTS_H
#define NAWAH_ECS_COMPONENTS_H

#include <cstdint>
#include <string>
#include <vector>

#include "math/Math.h"

namespace nawah {

using Entity = std::uint32_t;
constexpr Entity kNoEntity = 0xFFFFFFFFu;

// A piece's collision behaviour. Solid stands and blocks, ghost is not there at
// all, physical falls and can be pushed. This replaces the string mode that was
// read in four places.
enum class CollisionMode { Solid, Ghost, Physical };

// The physics side of a piece: the body the world owns for it, and what the
// engine last told the body. Kept as a component so a piece with no Body is a
// piece the world has never seen, and the difference is a lookup, not a diff.
struct BodyComponent {
    int body = -1;                 // index in the physics world, -1 while absent
    bool dynamic = false;
    // Where the body started, so a piece that falls can be moved by the
    // difference between its body now and its body then, without the model's
    // own origin having to be the box's centre.
    Vec3 anchorCentre = Vec3(0.0f, 0.0f, 0.0f);
    float anchorYaw = 0.0f;
    Mat4 anchorMatrix;
    float lastX = 0.0f;            // the transform the body was last given
    float lastY = 0.0f;
    float lastZ = 0.0f;
    float lastTurn = 0.0f;
    float lastScale = 1.0f;
    // Where the body was on the previous frame. Kept apart from lastX/Y/Z,
    // which is the transform the engine last GAVE the body: comparing a fall
    // against the transform it was handed would never see it move.
    float bodyX = 0.0f;
    float bodyY = 0.0f;
    float bodyZ = 0.0f;
    int settled = 0;
};

struct ColliderComponent {
    CollisionMode mode = CollisionMode::Solid;
};

// A dense array of one component type: component i belongs to entity i, and an
// entity either has the component or it does not. No pointers, no searching.
template <typename T>
class ComponentArray {
public:
    void Ensure(Entity entity) {
        if (entity == kNoEntity) return;
        if (entity >= values_.size()) {
            values_.resize(static_cast<size_t>(entity) + 1);
            present_.resize(static_cast<size_t>(entity) + 1, 0);
        }
    }
    bool Has(Entity entity) const {
        return entity != kNoEntity && entity < present_.size() && present_[entity] != 0;
    }
    T* Add(Entity entity) {
        if (entity == kNoEntity) return nullptr;
        Ensure(entity);
        present_[entity] = 1;
        return &values_[entity];
    }
    T* Get(Entity entity) {
        return Has(entity) ? &values_[entity] : nullptr;
    }
    const T* Get(Entity entity) const {
        return Has(entity) ? &values_[entity] : nullptr;
    }
    void Remove(Entity entity) {
        if (!Has(entity)) return;
        present_[entity] = 0;
        values_[entity] = T();
    }
    size_t Size() const { return values_.size(); }

private:
    std::vector<T> values_;
    std::vector<std::uint8_t> present_;
};

// The entity store itself. One of these in the engine; a second one would be a
// second answer to "what is in the world".
class EntityStore {
public:
    Entity Create() {
        const Entity id = static_cast<Entity>(next_);
        ++next_;
        colliders_.Ensure(id);
        bodies_.Ensure(id);
        return id;
    }

    size_t Capacity() const { return colliders_.Size(); }

    ComponentArray<ColliderComponent>& Colliders() { return colliders_; }
    ComponentArray<BodyComponent>& Bodies() { return bodies_; }
    const ComponentArray<ColliderComponent>& Colliders() const { return colliders_; }
    const ComponentArray<BodyComponent>& Bodies() const { return bodies_; }

    void Destroy(Entity entity) {
        colliders_.Remove(entity);
        bodies_.Remove(entity);
    }

private:
    std::size_t next_ = 0;
    ComponentArray<ColliderComponent> colliders_;
    ComponentArray<BodyComponent> bodies_;
};

}  // namespace nawah

#endif  // NAWAH_ECS_COMPONENTS_H
