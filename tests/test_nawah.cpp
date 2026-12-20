// Unit tests for the parts of the engine that do not need a GL context: the
// JSON reader, the glTF reader, the scene format, the camera and the camera
// path. They link the real sources; nothing here is a copy of the code.
//
//   bash tests/run_tests.sh --unit
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "asset/Gltf.h"
#include "asset/Json.h"
#include "render/Camera.h"
#include "scene/CameraPath.h"
#include "scene/SceneFile.h"

namespace {

int g_failures = 0;
int g_checks = 0;
const char* g_test = "";

void Test(const char* name) {
    g_test = name;
    std::printf("\n[ %s ]\n", name);
}

void Check(bool ok, const char* what, const char* file, int line) {
    ++g_checks;
    if (ok) {
        std::printf("  ok    %s\n", what);
    } else {
        ++g_failures;
        std::printf("  FAIL  %s  (%s:%d)\n", what, file, line);
    }
}

#define CHECK(cond) Check((cond), #cond, __FILE__, __LINE__)
#define CHECK_MSG(cond, msg) Check((cond), (msg), __FILE__, __LINE__)

std::string Fixtures() {
    const char* dir = std::getenv("NAWAH_FIXTURES");
    return dir != nullptr ? std::string(dir) : std::string("/tmp/nawah-tests");
}

std::vector<unsigned char> ReadFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

bool LoadModel(const std::string& name, nawah::GltfModel* model, std::string* error) {
    const std::string path = Fixtures() + "/" + name;
    std::vector<unsigned char> bytes = ReadFile(path);
    if (bytes.empty()) { *error = "fixture missing: " + path; return false; }
    return model->Load(std::move(bytes), error);
}

bool Contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

// --------------------------------------------------------------------- JSON

void TestJson() {
    Test("json: a plain document parses");
    std::string error;
    {
        nawah::json::Value value = nawah::json::Value::Parse("{\"a\": 1, \"b\": [true, null]}", &error);
        CHECK(error.empty());
        CHECK(value.IsObject());
        CHECK(value.MemberInt("a", -1) == 1);
        const nawah::json::Value* b = value.Find("b");
        CHECK(b != nullptr && b->IsArray() && b->Size() == 2);
        CHECK(value.Find("missing") == nullptr);
    }

    Test("json: trailing characters are rejected");
    {
        error.clear();
        nawah::json::Value::Parse("{} {}", &error);
        CHECK(!error.empty());
        CHECK_MSG(Contains(error, "trailing"), error.c_str());
    }

    Test("json: nesting deeper than the limit is rejected");
    {
        std::string deep(200, '[');
        deep += std::string(200, ']');
        error.clear();
        nawah::json::Value::Parse(deep, &error);
        CHECK(!error.empty());
    }

    Test("json: a valid surrogate pair decodes to one code point");
    {
        error.clear();
        nawah::json::Value value = nawah::json::Value::Parse("{\"a\":\"\\ud83d\\ude00\"}", &error);
        CHECK(error.empty());
        const nawah::json::Value* a = value.Find("a");
        CHECK(a != nullptr && a->String().size() == 4);
        if (a != nullptr && a->String().size() == 4) {
            const unsigned char* s = reinterpret_cast<const unsigned char*>(a->String().data());
            CHECK(s[0] == 0xF0 && s[1] == 0x9F && s[2] == 0x98 && s[3] == 0x80);
        }
    }

    Test("json: a lone surrogate is rejected, not turned into a wrong character");
    {
        error.clear();
        nawah::json::Value::Parse("{\"a\":\"\\ud800\"}", &error);
        CHECK_MSG(!error.empty(), "a high surrogate with no low half must be an error");
    }

    Test("json: a surrogate followed by a non-surrogate escape is rejected");
    {
        error.clear();
        nawah::json::Value::Parse("{\"a\":\"\\ud800\\u0041\"}", &error);
        CHECK(!error.empty());
    }

    Test("json: numbers that are not JSON are rejected");
    {
        const char* bad[] = {"{\"a\":+5}", "{\"a\":1.}", "{\"a\":1e}", "{\"a\":007}", "{\"a\":-}", "{\"a\":.5}"};
        for (const char* text : bad) {
            error.clear();
            nawah::json::Value::Parse(text, &error);
            char message[128];
            std::snprintf(message, sizeof(message), "rejects %s", text);
            CHECK_MSG(!error.empty(), message);
        }
    }

    Test("json: numbers that are JSON still parse");
    {
        const char* good[] = {"{\"a\":0}", "{\"a\":-1}", "{\"a\":1.5}", "{\"a\":1e3}", "{\"a\":-2.5e-2}"};
        for (const char* text : good) {
            error.clear();
            nawah::json::Value value = nawah::json::Value::Parse(text, &error);
            char message[128];
            std::snprintf(message, sizeof(message), "accepts %s", text);
            CHECK_MSG(error.empty(), message);
            (void)value;
        }
    }
}

// --------------------------------------------------------------------- glTF

void TestGltf() {
    std::string error;

    Test("gltf: a valid cube loads with the geometry the file declares");
    {
        nawah::GltfModel model;
        CHECK(LoadModel("cube.glb", &model, &error));
        CHECK(model.VertexCount() == 8);
        CHECK(model.TriangleCount() == 12);
        CHECK(model.Instances().size() == 1);
        const nawah::Vec3 lo = model.BoundsMin(), hi = model.BoundsMax();
        CHECK(std::fabs(lo.x + 0.5f) < 1e-4f && std::fabs(hi.x - 0.5f) < 1e-4f);
    }

    Test("gltf: interleaved data is read with the bufferView's stride");
    {
        nawah::GltfModel model;
        CHECK(LoadModel("interleaved.glb", &model, &error));
        CHECK(model.VertexCount() == 4);
        CHECK(model.TriangleCount() == 2);
        const nawah::Vec3 lo = model.BoundsMin(), hi = model.BoundsMax();
        CHECK(std::fabs(lo.x + 0.5f) < 1e-4f && std::fabs(hi.x - 0.5f) < 1e-4f);
        CHECK(std::fabs(hi.y) < 1e-4f);
    }

    Test("gltf: a root node past the end of the node list is refused");
    {
        nawah::GltfModel model;
        error.clear();
        CHECK(!LoadModel("bad-root.glb", &model, &error));
        CHECK_MSG(Contains(error, "root node"), error.c_str());
    }

    Test("gltf: a bufferView past the binary chunk is refused");
    {
        nawah::GltfModel model;
        error.clear();
        CHECK(!LoadModel("bad-view.glb", &model, &error));
        CHECK_MSG(Contains(error, "runs past"), error.c_str());
    }

    Test("gltf: an image that points past the binary chunk is refused");
    {
        nawah::GltfModel model;
        error.clear();
        CHECK(!LoadModel("bad-image.glb", &model, &error));
        CHECK_MSG(Contains(error, "runs past"), error.c_str());
    }

    Test("gltf: a required extension we implement is accepted");
    {
        nawah::GltfModel model;
        error.clear();
        CHECK(LoadModel("unlit.glb", &model, &error));
        CHECK(!model.Materials().empty() && model.Materials()[0].unlit);
    }

    Test("gltf: a required extension we do not implement is refused by name");
    {
        nawah::GltfModel model;
        error.clear();
        CHECK(!LoadModel("draco.glb", &model, &error));
        CHECK_MSG(Contains(error, "KHR_draco_mesh_compression"), error.c_str());
    }

    Test("gltf: sparse accessors are refused");
    {
        nawah::GltfModel model;
        error.clear();
        CHECK(!LoadModel("sparse.glb", &model, &error));
        CHECK_MSG(Contains(error, "sparse"), error.c_str());
    }

    Test("gltf: a primitive without POSITION is refused");
    {
        nawah::GltfModel model;
        error.clear();
        CHECK(!LoadModel("no-position.glb", &model, &error));
        CHECK_MSG(Contains(error, "POSITION"), error.c_str());
    }

    Test("gltf: a file that is not a GLB is refused, not read");
    {
        nawah::GltfModel model;
        std::vector<unsigned char> junk(64, 0x7F);
        error.clear();
        CHECK(!model.Load(std::move(junk), &error));
        CHECK_MSG(Contains(error, "glTF"), error.c_str());
    }
}

// ------------------------------------------------------------------- scenes

void TestSceneFile() {
    Test("scene: every setting the format documents is read");
    {
        const char* text =
            "# a comment\n"
            "name Dallas City\n"
            "model models/city.glb at 10 0 -5 rot 90 scale 2 tex 2048\n"
            "camera.position 1200 380 1500\n"
            "camera.target 0 60 0\n"
            "camera.fov 55\n"
            "light.direction -0.42 -0.70 -0.58\n"
            "light.intensity 3.2\n"
            "sky.fog 0.00005\n"
            "water.level 1.5\n"
            "material.detail asphalt 7.0 0.45\n"
            "lod.near 6\n"
            "script scenes/orbit.lua\n";
        nawah::SceneDescription scene;
        std::string error;
        CHECK(nawah::ParseSceneText(text, &scene, &error));
        CHECK_MSG(error.empty(), error.c_str());
        CHECK(scene.name == "Dallas City");
        CHECK(scene.models.size() == 1);
        if (!scene.models.empty()) {
            CHECK(scene.models[0].path == "models/city.glb");
            CHECK(std::fabs(scene.models[0].position.x - 10.0f) < 1e-4f);
            CHECK(std::fabs(scene.models[0].rotationYDegrees - 90.0f) < 1e-4f);
            CHECK(std::fabs(scene.models[0].scale - 2.0f) < 1e-4f);
            CHECK(scene.models[0].maxTextureSize == 2048);
        }
        CHECK(scene.hasCamera);
        CHECK(scene.hasWater);
        CHECK(scene.hasMaterialDetail);
        CHECK(scene.scriptPath == "scenes/orbit.lua");
    }

    Test("scene: an unknown key is an error, with its line number");
    {
        nawah::SceneDescription scene;
        std::string error;
        CHECK(!nawah::ParseSceneText("model a.glb\ncamra.position 1 2 3\n", &scene, &error));
        CHECK_MSG(Contains(error, "line 2"), error.c_str());
        CHECK_MSG(Contains(error, "unknown key"), error.c_str());
    }

    Test("scene: a value that cannot be read is an error");
    {
        nawah::SceneDescription scene;
        std::string error;
        CHECK(!nawah::ParseSceneText("model a.glb\ncamera.fov wide\n", &scene, &error));
        CHECK_MSG(Contains(error, "could not read"), error.c_str());
    }

    Test("scene: a scene with no model is an error");
    {
        nawah::SceneDescription scene;
        std::string error;
        CHECK(!nawah::ParseSceneText("name empty\n", &scene, &error));
        CHECK_MSG(Contains(error, "model"), error.c_str());
    }
}

// ------------------------------------------------------------------ camera

bool Finite(const nawah::Mat4& m) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m.m[i])) return false;
    }
    return true;
}

