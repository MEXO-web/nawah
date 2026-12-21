#include "place/Placer.h"

#include <algorithm>
#include <cmath>

namespace nawah {

void PlacementQueue::Push(const PlacementRequest& request) { items_.push_back(request); }

bool PlacementQueue::Pop(PlacementRequest* out) {
    if (items_.empty()) return false;
    if (out != nullptr) *out = items_.front();
    items_.pop_front();
    return true;
}

bool PlacementQueue::Empty() const { return items_.empty(); }

std::size_t PlacementQueue::Size() const { return items_.size(); }

int ApplyAll(PlacementQueue& queue, const std::function<bool(const PlacementRequest&)>& apply) {
    int applied = 0;
    PlacementRequest request;
    // Every request that is waiting, in the order it arrived. The loop is the
    // fault and the loop is the fix: one per frame drops the rest.
    while (queue.Pop(&request)) {
        if (apply) apply(request);
        ++applied;
    }
    return applied;
}

void CursorAdvance(float forwardX, float forwardZ, float sizeX, float sizeZ,
                   float* outX, float* outZ) {
    if (outX != nullptr) *outX = 0.0f;
    if (outZ != nullptr) *outZ = 0.0f;
    const bool alongZ = std::fabs(forwardZ) >= std::fabs(forwardX);
    const float along = alongZ ? sizeZ : sizeX;
    const float step = std::max(along, 0.5f);
    if (alongZ) {
        if (outZ != nullptr) *outZ = forwardZ >= 0.0f ? step : -step;
    } else {
        if (outX != nullptr) *outX = forwardX >= 0.0f ? step : -step;
    }
}

bool IsBuilding(float sizeX, float sizeZ) {
    // Wider than a lane (4 m), shallower than any house.
    static const float kBuildingDepth = 5.0f;
    return std::min(sizeX, sizeZ) > kBuildingDepth;
}

bool CameraPathOwns(bool builderPageOpen) { return !builderPageOpen; }

bool RequestIds::FirstSight(int id) {
    if (id == 0) return true;               // no id, no dedupe
    for (int i = 0; i < kSlots; ++i) {
        if (ids_[i] == id) return false;
    }
    ids_[next_] = id;
    next_ = (next_ + 1) % kSlots;
    return true;
}

} // namespace nawah
