#pragma once
#include <string>
#include <vector>

#include "../math/Math.h"
#include "../render/Camera.h"

namespace nawah {

// A camera move, written down as keyframes and played back by time. The
// offscreen renderer uses it to produce a frame sequence, and the same file will
// later drive an in-engine cutscene, so it lives in the scene layer and not in
// the platform.
//
// A path file is one keyframe per line:
//
//   time  x y z  tx ty tz  [fov]
//
// where time is in seconds, (x, y, z) is the camera, (tx, ty, tz) is the point
// it looks at, and fov is optional (it holds the previous value when left out).
// Positions are interpolated with a Catmull-Rom spline so the move has no
// corners; the target is interpolated linearly; the field of view is smoothed.
struct CameraKey {
    float time = 0.0f;
    Vec3 position;
    Vec3 target;
    float fov = 55.0f;
    bool hasFov = false;
};

class CameraPath {
public:
    bool Parse(const std::string& text, std::string* error);
    bool Load(class Platform& platform, const std::string& path, std::string* error);

    bool Empty() const { return keys_.size() < 2; }
    float Duration() const { return keys_.empty() ? 0.0f : keys_.back().time; }

    // Writes the camera state at `seconds`. Before the first key and after the
    // last one the path holds still instead of wrapping.
    void Sample(float seconds, Camera* camera) const;

private:
    std::vector<CameraKey> keys_;
};

} // namespace nawah
