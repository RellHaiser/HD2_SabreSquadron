// A small JSON reader and writer (RFC 8259) for the dedicated server's management protocol (net/rpc_protocol.h): one
// value from a text, one text from a value. Not the original game's: the port's own, built only with HD2_DEDICATED.
//
// - Numbers: a whole number that fits 64 bits is kept as one (a request's id comes back as it was sent), any other as
//   a double.
// - Strings are UTF-8. Reading refuses a text that is not (and a lone surrogate escape); writing replaces a byte
//   that is not UTF-8 by U+FFFD, so a written text is always UTF-8 and always one line.
// - An object keeps its members in the order they were set; setting a name again replaces its value.
// - Nesting is limited to kMaxDepth.
#pragma once

#ifdef HD2_DEDICATED

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace json {

constexpr int kMaxDepth = 32;

class Value {
public:
    enum Type { kNull, kBool, kInteger, kDouble, kString, kArray, kObject };
    using Member = std::pair<std::string, Value>;

    Value() = default;
    Value(bool value) : m_type(kBool), m_bool(value) {}
    Value(int value) : m_type(kInteger), m_integer(value) {}
    Value(unsigned value) : m_type(kInteger), m_integer(value) {}
    Value(int64_t value) : m_type(kInteger), m_integer(value) {}
    Value(double value) : m_type(kDouble), m_double(value) {}
    Value(const char *value) : m_type(kString), m_string(value) {}
    Value(std::string value) : m_type(kString), m_string(std::move(value)) {}
    static Value Array() { return Value(kArray); }
    static Value Object() { return Value(kObject); }

    Type GetType() const { return m_type; }
    bool IsNull() const { return m_type == kNull; }
    bool IsBool() const { return m_type == kBool; }
    bool IsInteger() const { return m_type == kInteger; }
    bool IsNumber() const { return m_type == kInteger || m_type == kDouble; }
    bool IsString() const { return m_type == kString; }
    bool IsArray() const { return m_type == kArray; }
    bool IsObject() const { return m_type == kObject; }

    bool AsBool() const { return m_bool; }
    int64_t AsInteger() const { return m_type == kDouble ? static_cast<int64_t>(m_double) : m_integer; }
    double AsDouble() const { return m_type == kInteger ? static_cast<double>(m_integer) : m_double; }
    const std::string &AsString() const { return m_string; }

    // An array's values.
    const std::vector<Value> &Items() const { return m_items; }
    Value &Push(Value value);
    // An object's members; Find: null when there is none of that name.
    const std::vector<Member> &Members() const { return m_members; }
    const Value *Find(const char *name) const;
    Value &Set(const char *name, Value value);

private:
    explicit Value(Type type) : m_type(type) {}

    Type m_type = kNull;
    bool m_bool = false;
    int64_t m_integer = 0;
    double m_double = 0.0;
    std::string m_string;
    std::vector<Value> m_items;
    std::vector<Member> m_members;
};

// One value from `text` (white space around it allowed, nothing else after it). False: not JSON; `error` says why.
bool Parse(const char *text, size_t length, Value *out, std::string *error = nullptr);
inline bool Parse(const std::string &text, Value *out, std::string *error = nullptr)
{
    return Parse(text.data(), text.size(), out, error);
}

// The value as one line of text, no spaces.
std::string Write(const Value &value);

// `text` is UTF-8 (no overlong forms, no surrogates, nothing over U+10FFFF).
bool IsUtf8(const char *text, size_t length);

}  // namespace json

#endif  // HD2_DEDICATED
