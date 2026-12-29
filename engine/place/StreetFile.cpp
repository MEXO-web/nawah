#include "StreetFile.h"

#include "../asset/Json.h"

#include <cstdio>

namespace nawah {
namespace {

// A street name is whatever the person typed, in whatever language: quotes and
// backslashes have to survive the trip or the file will not parse back.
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
        // The path, the mode and the colour are strings of whatever length the
        // piece carries. Written into a fixed buffer they were cut at 640 bytes,
        // which leaves an unterminated string in the file: one long path and the
        // whole street stops parsing. Only the numbers go through snprintf.
        char numbers[160];
        std::snprintf(numbers, sizeof(numbers), "\"x\": %.3f, \"y\": %.3f, \"z\": %.3f, \"r\": %.3f, "
                                                "\"s\": %.4f, \"on\": %d, \"vis\": %d, \"l\": %d",
                      static_cast<double>(piece.x), static_cast<double>(piece.y),
                      static_cast<double>(piece.z), static_cast<double>(piece.turn),
                      static_cast<double>(piece.scale), piece.active ? 1 : 0,
                      piece.visible ? 1 : 0, piece.layer);
        if (i != 0) out += ",";
        out += "\n  {\"p\": \"" + Escape(piece.path) + "\", ";
        out += numbers;
        out += ", \"m\": \"" + Escape(piece.mode) + "\", \"c\": \"" + Escape(piece.colour) + "\"}";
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
        piece.x = static_cast<float>(item.MemberNumber("x", 0.0));
        piece.y = static_cast<float>(item.MemberNumber("y", 0.0));
        piece.z = static_cast<float>(item.MemberNumber("z", 0.0));
        piece.turn = static_cast<float>(item.MemberNumber("r", 0.0));
        piece.scale = static_cast<float>(item.MemberNumber("s", 1.0));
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
