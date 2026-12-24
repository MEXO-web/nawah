// The editor's own decisions, called the way the app calls them. Every check
// here runs the engine's real function: if the fault comes back, this fails.
#include <cmath>
#include <cstdio>
#include <string>

#include "place/PieceCatalogue.h"
#include "place/SelectionLabel.h"
#include "place/StreetFile.h"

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

// The fault this replaces: a piece landed and the label under the bar still read
// "pick a piece from the bar", because the app passed a name it never had. The
// engine builds the line from the piece it placed, so there is no name to miss.
void LabelFollowsThePiece() {
    std::printf("the label answers for the piece that was just placed\n");
    nawah::SelectionView placed;
    placed.hasSelection = true;
    placed.name = nawah::PieceNameForPath("scenes/city/road-20.glb");
    placed.x = 3.0;
    placed.z = 12.5;
    placed.turnDegrees = 90.0;
    placed.scale = 1.0;
    const std::string text = nawah::FormatSelectionLabel(placed);
    Check(text != std::string(nawah::kSelectionHint), "a placed piece does not read as the hint");
    Check(text.find("طريق") != std::string::npos, "the label names the piece");
    Check(text.find("3.0") != std::string::npos, "the label carries the position");
    Check(text.find("90") != std::string::npos, "the label carries the turn");

    // The phone showed "الموضع -0.0" for a piece sitting on the grid. Whatever the
    // engine hands over, the label must not print a negative zero.
    bool anyNegativeZero = false;
    for (int step = -9; step <= 9; ++step) {
        nawah::SelectionView near;
        near.hasSelection = true;
        near.name = "t";
        near.x = step * 0.005;
        near.z = -step * 0.005;
        const std::string text = nawah::FormatSelectionLabel(near);
        if (text.find("-0.0") != std::string::npos) anyNegativeZero = true;
    }
    Check(!anyNegativeZero, "a piece on the grid never reads as -0.0");

    nawah::SelectionView nothing;
    Check(nawah::FormatSelectionLabel(nothing) == std::string(nawah::kSelectionHint),
          "with nothing placed the label asks for a piece");

    // A piece that is not in the catalogue is named by its file, never blank.
    nawah::SelectionView stranger;
    stranger.hasSelection = true;
    stranger.name = nawah::PieceNameForPath("scenes/street/lamp-american.glb");
    Check(stranger.name == "عمود نور", "a catalogue path keeps its Arabic name");
    Check(nawah::PieceNameForPath("scenes/whatever/wall.glb") == "wall",
          "a model outside the catalogue is named by its file");
}

// A piece is named, not counted. The bar's contents change as the kit grows,
// and a test that pins the number breaks every time a piece is added while
// saying nothing about which piece went missing. This asks for the pieces by
// path, so a piece that is dropped or renamed fails by name.
static bool HasPiece(const char* path) {
    for (int i = 0; i < nawah::PieceKindCount(); ++i) {
        if (std::string(nawah::PieceKindAt(i).path) == path) return true;
    }
    return false;
}

void Catalogue() {
    std::printf("the catalogue is the one list the bar is built from\n");
    Check(HasPiece("scenes/city/road-20.glb"), "the road is a piece");
    Check(HasPiece("scenes/city/pavement-20.glb"), "the pavement is a piece");
    Check(HasPiece("scenes/street/markings-centre-20.glb"), "the lane marking is a piece");
    Check(HasPiece("Assets/Library/Models/Vehicles/CarKit/sedan.glb"), "the car is a piece");
    Check(HasPiece("../nawah-store/models/poly-farmhouse.glb"), "the building is a piece");
    Check(HasPiece("scenes/street/lamp-american.glb"), "the lamp post is a piece");
    Check(HasPiece("scenes/city/box.glb"), "the plain box is a piece");
    Check(HasPiece("scenes/city/car-neutral.glb"), "the uncoloured car is a piece");
    for (int i = 0; i < nawah::PieceKindCount(); ++i) {
        Check(nawah::PieceKindAt(i).label[0] != '\0', "every piece has a label");
        Check(nawah::PieceKindAt(i).path[0] != '\0', "every piece has a path");
    }
    Check(nawah::PieceKindAt(-1).path[0] == '\0', "an out-of-range piece is empty, not a crash");
    Check(nawah::PieceKindAt(99).label[0] == '\0', "and so is one past the end");
}

