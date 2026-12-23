#include "PieceCatalogue.h"

namespace nawah {
namespace {

const PieceKind kKinds[] = {
    { "طريق", "scenes/city/road-20.glb" },
    { "رصيف", "scenes/city/pavement-20.glb" },
    { "خط طريق", "scenes/street/markings-centre-20.glb" },
    { "مبنى", "../nawah-store/models/poly-farmhouse.glb" },
    { "عمود نور", "scenes/street/lamp-american.glb" },
    // Two pieces that are not kit models. A box with no authored material turns
    // the catalogue from a diorama kit into something a wall or a slab or a step
    // can be built from, and a car body with no authored colour can be made any
    // colour instead of coming back as whatever the kit decided.
    // The traffic cars the people branch brought in. They are small on purpose:
    // 464 vertices and 116 triangles each, one mesh, no texture, no glass, and
    // no separate wheels to turn. They are traffic, not a hero vehicle.
    { "سيارة أ", "scenes/player/car-a.glb" },
    { "سيارة ب", "scenes/player/car-b.glb" },
    { "سيارة ج", "scenes/player/car-c.glb" },
    { "صندوق", "scenes/city/box.glb" },
    { "سيارة محايدة", "scenes/city/car-neutral.glb" },
};

} // namespace

int PieceKindCount() {
    return static_cast<int>(sizeof(kKinds) / sizeof(kKinds[0]));
}

const PieceKind& PieceKindAt(int index) {
    static const PieceKind kEmpty{"", ""};
    if (index < 0 || index >= PieceKindCount()) return kEmpty;
    return kKinds[index];
}

std::string PieceNameForPath(const std::string& path) {
    for (int i = 0; i < PieceKindCount(); ++i) {
        if (path == kKinds[i].path) return kKinds[i].label;
    }
    const size_t slash = path.find_last_of('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos && dot > 0) name = name.substr(0, dot);
    return name;
}

} // namespace nawah
