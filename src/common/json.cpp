// A small JSON reader and writer: see json.h.
#ifdef HD2_DEDICATED

#include "common/json.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace json {

Value &Value::Push(Value value)
{
    m_items.push_back(std::move(value));
    return m_items.back();
}

const Value *Value::Find(const char *name) const
{
    for (const Member &member : m_members) {
        if (member.first == name)
            return &member.second;
    }
    return nullptr;
}

Value &Value::Set(const char *name, Value value)
{
    for (Member &member : m_members) {
        if (member.first == name) {
            member.second = std::move(value);
            return member.second;
        }
    }
    m_members.emplace_back(name, std::move(value));
    return m_members.back().second;
}

namespace {

// The length of the UTF-8 sequence at `p` (`left` bytes there); 0: not one.
size_t Utf8Length(const unsigned char *p, size_t left)
{
    const unsigned char lead = p[0];
    if (lead < 0x80)
        return 1;
    size_t length;
    unsigned minimum;
    unsigned code;
    if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
        minimum = 0x80;
        code = lead & 0x1Fu;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
        minimum = 0x800;
        code = lead & 0x0Fu;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        minimum = 0x10000;
        code = lead & 0x07u;
    } else {
        return 0;
    }
    if (left < length)
        return 0;
    for (size_t i = 1; i < length; ++i) {
        if ((p[i] & 0xC0) != 0x80)
            return 0;
        code = code << 6 | (p[i] & 0x3Fu);
    }
    if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
        return 0;
    return length;
}

