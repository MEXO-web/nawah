#include "SceneFile.h"
#include <cmath>

#include <cstdlib>
#include <sstream>

#include "../platform/Platform.h"

namespace nawah {

namespace {

bool ReadVec3(std::istringstream& line, Vec3* out) {
    return static_cast<bool>(line >> out->x >> out->y >> out->z);
}

} // namespace

bool ParseSceneText(const std::string& text, SceneDescription* out, std::string* error) {
    std::istringstream stream(text);
    std::string raw;
    int lineNumber = 0;

    while (std::getline(stream, raw)) {
        ++lineNumber;
        const size_t comment = raw.find('#');
        if (comment != std::string::npos) raw = raw.substr(0, comment);

        std::istringstream line(raw);
        std::string key;
        if (!(line >> key)) continue;

        bool ok = true;
        if (key == "name") {
            std::getline(line, out->name);
            while (!out->name.empty() && (out->name.front() == ' ' || out->name.front() == '\t')) out->name.erase(out->name.begin());
        } else if (key == "model") {
            ModelPlacement placement;
            line >> placement.path;
            ok = !placement.path.empty();
            // Optional instance transform: at x y z, rot degrees, scale s.
            std::string word;
            while (ok && (line >> word)) {
                if (word == "at") {
                    ok = ReadVec3(line, &placement.position);
                } else if (word == "rot") {
                    ok = static_cast<bool>(line >> placement.rotationYDegrees);
                } else if (word == "scale") {
                    // A scale that is not a finite positive number is not a
                    // transform, it is a file that will draw nothing and say
                    // nothing: 1e400 arrives as infinity and s:-5 mirrors the
                    // piece through itself. Read into a double first, because a
                    // value too large for the stream fails the read itself and
                    // the generic "could not read the value" would hide which
                    // setting was wrong.
                    double rawScale = 0.0;
                    ok = static_cast<bool>(line >> rawScale);
                    if (!ok || !std::isfinite(rawScale) || rawScale <= 0.0) {
                        if (error) {
                            *error = "line " + std::to_string(lineNumber) +
                                     ": scale must be a finite number above zero";
                        }
                        return false;
                    }
                    placement.scale = static_cast<float>(rawScale);
                } else if (word == "tex") {
                    ok = static_cast<bool>(line >> placement.maxTextureSize);
                } else if (word == "name") {
                    ok = static_cast<bool>(line >> placement.name);
                } else if (word == "mode") {
                    ok = static_cast<bool>(line >> placement.mode);
                } else {
                    ok = false;
                }
            }
            if (ok && placement.mode != "solid" && placement.mode != "ghost" &&
                placement.mode != "physical") {
                if (error) {
                    *error = "model '" + placement.path + "' has mode '" + placement.mode +
                             "', which is not solid, ghost or physical";
                }
                ok = false;
            }
            if (ok) out->models.push_back(placement);
        } else if (key == "environment.intensity") {
            ok = static_cast<bool>(line >> out->environmentIntensity);
        } else if (key == "script") {
            line >> out->scriptPath;
            ok = !out->scriptPath.empty();
        } else if (key == "environment") {
            line >> out->environmentPath;
            ok = !out->environmentPath.empty();
        } else if (key == "path") {
            line >> out->pathPath;
            ok = !out->pathPath.empty();
        } else if (key == "camera.position") {
            ok = ReadVec3(line, &out->cameraPosition);
            out->hasCamera = true;
        } else if (key == "camera.target") {
            ok = ReadVec3(line, &out->cameraTarget);
            out->hasCamera = true;
        } else if (key == "camera.fov") {
            ok = static_cast<bool>(line >> out->cameraFovDegrees);
        } else if (key == "texture.maxSize") {
            ok = static_cast<bool>(line >> out->maxTextureSize);
        } else if (key == "material.detail") {
            ok = static_cast<bool>(line >> out->materialDetailName >> out->materialDetailRepeat >> out->materialDetailRotation);
            if (ok) out->hasMaterialDetail = true;
        } else if (key == "material.tint") {
            ok = ReadVec3(line, &out->materialTint);
        } else if (key == "material.roughnessFloor") {
            ok = static_cast<bool>(line >> out->materialRoughnessFloor);
        } else if (key == "material.coat") {
            std::string names;
            ok = static_cast<bool>(line >> names);
            if (ok) out->materialCoatNames = names;
        } else if (key == "material.wet") {
            std::string names;
            ok = static_cast<bool>(line >> names);
            if (ok) out->materialWetNames = names;
        } else if (key == "material.wetness") {
            ok = static_cast<bool>(line >> out->materialWetness);
            if (ok && (out->materialWetness < 0.0f || out->materialWetness > 1.0f)) {
                if (error != nullptr) *error = "material.wetness must be between 0 and 1";
                return false;
            }
        } else if (key == "water.level") {
            ok = static_cast<bool>(line >> out->waterLevel);
            if (ok) out->hasWater = true;
        } else if (key == "water.size") {
            ok = static_cast<bool>(line >> out->waterSize);
        } else if (key == "water.waveStrength") {
            ok = static_cast<bool>(line >> out->waterWaveStrength);
        } else if (key == "water.speed") {
            ok = static_cast<bool>(line >> out->waterSpeed);
        } else if (key == "lod.near") {
            ok = static_cast<bool>(line >> out->lodNearScale);
        } else if (key == "lod.far") {
            ok = static_cast<bool>(line >> out->lodFarScale);
        } else if (key == "light.direction") {
            ok = ReadVec3(line, &out->light.direction);
        } else if (key == "light.color") {
            ok = ReadVec3(line, &out->light.color);
        } else if (key == "light.intensity") {
            ok = static_cast<bool>(line >> out->light.intensity);
        } else if (key == "sky.zenith") {
            ok = ReadVec3(line, &out->sky.zenith);
        } else if (key == "sky.horizon") {
            ok = ReadVec3(line, &out->sky.horizon);
        } else if (key == "sky.ground") {
            ok = ReadVec3(line, &out->sky.ground);
        } else if (key == "sky.fog") {
            ok = static_cast<bool>(line >> out->sky.fogDensity);
        } else if (key == "sky.ambient") {
            ok = static_cast<bool>(line >> out->sky.ambient);
            if (ok && (out->sky.ambient < 0.0f || out->sky.ambient > 1.0f)) {
                if (error) {
                    *error = "line " + std::to_string(lineNumber) +
                             ": sky.ambient is a fraction of the sky colour, between 0 and 1";
                }
                ok = false;
            }
        } else if (key == "sky.envvisible") {
            int v = 1;
            ok = static_cast<bool>(line >> v);
            out->sky.envVisible = v != 0;
        } else {
            if (error) *error = "line " + std::to_string(lineNumber) + ": unknown key '" + key + "'";
            return false;
        }

        if (!ok) {
            if (error) *error = "line " + std::to_string(lineNumber) + ": could not read the value of '" + key + "'";
            return false;
        }
    }

    if (out->models.empty()) {
        if (error) *error = "the scene does not name a model";
        return false;
    }
    return true;
}

bool LoadSceneFile(Platform& platform, const std::string& path, SceneDescription* out, std::string* error) {
    std::vector<unsigned char> bytes;
    if (!platform.LoadFile(path.c_str(), &bytes)) {
        if (error) *error = "could not read the scene file '" + path + "'";
        return false;
    }
    const std::string text(bytes.begin(), bytes.end());
    return ParseSceneText(text, out, error);
}

} // namespace nawah