float Determinant3(const nawah::Mat4& m) {
    return m.m[0] * (m.m[5] * m.m[10] - m.m[9] * m.m[6])
         - m.m[4] * (m.m[1] * m.m[10] - m.m[9] * m.m[2])
         + m.m[8] * (m.m[1] * m.m[6] - m.m[5] * m.m[2]);
}

void TestCamera() {
    Test("camera: LookAt points the camera at the target");
    {
        nawah::Camera camera;
        camera.SetPosition(nawah::Vec3(0.0f, 0.0f, 5.0f));
        camera.LookAt(nawah::Vec3(0.0f, 0.0f, 0.0f));
        const nawah::Vec3 forward = camera.Forward();
        CHECK(std::fabs(forward.z + 1.0f) < 1e-3f);
        CHECK(Finite(camera.View()));
    }

    Test("camera: LookAt at its own position leaves a usable view matrix");
    {
        nawah::Camera camera;
        camera.SetPosition(nawah::Vec3(3.0f, 4.0f, 5.0f));
        camera.LookAt(nawah::Vec3(3.0f, 4.0f, 5.0f));
        const nawah::Mat4 view = camera.View();
        CHECK_MSG(Finite(view), "no NaN in the view matrix");
        CHECK_MSG(std::fabs(Determinant3(view)) > 1e-6f, "the view matrix is still invertible");
    }

    Test("camera: pitch is clamped short of straight up and down");
    {
        nawah::Camera camera;
        camera.ApplyLook(0.0f, -100000.0f);
        CHECK(camera.Forward().y < 0.9999f);
        camera.ApplyLook(0.0f, 200000.0f);
        CHECK(camera.Forward().y > -0.9999f);
    }

    Test("camera: the projection stays finite at a zero aspect");
    {
        nawah::Camera camera;
        camera.SetAspect(0.0f);
        CHECK(Finite(camera.Projection()));
    }
}