void AppendUtf8(std::string &out, unsigned code)
{
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | code >> 6);
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | code >> 12);
        out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | code >> 18);
        out += static_cast<char>(0x80 | (code >> 12 & 0x3F));
        out += static_cast<char>(0x80 | (code >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

class Parser {
public:
    Parser(const char *text, size_t length) : m_at(text), m_end(text + length) {}

    bool Run(Value *out)
    {
        SkipSpace();
        if (!ReadValue(out, 0))
            return false;
        SkipSpace();
        if (m_at != m_end)
            return Fail("text after the value");
        return true;
    }

    const std::string &Error() const { return m_error; }

private:
    bool Fail(const char *why)
    {
        if (m_error.empty())
            m_error = why;
        return false;
    }

    void SkipSpace()
    {
        while (m_at != m_end && (*m_at == ' ' || *m_at == '\t' || *m_at == '\n' || *m_at == '\r'))
            ++m_at;
    }

    bool Word(const char *word)
    {
        const size_t length = std::strlen(word);
        if (static_cast<size_t>(m_end - m_at) < length || std::memcmp(m_at, word, length) != 0)
            return Fail("an unknown word");
        m_at += length;
        return true;
    }

    bool ReadValue(Value *out, int depth)
    {
        if (m_at == m_end)
            return Fail("the text ends where a value should be");
        switch (*m_at) {
        case '{':
            return ReadObject(out, depth);
        case '[':
            return ReadArray(out, depth);
        case '"': {
            std::string text;
            if (!ReadString(&text))
                return false;
            *out = Value(std::move(text));
            return true;
        }
        case 't':
            *out = Value(true);
            return Word("true");
        case 'f':
            *out = Value(false);
            return Word("false");
        case 'n':
            *out = Value();
            return Word("null");
        default:
            return ReadNumber(out);
        }
    }

    bool ReadObject(Value *out, int depth)
    {
        if (depth >= kMaxDepth)
            return Fail("nested too deep");
        *out = Value::Object();
        ++m_at;
        SkipSpace();
        if (m_at != m_end && *m_at == '}') {
            ++m_at;
            return true;
        }
        for (;;) {
            SkipSpace();
            if (m_at == m_end || *m_at != '"')
                return Fail("a member's name should be a string");
            std::string name;
            if (!ReadString(&name))
                return false;
            SkipSpace();
            if (m_at == m_end || *m_at != ':')
                return Fail("no ':' after a member's name");
            ++m_at;
            SkipSpace();
            Value member;
            if (!ReadValue(&member, depth + 1))
                return false;
            out->Set(name.c_str(), std::move(member));
            SkipSpace();
            if (m_at == m_end)
                return Fail("the text ends inside an object");
            if (*m_at == '}') {
                ++m_at;
                return true;
            }
            if (*m_at != ',')
                return Fail("no ',' between an object's members");
            ++m_at;
        }
    }

    bool ReadArray(Value *out, int depth)
    {
        if (depth >= kMaxDepth)
            return Fail("nested too deep");
        *out = Value::Array();
        ++m_at;
        SkipSpace();
        if (m_at != m_end && *m_at == ']') {
            ++m_at;
            return true;
        }
        for (;;) {
            SkipSpace();
            Value item;
            if (!ReadValue(&item, depth + 1))
                return false;
            out->Push(std::move(item));
            SkipSpace();
            if (m_at == m_end)
                return Fail("the text ends inside an array");
            if (*m_at == ']') {
                ++m_at;
                return true;
            }
            if (*m_at != ',')
                return Fail("no ',' between an array's values");
            ++m_at;
        }
    }

    bool ReadHex4(unsigned *out)
    {
        if (m_end - m_at < 4)
            return Fail("a \\u escape is cut short");
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = *m_at++;
            value <<= 4;
            if (c >= '0' && c <= '9')
                value |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f')
                value |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                value |= static_cast<unsigned>(c - 'A' + 10);
            else
                return Fail("a \\u escape is not four hex digits");
        }
        *out = value;
        return true;
    }

    bool ReadString(std::string *out)
    {
        ++m_at;   // the opening quote
        for (;;) {
            if (m_at == m_end)
                return Fail("a string is not closed");
            const auto c = static_cast<unsigned char>(*m_at);
            if (c == '"') {
                ++m_at;
                return true;
            }
            if (c < 0x20)
                return Fail("a control character in a string");
            if (c == '\\') {
                ++m_at;
                if (m_at == m_end)
                    return Fail("a string is not closed");
                const char escape = *m_at++;
                switch (escape) {
                case '"':
                case '\\':
                case '/':
                    *out += escape;
                    break;
                case 'b':
                    *out += '\b';
                    break;
                case 'f':
                    *out += '\f';
                    break;
                case 'n':
                    *out += '\n';
                    break;
                case 'r':
                    *out += '\r';
                    break;
                case 't':
                    *out += '\t';
                    break;
                case 'u': {
                    unsigned code;
                    if (!ReadHex4(&code))
                        return false;
                    if (code >= 0xDC00 && code <= 0xDFFF)
                        return Fail("a low surrogate with no high one before it");
                    if (code >= 0xD800 && code <= 0xDBFF) {
                        unsigned low;
                        if (m_end - m_at < 2 || m_at[0] != '\\' || m_at[1] != 'u')
                            return Fail("a high surrogate with no low one after it");
                        m_at += 2;
                        if (!ReadHex4(&low))
                            return false;
                        if (low < 0xDC00 || low > 0xDFFF)
                            return Fail("a high surrogate with no low one after it");
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    }
                    AppendUtf8(*out, code);
                    break;
                }
                default:
                    return Fail("an unknown escape in a string");
                }
                continue;
            }
            const size_t length = Utf8Length(reinterpret_cast<const unsigned char *>(m_at), static_cast<size_t>(m_end - m_at));
            if (length == 0)
                return Fail("a string is not UTF-8");
            out->append(m_at, length);
            m_at += length;
        }
    }

    bool ReadNumber(Value *out)
    {
        const char *const start = m_at;
        const auto digit = [this] { return m_at != m_end && *m_at >= '0' && *m_at <= '9'; };
        if (m_at != m_end && *m_at == '-')
            ++m_at;
        if (!digit())
            return Fail("not a value");
        if (*m_at == '0') {
            ++m_at;
        } else {
            while (digit())
                ++m_at;
        }
        bool whole = true;
        if (m_at != m_end && *m_at == '.') {
            whole = false;
            ++m_at;
            if (!digit())
                return Fail("no digit after a number's point");
            while (digit())
                ++m_at;
        }
        if (m_at != m_end && (*m_at == 'e' || *m_at == 'E')) {
            whole = false;
            ++m_at;
            if (m_at != m_end && (*m_at == '+' || *m_at == '-'))
                ++m_at;
            if (!digit())
                return Fail("no digit in a number's exponent");
            while (digit())
                ++m_at;
        }
        const std::string text(start, m_at);
        if (whole) {
            errno = 0;
            char *end = nullptr;
            const long long value = std::strtoll(text.c_str(), &end, 10);
            if (errno == 0 && end && *end == 0) {
                *out = Value(static_cast<int64_t>(value));
                return true;
            }
        }
        // (The C locale's point: the game never sets another.)
        const double value = std::strtod(text.c_str(), nullptr);
        if (!std::isfinite(value))
            return Fail("a number too large");
        *out = Value(value);
        return true;
    }

    const char *m_at;
    const char *m_end;
    std::string m_error;
};

void WriteString(std::string &out, const std::string &text)
{
    out += '"';
    const auto *p = reinterpret_cast<const unsigned char *>(text.data());
    const size_t size = text.size();
    for (size_t i = 0; i < size;) {
        const unsigned char c = p[i];
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
            ++i;
        } else if (c == '\n') {
            out += "\\n";
            ++i;
        } else if (c == '\r') {
            out += "\\r";
            ++i;
        } else if (c == '\t') {
            out += "\\t";
            ++i;
        } else if (c < 0x20 || c == 0x7F) {
            char escape[8];
            std::snprintf(escape, sizeof escape, "\\u%04x", c);
            out += escape;
            ++i;
        } else {
            const size_t length = Utf8Length(p + i, size - i);
            if (length == 0) {
                out += "\\ufffd";
                ++i;
            } else {
                out.append(text, i, length);
                i += length;
            }
        }
    }
    out += '"';
}

