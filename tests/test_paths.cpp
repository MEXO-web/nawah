// The texture path rule, on its own.
//
// A .glb may name a texture with ".." in it, and our library models do. What the
// rule has to keep is containment: the path may climb to the project root and
// descend anywhere inside it, and never step above the root. These cases are the
// ones that decide whether a real scene loads or silently loses its facades.
#include <cstdio>
#include <string>

#include "asset/Gltf.h"

namespace {

int failures = 0;

void Check(const char* what, const std::string& base, const std::string& uri,
           bool expectOk, const std::string& expectPath) {
    std::string out;
    const bool ok = nawah::ResolveAssetPath(base, uri, &out);
    const bool pathOk = !expectOk || out == expectPath;
    if (ok != expectOk || !pathOk) {
        std::printf("FAIL %s: base='%s' uri='%s' -> ok=%d path='%s' (wanted ok=%d path='%s')\n",
                    what, base.c_str(), uri.c_str(), ok ? 1 : 0, out.c_str(),
                    expectOk ? 1 : 0, expectPath.c_str());
        ++failures;
    }
}

}  // namespace

int main() {
    // The library models: a texture four levels away, still inside the project.
    Check("library texture", "scenes/street/", "../../Assets/Library/Textures/Asphalt/Asphalt022/albedo.png",
          true, "Assets/Library/Textures/Asphalt/Asphalt022/albedo.png");
    // A sibling folder, the ordinary exporter shape.
    Check("sibling", "scenes/packed/models/", "../textures/brick.png", true, "scenes/packed/textures/brick.png");
    // Beside the model.
    Check("beside", "scenes/", "floor-grid.png", true, "scenes/floor-grid.png");
    // No directory at all.
    Check("no base", "", "a/b.png", true, "a/b.png");
    // Climbing above the root is the one thing refused.
    Check("escape", "scenes/street/", "../../../../etc/passwd", false, "");
    // Climbing to the root and then descending is still inside the project, so
    // it is allowed; ending on the root itself names no file, so it is not.
    Check("root then down", "scenes/", "../x.png", true, "x.png");
    Check("ends on root", "scenes/street/", "../..", false, "");
    // Absolute, a drive letter, a URL: never.
    Check("absolute", "scenes/", "/etc/passwd", false, "");
    Check("drive", "scenes/", "C:/Windows/win.ini", false, "");
    Check("url", "scenes/", "https://example.com/a.png", false, "");
    Check("empty", "scenes/", "", false, "");

    if (failures != 0) {
        std::printf("%d path check(s) failed\n", failures);
        return 1;
    }
    std::printf("paths: all 11 checks passed\n");
    return 0;
}
