#include "Json.h"

#include <cstdlib>
#include <cstring>

namespace nawah {
namespace json {

namespace {
const Value kNullValue;
}

const Value& Value::operator[](size_t index) const {
    if (type_ != Type::Array || index >= array_.size()) return kNullValue;
    return array_[index];
}

const Value* Value::Find(const char* key) const {
    if (type_ != Type::Object || key == nullptr) return nullptr;
    for (const Member& m : object_) {
        if (m.first == key) return &m.second;
    }
    return nullptr;
}

double Value::MemberNumber(const char* key, double fallback) const {
    const Value* v = Find(key);
    return v != nullptr ? v->Number(fallback) : fallback;
}

int Value::MemberInt(const char* key, int fallback) const {
    const Value* v = Find(key);
    return v != nullptr ? v->Int(fallback) : fallback;
}

std::string Value::MemberString(const char* key, const char* fallback) const {
    const Value* v = Find(key);
    return (v != nullptr && v->IsString()) ? v->String() : std::string(fallback);
}

// Recursive-descent parser. Depth-limited so a malformed file cannot blow the stack.
class Parser {
public:
    Parser(const char* data, size_t length) : data_(data), length_(length), pos_(0) {}

    bool ParseDocument(Value* out, std::string* error) {
        SkipSpace();
        if (!ParseValue(out, 0)) {
            if (error) *error = error_ + " at byte " + std::to_string(pos_);
            return false;
        }
        SkipSpace();
        if (pos_ != length_) {
            if (error) *error = "trailing characters at byte " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 64;

    void SkipSpace() {
        while (pos_ < length_) {
            const char c = data_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { ++pos_; continue; }
            break;
        }
    }

    bool Fail(const char* message) {
        if (error_.empty()) error_ = message;
        return false;
    }

    bool Literal(const char* text) {
        const size_t n = std::strlen(text);
        if (pos_ + n > length_ || std::memcmp(data_ + pos_, text, n) != 0) return false;
        pos_ += n;
        return true;
    }

    bool ParseValue(Value* out, int depth) {
        if (depth > kMaxDepth) return Fail("nesting too deep");
        SkipSpace();
        if (pos_ >= length_) return Fail("unexpected end of input");

        const char c = data_[pos_];
        if (c == '{') return ParseObject(out, depth);
        if (c == '[') return ParseArray(out, depth);
        if (c == '"') { out->type_ = Type::String; return ParseString(&out->string_); }
        if (c == 't') { if (!Literal("true")) return Fail("bad literal"); out->type_ = Type::Bool; out->bool_ = true; return true; }
        if (c == 'f') { if (!Literal("false")) return Fail("bad literal"); out->type_ = Type::Bool; out->bool_ = false; return true; }
        if (c == 'n') { if (!Literal("null")) return Fail("bad literal"); out->type_ = Type::Null; return true; }
        return ParseNumber(out);
    }

    // JSON's number grammar, not C's: no leading plus, no leading zero, no
    // trailing dot, no empty exponent. A file that gets one of these wrong is
    // malformed, and reading it as a number hides that.
    bool ParseNumber(Value* out) {
        const size_t start = pos_;
        if (pos_ < length_ && data_[pos_] == '-') ++pos_;
        if (pos_ >= length_ || data_[pos_] < '0' || data_[pos_] > '9') return Fail("expected a number");
        if (data_[pos_] == '0') {
            ++pos_;
            if (pos_ < length_ && data_[pos_] >= '0' && data_[pos_] <= '9') {
                return Fail("a number cannot have a leading zero");
            }
        } else {
            while (pos_ < length_ && data_[pos_] >= '0' && data_[pos_] <= '9') ++pos_;
        }
        if (pos_ < length_ && data_[pos_] == '.') {
            ++pos_;
            if (pos_ >= length_ || data_[pos_] < '0' || data_[pos_] > '9') {
                return Fail("a number cannot end in a dot");
            }
            while (pos_ < length_ && data_[pos_] >= '0' && data_[pos_] <= '9') ++pos_;
        }
        if (pos_ < length_ && (data_[pos_] == 'e' || data_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < length_ && (data_[pos_] == '-' || data_[pos_] == '+')) ++pos_;
            if (pos_ >= length_ || data_[pos_] < '0' || data_[pos_] > '9') {
                return Fail("an exponent needs digits");
            }
            while (pos_ < length_ && data_[pos_] >= '0' && data_[pos_] <= '9') ++pos_;
        }
        const std::string text(data_ + start, pos_ - start);
        out->type_ = Type::Number;
        out->number_ = std::strtod(text.c_str(), nullptr);
        return true;
    }

    static void AppendUtf8(std::string* out, unsigned int cp) {
        if (cp < 0x80) {
            out->push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool ParseHex4(unsigned int* out) {
        if (pos_ + 4 > length_) return false;
        unsigned int v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = data_[pos_ + i];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned int>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned int>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned int>(c - 'A' + 10);
            else return false;
        }
        pos_ += 4;
        *out = v;
        return true;
    }

    bool ParseString(std::string* out) {
        if (pos_ >= length_ || data_[pos_] != '"') return Fail("expected a string");
        ++pos_;
        out->clear();
        while (pos_ < length_) {
            const char c = data_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) {
                return Fail("a control character inside a string has to be escaped");
            }
            if (c != '\\') { out->push_back(c); continue; }
            if (pos_ >= length_) break;
            const char esc = data_[pos_++];
            switch (esc) {
                case '"':  out->push_back('"');  break;
                case '\\': out->push_back('\\'); break;
                case '/':  out->push_back('/');  break;
                case 'b':  out->push_back('\b'); break;
                case 'f':  out->push_back('\f'); break;
                case 'n':  out->push_back('\n'); break;
                case 'r':  out->push_back('\r'); break;
                case 't':  out->push_back('\t'); break;
                case 'u': {
                    unsigned int cp = 0;
                    if (!ParseHex4(&cp)) return Fail("bad \\u escape");
                    // A surrogate is half a character. Alone it encodes a code
                    // point no string can hold, so a high one must be followed by
                    // a low one, and a low one on its own is an error.
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (!(pos_ + 6 <= length_ && data_[pos_] == '\\' && data_[pos_ + 1] == 'u')) {
                            return Fail("a high surrogate must be followed by a low one");
                        }
                        pos_ += 2;
                        unsigned int low = 0;
                        if (!ParseHex4(&low)) return Fail("bad surrogate pair");
                        if (low < 0xDC00 || low > 0xDFFF) {
                            return Fail("a high surrogate must be followed by a low one");
                        }
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return Fail("a low surrogate appeared on its own");
                    }
                    AppendUtf8(out, cp);
                    break;
                }
                default: return Fail("unknown escape");
            }
        }
        return Fail("unterminated string");
    }

    bool ParseArray(Value* out, int depth) {
        ++pos_;   // '['
        out->type_ = Type::Array;
        SkipSpace();
        if (pos_ < length_ && data_[pos_] == ']') { ++pos_; return true; }
        while (true) {
            Value item;
            if (!ParseValue(&item, depth + 1)) return false;
            out->array_.push_back(std::move(item));
            SkipSpace();
            if (pos_ >= length_) return Fail("unterminated array");
            if (data_[pos_] == ',') { ++pos_; continue; }
            if (data_[pos_] == ']') { ++pos_; return true; }
            return Fail("expected ',' or ']'");
        }
    }

    bool ParseObject(Value* out, int depth) {
        ++pos_;   // '{'
        out->type_ = Type::Object;
        SkipSpace();
        if (pos_ < length_ && data_[pos_] == '}') { ++pos_; return true; }
        while (true) {
            SkipSpace();
            std::string key;
            if (!ParseString(&key)) return false;
            SkipSpace();
            if (pos_ >= length_ || data_[pos_] != ':') return Fail("expected ':'");
            ++pos_;
            Value item;
            if (!ParseValue(&item, depth + 1)) return false;
            out->object_.emplace_back(std::move(key), std::move(item));
            SkipSpace();
            if (pos_ >= length_) return Fail("unterminated object");
            if (data_[pos_] == ',') { ++pos_; continue; }
            if (data_[pos_] == '}') { ++pos_; return true; }
            return Fail("expected ',' or '}'");
        }
    }

    const char* data_;
    size_t length_;
    size_t pos_;
    std::string error_;
};

Value Value::Parse(const char* data, size_t length, std::string* error) {
    Value out;
    Parser parser(data, length);
    if (!parser.ParseDocument(&out, error)) return Value();
    return out;
}

Value Value::Parse(const std::string& text, std::string* error) {
    return Parse(text.data(), text.size(), error);
}

} // namespace json
} // namespace nawah
