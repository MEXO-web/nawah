#include "StreetFile.h"

#include "../asset/Json.h"

#include <cmath>
#include <cstdio>

namespace nawah {
namespace {

// A street name is whatever the person typed, in whatever language: quotes and
// backslashes have to survive the trip or the file will not parse back.
// A number, formatted on its own. Small buffers are fine when the value is all
// that goes in them; the size that matters is the size of the piece, and that is
// now built up rather than formatted into one line.
std::string Number(double value, const char* format) {
    char text[32];
    std::snprintf(text, sizeof(text), format, value);
    return std::string(text);
}

std::string Escape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c));
                    out += buffer;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

} // namespace

std::string WriteStreetJson(const Street& street) {
    std::string out = "{\n \"schema\": 1,\n \"engine\": \"Nawah\",\n";
    out += " \"name\": \"" + Escape(street.name) + "\",\n \"pieces\": [";
    for (size_t i = 0; i < street.pieces.size(); ++i) {
        const StreetPiece& piece = street.pieces[i];
        // One fixed line buffer, 640 bytes, held a whole piece: a path long
        // enough to fill it was cut mid-string, and a cut line is not a shorter
        // line - it is a file that will not open again. Measured: a 615 character
        // path produced a 710 byte file that failed to read back at byte 706.
        // The text is built in pieces now, so the size of the file follows the
        // size of the data.
        if (i != 0) out += ",";
        out += "\n  {\"p\": \"" + Escape(piece.path) + "\"";
        out += ", \"x\": " + Number(piece.x, "%.3f");
        out += ", \"y\": " + Number(piece.y, "%.3f");
        out += ", \"z\": " + Number(piece.z, "%.3f");
        out += ", \"r\": " + Number(piece.turn, "%.3f");
        out += ", \"s\": " + Number(piece.scale, "%.4f");
        out += ", \"m\": \"" + Escape(piece.mode) + "\"";
        out += ", \"on\": " + std::to_string(piece.active ? 1 : 0);
        out += ", \"vis\": " + std::to_string(piece.visible ? 1 : 0);
        out += ", \"c\": \"" + Escape(piece.colour) + "\"";
        out += ", \"l\": " + std::to_string(piece.layer);
        // Only written when it means something: a file of flat pieces stays the
        // file it was, and an older reader still opens it.
        if (piece.parent >= 0) out += ", \"par\": " + std::to_string(piece.parent);
        out += "}";
    }
    if (!street.pieces.empty()) out += "\n ";
    out += "]\n}\n";
    return out;
}

bool ParseStreetJson(const std::string& text, Street* out, std::string* error) {
    if (out == nullptr) return false;
    std::string parseError;
    const json::Value root = json::Value::Parse(text, &parseError);
    if (!root.IsObject()) {
        if (error) *error = parseError.empty() ? "not a street file" : parseError;
        return false;
    }
    const json::Value* pieces = root.Find("pieces");
    if (pieces == nullptr || !pieces->IsArray()) {
        if (error) *error = "this file has no pieces";
        return false;
    }
    out->name = root.MemberString("name", "");
    out->pieces.clear();
    for (size_t i = 0; i < pieces->Size(); ++i) {
        const json::Value& item = (*pieces)[i];
        if (!item.IsObject()) continue;
        StreetPiece piece;
        piece.path = item.MemberString("p", "");
        if (piece.path.empty()) continue;
        // The file is a thing a person was handed, not a thing the engine trusts.
        // A number that is not finite, or a size that is not above zero, is not a
        // transform: 1e400 arrives as infinity and s:-5 mirrors the piece through
        // itself. Refused by name rather than turned into a piece nobody can see.
        const double px = item.MemberNumber("x", 0.0);
        const double py = item.MemberNumber("y", 0.0);
        const double pz = item.MemberNumber("z", 0.0);
        const double pr = item.MemberNumber("r", 0.0);
        const double ps = item.MemberNumber("s", 1.0);
        if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz) || !std::isfinite(pr)) {
            if (error) *error = "piece " + std::to_string(i) + " has a position that is not a number";
            return false;
        }
        if (!std::isfinite(ps) || ps <= 0.0) {
            if (error) *error = "piece " + std::to_string(i) + " has a size that is not above zero";
            return false;
        }
        piece.x = static_cast<float>(px);
        piece.y = static_cast<float>(py);
        piece.z = static_cast<float>(pz);
        piece.turn = static_cast<float>(pr);
        piece.scale = static_cast<float>(ps);
        // A parent is a piece of this file, already behind this one: the file is
        // written parent first, so an index at or ahead of this piece is either a
        // mistake or a loop, and both are refused by name rather than repaired
        // into a tree the person did not build.
        const double par = item.MemberNumber("par", -1.0);
        if (!std::isfinite(par) || par != std::floor(par) || par < -1.0 ||
            par > static_cast<double>(i) - 1.0) {
            if (error) {
                *error = "piece " + std::to_string(i) + " hangs from '" +
                         std::to_string(static_cast<long long>(par)) +
                         "', which is not a piece before it in this file";
            }
            return false;
        }
        piece.parent = static_cast<int>(par);
        piece.mode = item.MemberString("m", "solid");
        piece.active = item.MemberNumber("on", 1.0) != 0.0;
        piece.visible = item.MemberNumber("vis", 1.0) != 0.0;
        piece.colour = item.MemberString("c", "");
        piece.layer = static_cast<int>(item.MemberNumber("l", 0.0));
        out->pieces.push_back(piece);
    }
    return true;
}

bool SaveStreetFile(const std::string& path, const Street& street, std::string* error) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        if (error) *error = "cannot write " + path;
        return false;
    }
    const std::string text = WriteStreetJson(street);
    const size_t written = std::fwrite(text.data(), 1, text.size(), file);
    std::fclose(file);
    if (written != text.size()) {
        if (error) *error = "the write to " + path + " stopped short";
        return false;
    }
    return true;
}

bool LoadStreetFile(const std::string& path, Street* out, std::string* error) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    std::string text;
    char buffer[8192];
    size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0) text.append(buffer, read);
    std::fclose(file);
    return ParseStreetJson(text, out, error);
}

} // namespace nawah
