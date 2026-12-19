#pragma once
// A very small JSON reader: enough for a glTF file and for the scene files the
// engine reads. It is deliberately boring. glTF is the only JSON we meet, and it
// is written by exporters, so the parser is strict and reports the offset of the
// first thing it did not understand instead of guessing.
#include <string>
#include <vector>

namespace nawah {
namespace json {

class Value;

using Array = std::vector<Value>;
using Member = std::pair<std::string, Value>;

enum class Type { Null, Bool, Number, String, Array, Object };

class Value {
public:
    Value() : type_(Type::Null), bool_(false), number_(0.0) {}

    // Parses a whole document. On failure returns a Null value and fills `error`.
    static Value Parse(const char* data, size_t length, std::string* error);
    static Value Parse(const std::string& text, std::string* error);

    Type GetType() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsNumber() const { return type_ == Type::Number; }
    bool IsString() const { return type_ == Type::String; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsObject() const { return type_ == Type::Object; }

    double Number(double fallback = 0.0) const { return type_ == Type::Number ? number_ : fallback; }
    int Int(int fallback = 0) const { return type_ == Type::Number ? static_cast<int>(number_) : fallback; }
    bool Bool(bool fallback = false) const { return type_ == Type::Bool ? bool_ : fallback; }
    const std::string& String() const { return string_; }

    // Arrays.
    size_t Size() const { return type_ == Type::Array ? array_.size() : (type_ == Type::Object ? object_.size() : 0); }
    const Value& operator[](size_t index) const;
    const Array& Items() const { return array_; }

    // Objects. Find returns nullptr when the key is absent, which lets callers
    // tell "missing" from "present but null".
    const Value* Find(const char* key) const;
    const std::vector<Member>& Members() const { return object_; }

    // Convenience readers that never throw.
    double MemberNumber(const char* key, double fallback = 0.0) const;
    int MemberInt(const char* key, int fallback = 0) const;
    std::string MemberString(const char* key, const char* fallback = "") const;

private:
    friend class Parser;
    Type type_;
    bool bool_;
    double number_;
    std::string string_;
    Array array_;
    std::vector<Member> object_;
};

} // namespace json
} // namespace nawah