void TestCameraPath() {
    Test("path: keyframes are sampled between the two that bracket the time");
    {
        nawah::CameraPath path;
        std::string error;
        CHECK(path.Parse("0 0 10 0 0 0 0 55\n5 10 10 0 0 0 0 55\n10 20 10 0 0 0 0 55\n", &error));
        CHECK_MSG(error.empty(), error.c_str());
        nawah::Camera camera;
        path.Sample(5.0f, &camera);
        const nawah::Vec3 p = camera.Position();
        CHECK(std::fabs(p.x - 10.0f) < 0.6f);
        path.Sample(-1.0f, &camera);
        CHECK(std::fabs(camera.Position().x) < 1e-3f);
        path.Sample(100.0f, &camera);
        CHECK(std::fabs(camera.Position().x - 20.0f) < 1e-3f);
    }

    Test("path: times that do not increase are an error");
    {
        nawah::CameraPath path;
        std::string error;
        CHECK(!path.Parse("0 0 0 0 0 0 0\n0 1 1 1 0 0 0\n", &error));
        CHECK(!error.empty());
    }

    Test("path: a single keyframe is not a path");
    {
        nawah::CameraPath path;
        std::string error;
        CHECK(!path.Parse("0 0 0 0 0 0 0\n", &error));
        CHECK(!error.empty());
    }
}

} // namespace

int main() {
    TestJson();
    TestGltf();
    TestSceneFile();
    TestCamera();
    TestCameraPath();
    std::printf("\n%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
