// The scene's own text format: what it accepts and what it refuses. Every test
// calls ParseSceneText or LoadSceneFile, the same functions the engine calls, so
// a rule that is removed here fails here rather than in a street nobody can open.

#include <cstdio>
#include <string>
#include <vector>

#include "platform/Platform.h"
#include "scene/SceneFile.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* what) {
    if (condition) {
        std::printf("  ok    %s\n", what);
        return;
    }
    std::printf("  FAIL  %s\n", what);
    ++g_failures;
}

// A platform that serves one file from memory: reading a scene is a file read,
// and this is the smallest thing that can answer one.
class OneFilePlatform : public nawah::Platform {
public:
    std::string bytes;
    bool Init() override { return true; }
    void Shutdown() override {}
    bool PumpEvents() override { return true; }
    void SwapBuffers() override {}
    int Width() const override { return 0; }
    int Height() const override { return 0; }
    double TimeSeconds() const override { return 0.0; }
    bool LoadFile(const char* path, std::vector<unsigned char>* out) override {
        (void)path;
        if (bytes.empty()) return false;
        out->assign(bytes.begin(), bytes.end());
        return true;
    }
};

std::string SceneWith(const std::string& modelLine) {
    return "name test\n" + modelLine + "\n";
}

// A scale is a size. A negative one mirrors the piece through itself and an
// infinite one draws nothing anywhere; both are files that look fine and open
// broken, so both are refused where the line number is still known.
void NegativeScaleIsRefused() {
    std::printf("a negative scale is refused, with its line\n");
    nawah::SceneDescription scene;
    std::string error;
    const bool ok = nawah::ParseSceneText(
        SceneWith("model scenes/city/road-20.glb at 0 0 0 scale -5"), &scene, &error);
    Check(!ok, "s:-5 does not load");
    Check(error.find("line 2") != std::string::npos, "the error names the line");
    Check(error.find("scale") != std::string::npos, "and the setting");
}

void InfiniteScaleIsRefused() {
    std::printf("a scale that is not a finite number is refused\n");
    nawah::SceneDescription scene;
    std::string error;
    const bool ok = nawah::ParseSceneText(
        SceneWith("model scenes/city/road-20.glb at 0 0 0 scale 1e400"), &scene, &error);
    Check(!ok, "1e400 does not load");
    Check(error.find("scale") != std::string::npos, "and it says which setting");
}

void ZeroScaleIsRefused() {
    std::printf("a zero scale is refused\n");
    nawah::SceneDescription scene;
    std::string error;
    Check(!nawah::ParseSceneText(
              SceneWith("model scenes/city/road-20.glb at 0 0 0 scale 0"), &scene, &error),
          "s:0 does not load");
}

void OrdinaryScaleStillLoads() {
    std::printf("an ordinary scale still loads\n");
    nawah::SceneDescription scene;
    std::string error;
    const bool ok = nawah::ParseSceneText(
        SceneWith("model scenes/city/road-20.glb at 1 0 -2 scale 0.5"), &scene, &error);
    Check(ok, "scale 0.5 loads");
    Check(scene.models.size() == 1, "and the model is there");
    Check(scene.models.size() == 1 && scene.models[0].scale > 0.49f && scene.models[0].scale < 0.51f,
          "with the size it was given");
}

// The long path: a deep folder tree is a legal path, and the reader must carry
// it whole rather than truncating it into a file that does not exist.
void LongPathSurvivesTheRead() {
    std::printf("a 600 character path is read whole\n");
    std::string deep = "scenes/";
    while (deep.size() < 600) deep += "a-very-long-folder-name/";
    const std::string path = deep + "road.glb";
    Check(path.size() >= 600, "the path really is 600 characters or more");

    OneFilePlatform platform;
    platform.bytes = SceneWith("model " + path + " at 0 0 0");
    nawah::SceneDescription scene;
    std::string error;
    const bool ok = nawah::LoadSceneFile(platform, "scenes/test.nawah", &scene, &error);
    Check(ok, "the scene loads through the file path");
    Check(scene.models.size() == 1, "with one model");
    Check(scene.models.size() == 1 && scene.models[0].path == path,
          "and the path arrives whole, not truncated");
}

// A file with no model line is not a street, and saying so is the difference
// between an empty viewport and a person knowing what happened.
void EmptySceneIsRefused() {
    std::printf("a scene with no model is refused\n");
    nawah::SceneDescription scene;
    std::string error;
    Check(!nawah::ParseSceneText("name nothing\n", &scene, &error), "no model, no scene");
    Check(!error.empty(), "and it says why");
}

// A wet road is a scene setting, not a texture: the puddle mask is procedural.
// What this pins is that the number survives the read and that a number outside
// 0..1 is refused where the line is still known, so a scene cannot ask for
// "twice as wet" and silently get something else.
void WetnessIsRead() {
    std::printf("material.wetness is read and bounded\n");
    nawah::SceneDescription scene;
    std::string error;
    const bool ok = nawah::ParseSceneText(
        SceneWith("model scenes/city/road-20.glb at 0 0 0") + "material.wetness 0.85\n", &scene, &error);
    Check(ok, "a scene with a wetness loads");
    Check(scene.materialWetness > 0.84f && scene.materialWetness < 0.86f, "and keeps the number");

    nawah::SceneDescription dry;
    std::string dryError;
    Check(nawah::ParseSceneText(SceneWith("model scenes/city/road-20.glb at 0 0 0"), &dry, &dryError),
          "a scene that says nothing about water still loads");
    Check(dry.materialWetness == 0.0f, "and is dry");

    nawah::SceneDescription tooWet;
    std::string wetError;
    Check(!nawah::ParseSceneText(
              SceneWith("model scenes/city/road-20.glb at 0 0 0") + "material.wetness 2.5\n", &tooWet, &wetError),
          "a wetness above 1 is refused");
    Check(wetError.find("material.wetness") != std::string::npos, "and it names the setting");
}

} // namespace

int main() {
    NegativeScaleIsRefused();
    InfiniteScaleIsRefused();
    ZeroScaleIsRefused();
    OrdinaryScaleStillLoads();
    LongPathSurvivesTheRead();
    EmptySceneIsRefused();
    WetnessIsRead();
    if (g_failures == 0) {
        std::printf("\nall scene file tests passed\n");
        return 0;
    }
    std::printf("\n%d scene file test(s) failed\n", g_failures);
    return 1;
}
