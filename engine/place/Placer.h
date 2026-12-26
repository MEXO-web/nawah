#pragma once

// The parts of placing a piece that are decisions rather than drawing: what is
// waiting to be placed, where the next one goes, and what counts as a building.
// They live here, apart from the frame loop, so a test can call them.

#include <cstddef>
#include <deque>
#include <functional>
#include <string>

namespace nawah {

struct PlacementRequest {
    int action = 0;        // 0 none, 1 place, 2 nudge, 3 turn, 4 drag, 5 place exactly
    std::string path;
    std::string mode;
    double a = 0.0;
    double b = 0.0;
    double c = 0.0;
    double d = 0.0;
    // A fifth number, for the requests that carry more than four: setting a
    // piece's transform is index, x, z, turn and scale.
    double e = 0.0;
    // A sixth: the height. A piece has a Y of its own now - a fallen crate is
    // saved where it landed - so a placement and a transform both carry one.
    double f = 0.0;
    // Which street this placement was asked for, and which request it is. A
    // clear between the ask and the frame that applies it makes the request
    // stale: it belongs to a street that is gone, and applying it drops one of
    // the new street's pieces into the old one's place. The id is how the page
    // learns that this particular piece landed, rather than that something did.
    int gen = 0;
    int id = 0;
    // A placement can carry the piece's state as well as its transform: a street
    // read from a file puts back the pieces that were switched off, hidden,
    // coloured or layered. The node does not exist until the frame applies the
    // request, so the state has to travel with it.
    // Which piece of a street file this placement came from, or -1 when it came
    // from a person. A model that will not load moves every index after it, so
    // the file's own numbering is the only one that survives to the end of a
    // load, when the parent links are hung on the nodes the pieces landed in.
    int pieceIndex = -1;
    bool hasState = false;
    bool stateActive = true;
    bool stateVisible = true;
    std::string stateColour;
    int stateLayer = 0;
};

// Placements queue up: at a slow frame rate two clicks can arrive inside one
// frame, and a single slot would drop the first one. Nudges, turns and drags
// keep the single slot, because for those the latest one is the right one.
class PlacementQueue {
public:
    void Push(const PlacementRequest& request);
    bool Pop(PlacementRequest* out);
    bool Empty() const;
    std::size_t Size() const;

private:
    std::deque<PlacementRequest> items_;
};

// Apply every request that is waiting, not one per frame. One per frame is the
// dropped click: a second click inside the same frame sat in the queue while
// the frame moved on, and the person watched their piece not appear. Returns
// how many were applied.
int ApplyAll(PlacementQueue& queue, const std::function<bool(const PlacementRequest&)>& apply);

// How far the cursor moves after the piece just placed: along the axis the
// camera faces, by the piece's own length. A cursor that reads zero after a
// turned building puts the next piece on top of the first one, which is what a
// second click landing in the same spot looks like.
void CursorAdvance(float forwardX, float forwardZ, float sizeX, float sizeZ,
                   float* outX, float* outZ);

// A building is deep as well as wide. Measured on the widest side alone, a road
// tile - 4 m across and 20 m long - counts as a building and gets marched to
// the building line, which leaves a slab lying beside a house instead of a lane
// in front of it. The narrow side is what tells a building from a strip of road.
bool IsBuilding(float sizeX, float sizeZ);

// A click that arrives twice. The page asks again when a slow frame has not
// applied the request yet, and without an identity both asks land: two pieces
// where the person placed one. A click carries its own id, every retry of that
// click carries the same id, and an id already seen is a repeat, not a click.
class RequestIds {
public:
    bool FirstSight(int id);

private:
    static const int kSlots = 64;
    int ids_[kSlots] = {0};
    int next_ = 0;
};

// The scene's camera path is a showcase: it walks the camera on its own and
// takes it away from the piece just placed, leaving WASD doing nothing. A page
// that builds turns it off and keeps the camera.
bool CameraPathOwns(bool builderPageOpen);

} // namespace nawah
