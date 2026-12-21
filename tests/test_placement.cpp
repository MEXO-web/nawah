// The tests a person would have written after the night we had: every one of
// these calls the engine's own function, not a copy of it. If the function is
// changed so the fault comes back, the test fails.

#include <cstdio>
#include <string>
#include <vector>

#include "place/Placer.h"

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

nawah::PlacementRequest Place(const std::string& path) {
    nawah::PlacementRequest request;
    request.action = 1;
    request.path = path;
    return request;
}

// Two clicks inside one frame both land. The queue held them; the loop that
// drains it is what used to take one per frame and leave the other behind.
void DroppedClick() {
    std::printf("a click is not dropped when two arrive in one frame\n");
    nawah::PlacementQueue queue;
    queue.Push(Place("scenes/city/road-20.glb"));
    queue.Push(Place("scenes/city/pavement-20.glb"));

    std::vector<std::string> applied;
    const int count = nawah::ApplyAll(queue, [&](const nawah::PlacementRequest& request) {
        applied.push_back(request.path);
        return true;
    });

    Check(count == 2, "both requests were applied in one frame");
    Check(applied.size() == 2, "both pieces reached the placer");
    Check(!applied.empty() && applied[0] == "scenes/city/road-20.glb",
          "the first click landed first, in order");
    Check(!applied.empty() && applied.size() > 1 && applied[1] == "scenes/city/pavement-20.glb",
          "the second click landed too");
    Check(queue.Empty(), "the queue is empty afterwards");
}

// The next piece goes somewhere new. A cursor that reads zero after a turned
// building puts the second piece exactly on the first, which is what a click
// that seems to do nothing looks like.
void CursorAfterATurnedBuilding() {
    std::printf("the cursor moves after a turned building\n");
    float x = 0.0f;
    float z = 0.0f;

    // Camera facing +z, a road tile 4 m across and 20 m long: the cursor steps a
    // whole tile along the way the camera faces.
    nawah::CursorAdvance(0.0f, 1.0f, 4.0f, 20.0f, &x, &z);
    Check(z > 19.0f && z < 21.0f, "a 20 m piece moves the cursor 20 m along +z");
    Check(x == 0.0f, "and not sideways");

    // A building turned to face the road: its long side now runs along x, and the
    // camera is facing +x. The step follows the axis, not the piece's own width.
    x = 0.0f;
    z = 0.0f;
    nawah::CursorAdvance(1.0f, 0.0f, 12.0f, 8.0f, &x, &z);
    Check(x > 11.0f && x < 13.0f, "a turned building moves the cursor along the axis faced");
    Check(z == 0.0f, "and not on the other axis");

    // Facing the other way steps backwards, so a street built behind you grows.
    x = 0.0f;
    z = 0.0f;
    nawah::CursorAdvance(0.0f, -1.0f, 4.0f, 20.0f, &x, &z);
    Check(z < -19.0f, "facing -z steps the cursor -20 m");

    // A thin piece still moves the cursor: half a metre, never nothing.
    x = 0.0f;
    z = 0.0f;
    nawah::CursorAdvance(0.0f, 1.0f, 0.2f, 0.2f, &x, &z);
    Check(z > 0.0f, "a piece with no length still moves the cursor");
}

// A page that builds keeps the camera. The scene's own camera path is a
// showcase; it takes the camera away from the piece just placed.
void TheCameraPathDoesNotOwnTheCamera() {
    std::printf("the camera path does not own the camera while building\n");
    Check(!nawah::CameraPathOwns(true), "a page that builds keeps the camera");
    Check(nawah::CameraPathOwns(false), "a scene that only plays still runs its path");
}

// A road tile is 4 m across and 20 m long. Treated as a building it is marched
// to the building line and turned side on, which leaves a slab lying beside a
// house instead of a lane in front of it.
void RoadIsNotABuilding() {
    std::printf("a road tile is not a building\n");
    Check(!nawah::IsBuilding(4.0f, 20.0f), "a 4 m by 20 m road tile stays in the lane");
    Check(!nawah::IsBuilding(20.0f, 4.0f), "and the same tile turned the other way");
    Check(!nawah::IsBuilding(2.0f, 1.8f), "a car is not a building");
    Check(!nawah::IsBuilding(0.4f, 6.0f), "a lamp post is not a building");
    Check(nawah::IsBuilding(12.0f, 8.0f), "a house is a building");
    Check(nawah::IsBuilding(8.0f, 12.0f), "and the same house turned");
}

// A click asked twice is one piece. The page asks again when a slow frame has
// not applied the request, and both asks used to land.
void AClickAskedTwice() {
    std::printf("a click asked twice places one piece\n");
    nawah::RequestIds ids;
    Check(ids.FirstSight(7), "the first ask is taken");
    Check(!ids.FirstSight(7), "the repeat of that click is refused");
    Check(ids.FirstSight(8), "the next click is a different click");
    Check(!ids.FirstSight(8), "and its repeat is refused too");
    Check(ids.FirstSight(0), "a request with no id is always taken");
    Check(ids.FirstSight(0), "even twice, because there is nothing to compare");
}

} // namespace

int main() {
    DroppedClick();
    CursorAfterATurnedBuilding();
    TheCameraPathDoesNotOwnTheCamera();
    RoadIsNotABuilding();
    AClickAskedTwice();
    if (g_failures == 0) {
        std::printf("all placement tests passed\n");
        return 0;
    }
    std::printf("%d placement test(s) failed\n", g_failures);
    return 1;
}