void StreetRoundTrip() {
    std::printf("a saved street comes back the same\n");
    nawah::Street street;
    street.name = "شارع النيل";
    nawah::StreetPiece road;
    road.path = "scenes/city/road-20.glb";
    road.x = 1.5f; road.z = -12.0f; road.turn = 0.0f; road.scale = 1.0f; road.mode = "solid";
    nawah::StreetPiece house;
    house.path = "../nawah-store/models/poly-farmhouse.glb";
    house.x = -9.5f; house.z = 24.0f; house.turn = -90.0f; house.scale = 0.42f;
    // A piece that fell and came to rest is saved where it landed.
    house.y = 0.35f;
    street.pieces.push_back(road);
    street.pieces.push_back(house);

    nawah::Street back;
    std::string error;
    Check(nawah::ParseStreetJson(nawah::WriteStreetJson(street), &back, &error),
          "the written file parses");
    Check(back.name == street.name, "the name survives");
    Check(back.pieces.size() == 2, "every piece survives");
    if (back.pieces.size() == 2) {
        Check(back.pieces[0].path == road.path, "a piece keeps its model");
        Check(std::fabs(back.pieces[0].x - road.x) < 0.01f &&
              std::fabs(back.pieces[0].z - road.z) < 0.01f, "and its place");
        Check(std::fabs(back.pieces[1].turn + 90.0f) < 0.01f, "and its turn");
        Check(std::fabs(back.pieces[1].scale - house.scale) < 0.001f, "and its size");
        Check(std::fabs(back.pieces[1].y - 0.35f) < 0.001f, "and the height it came to rest at");
        Check(std::fabs(back.pieces[0].y) < 0.0001f, "a piece on the ground keeps a height of zero");
    }

    // A quote in the name must not break the file.
    nawah::Street quotedName;
    quotedName.name = "شارع \"الشمال\"";
    nawah::Street quotedBack;
    Check(nawah::ParseStreetJson(nawah::WriteStreetJson(quotedName), &quotedBack, &error) &&
          quotedBack.name == quotedName.name, "a quote in the name survives");

    // The page's own file, written in the browser, opens here.
    const std::string fromPage =
        "{\"schema\":1,\"engine\":\"Nawah\",\"name\":\"شارع 1\",\"pieces\":"
        "[{\"p\":\"scenes/city/road-20.glb\",\"x\":1.5,\"z\":-2,\"r\":90,\"s\":1,\"m\":\"solid\"}]}";
    nawah::Street page;
    Check(nawah::ParseStreetJson(fromPage, &page, &error) && page.pieces.size() == 1 &&
          page.name == "شارع 1", "a street saved in the browser opens on the phone");
    Check(page.pieces.size() == 1 && page.pieces[0].y == 0.0f,
          "an older file with no height still opens, on the ground");

    // A street saved before pieces had an active flag, a visibility flag, a
    // colour or a layer. This is what شارع-1 on the launcher is, and it has to
    // open exactly as it was written: every piece present, every piece on.
    const std::string legacy =
        "{\"schema\":1,\"engine\":\"Nawah\",\"name\":\"شارع-1\",\"pieces\":"
        "[{\"p\":\"scenes/city/road-20.glb\",\"x\":0,\"y\":0,\"z\":0,\"r\":0,\"s\":1,\"m\":\"solid\"},"
        "{\"p\":\"scenes/street/lamp-american.glb\",\"x\":-6,\"y\":0,\"z\":18,\"r\":0,\"s\":1,\"m\":\"solid\"}]}";
    nawah::Street old;
    Check(nawah::ParseStreetJson(legacy, &old, &error) && old.pieces.size() == 2,
          "a street saved before the piece flags still opens");
    if (old.pieces.size() == 2) {
        bool allOn = true;
        bool allVisible = true;
        bool noColour = true;
        bool defaultLayer = true;
        for (const nawah::StreetPiece& piece : old.pieces) {
            if (!piece.active) allOn = false;
            if (!piece.visible) allVisible = false;
            if (!piece.colour.empty()) noColour = false;
            if (piece.layer != 0) defaultLayer = false;
        }
        Check(allOn, "a piece with no active field reads as active");
        Check(allVisible, "a piece with no visible field reads as visible");
        Check(noColour, "a piece with no colour field has no override");
        Check(defaultLayer, "a piece with no layer field is on layer 0");
        Check(old.name == "شارع-1", "and the old street keeps its name");
    }

    // And the flags survive a round trip through the writer, so a street saved
    // with a piece switched off opens with it switched off.
    nawah::Street withFlags;
    nawah::StreetPiece off;
    off.path = "scenes/city/road-20.glb";
    off.active = false;
    off.visible = false;
    off.colour = "#ff8800";
    off.layer = 3;
    withFlags.pieces.push_back(off);
    nawah::Street flagsBack;
    Check(nawah::ParseStreetJson(nawah::WriteStreetJson(withFlags), &flagsBack, &error) &&
          flagsBack.pieces.size() == 1, "a street with flags round-trips");
    if (flagsBack.pieces.size() == 1) {
        Check(!flagsBack.pieces[0].active, "a piece saved inactive opens inactive");
        Check(!flagsBack.pieces[0].visible, "a piece saved hidden opens hidden");
        Check(flagsBack.pieces[0].colour == "#ff8800", "the colour override survives");
        Check(flagsBack.pieces[0].layer == 3, "the layer survives");
    }

    // And a real file on disk, written and read by the same code the app calls.
    const std::string path = "/tmp/nawah-test-street.json";
    std::string fileError;
    Check(nawah::SaveStreetFile(path, street, &fileError), "the street writes to a file");
    nawah::Street loaded;
    Check(nawah::LoadStreetFile(path, &loaded, &fileError) && loaded.name == street.name,
          "and reads back");
    Check(loaded.pieces.size() == 2, "with its pieces");
}

