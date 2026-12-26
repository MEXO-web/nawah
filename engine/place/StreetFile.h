#pragma once
// A street as the app saves it: the pieces the person placed, in the order they
// placed them, and the name it is saved under.
//
// The file is the same JSON the page writes (schema 1: name, pieces of
// {p, x, z, r, s, m}), so a street built in the browser opens on the phone and
// the other way round. Writing and reading live here, in the engine, so both
// platforms save the same bytes.
#include <string>
#include <vector>

namespace nawah {

struct StreetPiece {
    std::string path;
    float x = 0.0f;
    // How high the piece stands. A piece that fell and came to rest is saved
    // where it landed, so a street reopened is the street that was left. An
    // older file has no y and reads as 0, which is where every piece used to be.
    float y = 0.0f;
    float z = 0.0f;
    float turn = 0.0f;
    float scale = 1.0f;
    std::string mode = "solid";
    // Active, colour override and layer: the same three per-piece properties the
    // inspector edits, saved with the piece so a street reopened is the street
    // that was left. An older file has none of them and reads as active, no
    // override, layer 0 - which is what every piece was before they existed.
    bool active = true;
    bool visible = true;
    std::string colour;
    int layer = 0;
    // The piece this one hangs from, numbered the way the file numbers its own
    // pieces, or -1 for a piece that stands on its own. A street is a tree:
    // moving a parent moves everything under it. An older file has no parent and
    // reads as standing alone, which is where every piece was before.
    int parent = -1;
};

struct Street {
    std::string name;
    std::vector<StreetPiece> pieces;
};

std::string WriteStreetJson(const Street& street);
bool ParseStreetJson(const std::string& text, Street* out, std::string* error);
bool SaveStreetFile(const std::string& path, const Street& street, std::string* error);
bool LoadStreetFile(const std::string& path, Street* out, std::string* error);

} // namespace nawah