void WriteValue(std::string &out, const Value &value)
{
    switch (value.GetType()) {
    case Value::kNull:
        out += "null";
        break;
    case Value::kBool:
        out += value.AsBool() ? "true" : "false";
        break;
    case Value::kInteger: {
        char text[32];
        std::snprintf(text, sizeof text, "%lld", static_cast<long long>(value.AsInteger()));
        out += text;
        break;
    }
    case Value::kDouble: {
        // (JSON has no infinity and no NaN.)
        if (!std::isfinite(value.AsDouble())) {
            out += "null";
            break;
        }
        char text[40];
        std::snprintf(text, sizeof text, "%.17g", value.AsDouble());
        out += text;
        // (A double stays one when read back.)
        if (!std::strpbrk(text, ".eE"))
            out += ".0";
        break;
    }
    case Value::kString:
        WriteString(out, value.AsString());
        break;
    case Value::kArray: {
        out += '[';
        bool first = true;
        for (const Value &item : value.Items()) {
            if (!first)
                out += ',';
            first = false;
            WriteValue(out, item);
        }
        out += ']';
        break;
    }
    case Value::kObject: {
        out += '{';
        bool first = true;
        for (const Value::Member &member : value.Members()) {
            if (!first)
                out += ',';
            first = false;
            WriteString(out, member.first);
            out += ':';
            WriteValue(out, member.second);
        }
        out += '}';
        break;
    }
    }
}

}  // namespace

bool Parse(const char *text, size_t length, Value *out, std::string *error)
{
    Parser parser(text, length);
    Value value;
    if (!parser.Run(&value)) {
        if (error)
            *error = parser.Error();
        return false;
    }
    *out = std::move(value);
    return true;
}

std::string Write(const Value &value)
{
    std::string out;
    WriteValue(out, value);
    return out;
}

bool IsUtf8(const char *text, size_t length)
{
    const auto *p = reinterpret_cast<const unsigned char *>(text);
    for (size_t i = 0; i < length;) {
        const size_t sequence = Utf8Length(p + i, length - i);
        if (sequence == 0)
            return false;
        i += sequence;
    }
    return true;
}

}  // namespace json

#endif  // HD2_DEDICATED
