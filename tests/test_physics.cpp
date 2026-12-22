// The collision world, called directly. No window, no GL, no scene file: this is
// the physical mode's promise tested as a fact - a piece that falls, lands, and
// moves when something pushes it.
//
// The numbers here are the ones a person would notice: a one metre crate lands
// with its centre half a metre above the ground, not inside it and not floating.
#include <cmath>
#include <cstdio>
#include <string>

#include "physics/PhysicsWorld.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* what, int line) {
    if (condition) return;
    std::fprintf(stderr, "FAIL test_physics.cpp:%d: %s\n", line, what);
    ++g_failures;
}

#define CHECK(cond) Check((cond), #cond, __LINE__)

const float kFrame = 1.0f / 60.0f;

void Run(nawah::PhysicsWorld& world, int frames) {
    for (int i = 0; i < frames; ++i) world.Step(kFrame);
}

}  // namespace

int main() {
    nawah::PhysicsWorld world;
    std::string error;
    if (!world.Init(&error)) {
        std::fprintf(stderr, "physics world did not start: %s\n", error.c_str());
        return 1;
    }

    world.AddGround(0.0f);

    // A crate dropped from five metres. Four seconds is more than the 0.9 s it
    // takes to fall, so it has come to rest by the time it is read.
    const int crate = world.AddDynamicBox(nawah::Vec3(-0.5f, 5.0f, -0.5f), nawah::Vec3(0.5f, 6.0f, 0.5f), 0.0f);
    CHECK(crate >= 0);
    Run(world, 240);

    nawah::PhysicsBodyInfo info;
    CHECK(world.BodyInfo(crate, &info));
    std::printf("crate at rest: x %.3f y %.3f z %.3f\n", static_cast<double>(info.position.x),
                static_cast<double>(info.position.y), static_cast<double>(info.position.z));
    CHECK(std::fabs(info.position.y - 0.5f) < 0.06f);   // resting on the ground, upright
    CHECK(std::fabs(info.position.x) < 0.05f);          // it fell straight down
    CHECK(std::fabs(info.position.z) < 0.05f);

    // A push moves it, and it stops again rather than sliding forever.
    const float beforeX = info.position.x;
    world.Push(crate, nawah::Vec3(260.0f, 0.0f, 0.0f));
    Run(world, 120);
    CHECK(world.BodyInfo(crate, &info));
    std::printf("after push: x %.3f y %.3f\n", static_cast<double>(info.position.x),
                static_cast<double>(info.position.y));
    CHECK(info.position.x > beforeX + 0.05f);
    CHECK(std::fabs(info.position.y - 0.5f) < 0.08f);   // still on the ground, not launched

    // A crate on a solid bench rests on the bench, not on the ground under it.
    const int bench = world.AddStaticBox(nawah::Vec3(3.0f, 0.0f, -0.5f), nawah::Vec3(4.0f, 1.0f, 0.5f));
    CHECK(bench >= 0);
    const int onBench = world.AddDynamicBox(nawah::Vec3(3.2f, 2.0f, -0.3f), nawah::Vec3(3.8f, 2.6f, 0.3f), 0.0f);
    CHECK(onBench >= 0);
    Run(world, 240);
    CHECK(world.BodyInfo(onBench, &info));
    std::printf("on the bench: y %.3f\n", static_cast<double>(info.position.y));
    CHECK(std::fabs(info.position.y - 1.3f) < 0.08f);   // bench top at 1.0, half height 0.3

    // A turned crate keeps its yaw and still lands flat.
    const int turned = world.AddDynamicBox(nawah::Vec3(-6.5f, 3.0f, -6.5f), nawah::Vec3(-5.5f, 4.0f, -5.5f),
                                           0.7853981f);
    CHECK(turned >= 0);
    Run(world, 240);
    CHECK(world.BodyInfo(turned, &info));
    std::printf("turned crate: y %.3f yaw %.3f\n", static_cast<double>(info.position.y),
                static_cast<double>(info.yaw));
    CHECK(std::fabs(info.position.y - 0.5f) < 0.06f);
    CHECK(std::fabs(std::fabs(info.yaw) - 0.7853981f) < 0.05f);

    // A body that does not exist answers false rather than reading rubbish.
    CHECK(!world.BodyInfo(999, &info));
    CHECK(world.BodyCount() >= 5);

    // The same seconds give the same fall whatever the frame rate: one call of a
    // quarter second and fifteen calls of a sixtieth land in the same place.
    nawah::PhysicsWorld coarse;
    nawah::PhysicsWorld fine;
    CHECK(coarse.Init(&error));
    CHECK(fine.Init(&error));
    coarse.AddGround(0.0f);
    fine.AddGround(0.0f);
    const int a = coarse.AddDynamicBox(nawah::Vec3(-0.5f, 5.0f, -0.5f), nawah::Vec3(0.5f, 6.0f, 0.5f), 0.0f);
    const int b = fine.AddDynamicBox(nawah::Vec3(-0.5f, 5.0f, -0.5f), nawah::Vec3(0.5f, 6.0f, 0.5f), 0.0f);
    coarse.Step(0.25f);
    Run(fine, 15);
    nawah::PhysicsBodyInfo left, right;
    CHECK(coarse.BodyInfo(a, &left));
    CHECK(fine.BodyInfo(b, &right));
    std::printf("frame rate: one call y %.4f, 15 calls y %.4f\n", static_cast<double>(left.position.y),
                static_cast<double>(right.position.y));
    CHECK(std::fabs(left.position.y - right.position.y) < 0.002f);

    // A two second hitch must not become a two second fall: one frame may replay
    // at most a quarter of a second, so a stalled phone does not drop a piece
    // through the ground on resume.
    const int stalled = coarse.AddDynamicBox(nawah::Vec3(2.5f, 5.0f, -0.5f), nawah::Vec3(3.5f, 6.0f, 0.5f), 0.0f);
    CHECK(stalled >= 0);
    nawah::PhysicsBodyInfo beforeHitch;
    CHECK(coarse.BodyInfo(stalled, &beforeHitch));
    coarse.Step(2.0f);
    nawah::PhysicsBodyInfo afterHitch;
    CHECK(coarse.BodyInfo(stalled, &afterHitch));
    const float fell = beforeHitch.position.y - afterHitch.position.y;
    std::printf("two second hitch: fell %.4f m\n", static_cast<double>(fell));
    CHECK(fell < 0.35f);

    if (g_failures != 0) {
        std::fprintf(stderr, "%d physics checks failed\n", g_failures);
        return 1;
    }
    std::printf("physics: all checks passed\n");
    return 0;
}
