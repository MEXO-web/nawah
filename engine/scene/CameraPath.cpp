#include "CameraPath.h"

#include <sstream>

#include "../platform/Platform.h"

namespace nawah {

namespace {

// Catmull-Rom through four points: the curve passes through p1 and p2 and uses
// the neighbours only for the tangents, which is what removes the corners.
Vec3 CatmullRom(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, float t) {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return (p1 * 2.0f +
            (p2 - p0) * t +
            (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 +
            (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
}

float Smooth(float t) { return t * t * (3.0f - 2.0f * t); }

} // namespace

bool CameraPath::Parse(const std::string& text, std::string* error) {
    std::istringstream stream(text);
    std::string raw;
    int lineNumber = 0;

    while (std::getline(stream, raw)) {
        ++lineNumber;
        const size_t comment = raw.find('#');
        if (comment != std::string::npos) raw = raw.substr(0, comment);

        std::istringstream line(raw);
        CameraKey key;
        if (!(line >> key.time)) continue;   // blank line

        if (!(line >> key.position.x >> key.position.y >> key.position.z >> key.target.x >> key.target.y >> key.target.z)) {
            if (error) *error = "line " + std::to_string(lineNumber) + ": expected time, position and target";
            return false;
        }
        if (line >> key.fov) key.hasFov = true;
        keys_.push_back(key);
    }

    if (keys_.size() < 2) {
        if (error) *error = "a camera path needs at least two keyframes";
        return false;
    }
    for (size_t i = 1; i < keys_.size(); ++i) {
        if (keys_[i].time <= keys_[i - 1].time) {
            if (error) *error = "keyframe times must increase";
            return false;
        }
    }
    return true;
}

bool CameraPath::Load(Platform& platform, const std::string& path, std::string* error) {
    std::vector<unsigned char> bytes;
    if (!platform.LoadFile(path.c_str(), &bytes)) {
        if (error) *error = "could not read the camera path '" + path + "'";
        return false;
    }
    return Parse(std::string(bytes.begin(), bytes.end()), error);
}

void CameraPath::Sample(float seconds, Camera* camera) const {
    if (camera == nullptr || keys_.empty()) return;

    if (seconds <= keys_.front().time) {
        camera->SetPosition(keys_.front().position);
        camera->LookAt(keys_.front().target);
        camera->SetFovDegrees(keys_.front().fov);
        return;
    }
    if (seconds >= keys_.back().time) {
        camera->SetPosition(keys_.back().position);
        camera->LookAt(keys_.back().target);
        camera->SetFovDegrees(keys_.back().fov);
        return;
    }

    size_t index = 0;
    while (index + 1 < keys_.size() && keys_[index + 1].time < seconds) ++index;

    const CameraKey& a = keys_[index];
    const CameraKey& b = keys_[index + 1];
    const float span = b.time - a.time;
    const float t = span > 1e-6f ? (seconds - a.time) / span : 0.0f;

    const CameraKey& before = keys_[index > 0 ? index - 1 : index];
    const CameraKey& after = keys_[index + 2 < keys_.size() ? index + 2 : index + 1];

    const Vec3 position = CatmullRom(before.position, a.position, b.position, after.position, t);
    const Vec3 target = Lerp(a.target, b.target, Smooth(t));
    const float fovA = a.hasFov ? a.fov : (index > 0 ? keys_[index - 1].fov : a.fov);
    const float fovB = b.hasFov ? b.fov : fovA;

    camera->SetPosition(position);
    camera->LookAt(target);
    camera->SetFovDegrees(Lerp(fovA, fovB, Smooth(t)));
}

} // namespace nawah