// The page's export, captured from the browser and kept as a file, rather than a
// string typed here. The browser writes a "saved" stamp this reader has never
// been told about, which is exactly the kind of thing a hand-written sample
// misses and a real file does not.
void PageExportOpens() {
    std::printf("a street exported by the page opens in the engine\n");
    const char* candidates[] = {"tests/fixtures/page-street.json", "../tests/fixtures/page-street.json"};
    nawah::Street street;
    std::string error;
    bool loaded = false;
    for (const char* path : candidates) {
        if (nawah::LoadStreetFile(path, &street, &error)) { loaded = true; break; }
    }
    Check(loaded, "the file the browser wrote loads");
    Check(street.name == "شارع الاختبار", "with the name it was saved under");
    Check(street.pieces.size() == 2, "and both pieces");
    if (street.pieces.size() == 2) {
        Check(street.pieces[0].path == "scenes/city/road-20.glb" && street.pieces[0].mode == "solid",
              "the road, with its mode");
        Check(std::fabs(street.pieces[0].z + 3.5f) < 0.01f, "where the road stands");
        Check(street.pieces[1].path == "../nawah-store/models/poly-farmhouse.glb",
              "the building, path and all");
        Check(std::fabs(street.pieces[1].turn - 90.0f) < 0.01f, "its quarter turn");
        Check(std::fabs(street.pieces[1].scale - 0.47353890538215637f) < 0.0001f, "its size");
    }
}

void BadFiles() {
    std::printf("a file that is not a street is refused, not half-read\n");
    nawah::Street street;
    std::string error;
    Check(!nawah::ParseStreetJson("{}", &street, &error), "an empty object is not a street");
    Check(!error.empty(), "and it says why");
    Check(!nawah::LoadStreetFile("/tmp/nawah-does-not-exist.json", &street, &error),
          "a missing file is reported, not silently empty");
}

} // namespace

int main() {
    LabelFollowsThePiece();
    Catalogue();
    StreetRoundTrip();
    PageExportOpens();
    BadFiles();
    if (g_failures == 0) {
        std::printf("\nall editor tests passed\n");
        return 0;
    }
    std::printf("\n%d editor test(s) failed\n", g_failures);
    return 1;
}
