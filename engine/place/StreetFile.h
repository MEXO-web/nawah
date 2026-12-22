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
