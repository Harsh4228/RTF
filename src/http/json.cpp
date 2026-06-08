#include "rtf/http/json.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string>

namespace rtf {

// ── Null sentinel ─────────────────────────────────────────────────────────────

const JsonValue& JsonValue::null_sentinel() {
    static const JsonValue s_null;
    return s_null;
}

// ── Constructors ──────────────────────────────────────────────────────────────

JsonValue::JsonValue()
    : type_(JsonType::Null), value_(std::monostate{}) {}

JsonValue::JsonValue(std::nullptr_t)
    : type_(JsonType::Null), value_(std::monostate{}) {}

JsonValue::JsonValue(bool v)
    : type_(JsonType::Bool), value_(v) {}

JsonValue::JsonValue(double v)
    : type_(JsonType::Number), value_(v) {}

JsonValue::JsonValue(int v)
    : type_(JsonType::Number), value_(static_cast<double>(v)) {}

JsonValue::JsonValue(long long v)
    : type_(JsonType::Number), value_(static_cast<double>(v)) {}

JsonValue::JsonValue(std::string v)
    : type_(JsonType::String), value_(std::move(v)) {}

JsonValue::JsonValue(std::string_view v)
    : type_(JsonType::String), value_(std::string(v)) {}

JsonValue::JsonValue(const char* v)
    : type_(JsonType::String), value_(std::string(v ? v : "")) {}

JsonValue::JsonValue(std::vector<JsonValue> arr)
    : type_(JsonType::Array), value_(std::move(arr)) {}

JsonValue::JsonValue(std::unordered_map<std::string, JsonValue> obj)
    : type_(JsonType::Object), value_(std::move(obj)) {}

// ── Type queries ──────────────────────────────────────────────────────────────

JsonType JsonValue::type() const noexcept { return type_; }

bool JsonValue::is_null()   const noexcept { return type_ == JsonType::Null;   }
bool JsonValue::is_bool()   const noexcept { return type_ == JsonType::Bool;   }
bool JsonValue::is_number() const noexcept { return type_ == JsonType::Number; }
bool JsonValue::is_string() const noexcept { return type_ == JsonType::String; }
bool JsonValue::is_array()  const noexcept { return type_ == JsonType::Array;  }
bool JsonValue::is_object() const noexcept { return type_ == JsonType::Object; }

// ── Value accessors ───────────────────────────────────────────────────────────

bool JsonValue::as_bool() const {
    if (type_ != JsonType::Bool)
        throw std::runtime_error("JsonValue: not a bool");
    return std::get<bool>(value_);
}

double JsonValue::as_number() const {
    if (type_ != JsonType::Number)
        throw std::runtime_error("JsonValue: not a number");
    return std::get<double>(value_);
}

std::string JsonValue::as_string() const {
    if (type_ != JsonType::String)
        throw std::runtime_error("JsonValue: not a string");
    return std::get<std::string>(value_);
}

const std::vector<JsonValue>& JsonValue::as_array() const {
    if (type_ != JsonType::Array)
        throw std::runtime_error("JsonValue: not an array");
    return std::get<std::vector<JsonValue>>(value_);
}

const std::unordered_map<std::string, JsonValue>& JsonValue::as_object() const {
    if (type_ != JsonType::Object)
        throw std::runtime_error("JsonValue: not an object");
    return std::get<std::unordered_map<std::string, JsonValue>>(value_);
}

// ── Object / array subscript ──────────────────────────────────────────────────

const JsonValue& JsonValue::operator[](const std::string& key) const {
    if (type_ != JsonType::Object) return null_sentinel();
    const auto& obj = std::get<std::unordered_map<std::string, JsonValue>>(value_);
    auto it = obj.find(key);
    if (it == obj.end()) return null_sentinel();
    return it->second;
}

JsonValue& JsonValue::operator[](const std::string& key) {
    if (type_ != JsonType::Object) {
        // Promote to object
        type_  = JsonType::Object;
        value_ = std::unordered_map<std::string, JsonValue>{};
    }
    return std::get<std::unordered_map<std::string, JsonValue>>(value_)[key];
}

const JsonValue& JsonValue::operator[](size_t idx) const {
    if (type_ != JsonType::Array) return null_sentinel();
    const auto& arr = std::get<std::vector<JsonValue>>(value_);
    if (idx >= arr.size()) return null_sentinel();
    return arr[idx];
}

JsonValue& JsonValue::operator[](size_t idx) {
    if (type_ != JsonType::Array)
        throw std::runtime_error("JsonValue: not an array");
    auto& arr = std::get<std::vector<JsonValue>>(value_);
    if (idx >= arr.size())
        throw std::out_of_range("JsonValue: array index out of range");
    return arr[idx];
}

bool JsonValue::contains(const std::string& key) const {
    if (type_ != JsonType::Object) return false;
    const auto& obj = std::get<std::unordered_map<std::string, JsonValue>>(value_);
    return obj.count(key) > 0;
}

// ── Factory helpers ───────────────────────────────────────────────────────────

JsonValue JsonValue::object(std::initializer_list<std::pair<std::string, JsonValue>> pairs) {
    std::unordered_map<std::string, JsonValue> m;
    for (auto& [k, v] : pairs)
        m.emplace(k, v);
    return JsonValue(std::move(m));
}

JsonValue JsonValue::array(std::initializer_list<JsonValue> items) {
    return JsonValue(std::vector<JsonValue>(items.begin(), items.end()));
}

// ── Serialization ─────────────────────────────────────────────────────────────

namespace {

void append_indent(std::string& out, int indent, int depth) {
    out += '\n';
    for (int i = 0; i < indent * depth; ++i)
        out += ' ';
}

// Escape a string for JSON output
std::string escape_string(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b";  break;
        case '\f': out += "\\f";  break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
            if (c < 0x20) {
                // Control character — emit \uXXXX
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out += static_cast<char>(c);
            }
            break;
        }
    }
    out += '"';
    return out;
}

} // anonymous namespace

std::string JsonValue::dump_impl(int indent, int depth) const {
    std::string out;
    switch (type_) {
    case JsonType::Null:
        out = "null";
        break;
    case JsonType::Bool:
        out = std::get<bool>(value_) ? "true" : "false";
        break;
    case JsonType::Number: {
        double d = std::get<double>(value_);
        // Produce integer representation if the value is a whole number
        if (d == std::floor(d) && std::isfinite(d) &&
            d >= -9007199254740992.0 && d <= 9007199254740992.0) {
            out = std::to_string(static_cast<long long>(d));
        } else {
            std::ostringstream oss;
            oss.precision(17);
            oss << d;
            out = oss.str();
        }
        break;
    }
    case JsonType::String:
        out = escape_string(std::get<std::string>(value_));
        break;
    case JsonType::Array: {
        const auto& arr = std::get<std::vector<JsonValue>>(value_);
        if (arr.empty()) {
            out = "[]";
            break;
        }
        out = '[';
        bool first = true;
        for (const auto& el : arr) {
            if (!first) out += ',';
            if (indent >= 0) append_indent(out, indent, depth + 1);
            out += el.dump_impl(indent, depth + 1);
            first = false;
        }
        if (indent >= 0) append_indent(out, indent, depth);
        out += ']';
        break;
    }
    case JsonType::Object: {
        const auto& obj = std::get<std::unordered_map<std::string, JsonValue>>(value_);
        if (obj.empty()) {
            out = "{}";
            break;
        }
        out = '{';
        bool first = true;
        for (const auto& [k, v] : obj) {
            if (!first) out += ',';
            if (indent >= 0) append_indent(out, indent, depth + 1);
            out += escape_string(k);
            out += ':';
            if (indent >= 0) out += ' ';
            out += v.dump_impl(indent, depth + 1);
            first = false;
        }
        if (indent >= 0) append_indent(out, indent, depth);
        out += '}';
        break;
    }
    }
    return out;
}

std::string JsonValue::dump(int indent) const {
    return dump_impl(indent, 0);
}

// ── Recursive-descent parser ──────────────────────────────────────────────────

namespace {

struct Parser {
    const char* pos;
    const char* end;
    const char* base; // start of input, for error messages

    explicit Parser(std::string_view sv)
        : pos(sv.data()), end(sv.data() + sv.size()), base(sv.data()) {}

    [[noreturn]] void error(const char* msg) const {
        std::string err = "JSON parse error at position ";
        err += std::to_string(static_cast<ptrdiff_t>(pos - base));
        err += ": ";
        err += msg;
        throw std::runtime_error(err);
    }

    void skip_whitespace() {
        while (pos < end && (*pos == ' ' || *pos == '\t' || *pos == '\r' || *pos == '\n'))
            ++pos;
    }

    char peek() const {
        if (pos >= end) return '\0';
        return *pos;
    }

    char consume() {
        if (pos >= end) error("unexpected end of input");
        return *pos++;
    }

    void expect(char c) {
        char got = consume();
        if (got != c) error("unexpected character");
    }

    // Parse a hex digit; returns 0-15 or errors
    unsigned hex_digit() {
        char c = consume();
        if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c - 'a' + 10);
        if (c >= 'A' && c <= 'F') return static_cast<unsigned>(c - 'A' + 10);
        error("invalid hex digit in \\u escape");
    }

    // Append a UTF-8 encoding of codepoint to str
    static void append_utf8(std::string& s, uint32_t cp) {
        if (cp < 0x80) {
            s += static_cast<char>(cp);
        } else if (cp < 0x800) {
            s += static_cast<char>(0xC0 | (cp >> 6));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            s += static_cast<char>(0xE0 | (cp >> 12));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            s += static_cast<char>(0xF0 | (cp >> 18));
            s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    std::string parse_string() {
        expect('"');
        std::string result;
        while (true) {
            if (pos >= end) error("unterminated string");
            char c = *pos++;
            if (c == '"') break;
            if (c == '\\') {
                if (pos >= end) error("unterminated escape sequence");
                char esc = *pos++;
                switch (esc) {
                case '"':  result += '"';  break;
                case '\\': result += '\\'; break;
                case '/':  result += '/';  break;
                case 'b':  result += '\b'; break;
                case 'f':  result += '\f'; break;
                case 'n':  result += '\n'; break;
                case 'r':  result += '\r'; break;
                case 't':  result += '\t'; break;
                case 'u': {
                    uint32_t cp = 0;
                    cp = (hex_digit() << 12) | (hex_digit() << 8) |
                         (hex_digit() << 4) | hex_digit();
                    // Handle surrogate pairs
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        // High surrogate — expect \uXXXX low surrogate
                        if (pos + 1 < end && *pos == '\\' && *(pos+1) == 'u') {
                            pos += 2;
                            uint32_t lo = (hex_digit() << 12) | (hex_digit() << 8) |
                                          (hex_digit() << 4) | hex_digit();
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            } else {
                                error("invalid surrogate pair");
                            }
                        } else {
                            error("lone high surrogate");
                        }
                    }
                    append_utf8(result, cp);
                    break;
                }
                default:
                    error("unknown escape sequence");
                }
            } else if (static_cast<unsigned char>(c) < 0x20) {
                error("unescaped control character in string");
            } else {
                result += c;
            }
        }
        return result;
    }

    JsonValue parse_number() {
        const char* start = pos;
        if (peek() == '-') ++pos;
        if (pos >= end || (*pos < '0' || *pos > '9')) error("invalid number");
        while (pos < end && *pos >= '0' && *pos <= '9') ++pos;
        if (pos < end && *pos == '.') {
            ++pos;
            if (pos >= end || *pos < '0' || *pos > '9') error("invalid number: no digit after '.'");
            while (pos < end && *pos >= '0' && *pos <= '9') ++pos;
        }
        if (pos < end && (*pos == 'e' || *pos == 'E')) {
            ++pos;
            if (pos < end && (*pos == '+' || *pos == '-')) ++pos;
            if (pos >= end || *pos < '0' || *pos > '9') error("invalid number: no digit in exponent");
            while (pos < end && *pos >= '0' && *pos <= '9') ++pos;
        }
        // Convert using strtod
        std::string num_str(start, static_cast<size_t>(pos - start));
        char* endptr = nullptr;
        double val = std::strtod(num_str.c_str(), &endptr);
        if (endptr != num_str.c_str() + num_str.size())
            error("malformed number");
        return JsonValue(val);
    }

    JsonValue parse_array() {
        expect('[');
        skip_whitespace();
        std::vector<JsonValue> arr;
        if (peek() == ']') { ++pos; return JsonValue(std::move(arr)); }
        while (true) {
            skip_whitespace();
            arr.push_back(parse_value());
            skip_whitespace();
            char c = peek();
            if (c == ']') { ++pos; break; }
            if (c != ',') error("expected ',' or ']' in array");
            ++pos;
        }
        return JsonValue(std::move(arr));
    }

    JsonValue parse_object() {
        expect('{');
        skip_whitespace();
        std::unordered_map<std::string, JsonValue> obj;
        if (peek() == '}') { ++pos; return JsonValue(std::move(obj)); }
        while (true) {
            skip_whitespace();
            if (peek() != '"') error("expected string key in object");
            std::string key = parse_string();
            skip_whitespace();
            expect(':');
            skip_whitespace();
            obj[std::move(key)] = parse_value();
            skip_whitespace();
            char c = peek();
            if (c == '}') { ++pos; break; }
            if (c != ',') error("expected ',' or '}' in object");
            ++pos;
        }
        return JsonValue(std::move(obj));
    }

    JsonValue parse_value() {
        skip_whitespace();
        char c = peek();
        if (c == '\0') error("unexpected end of input");
        if (c == 'n') {
            if (pos + 4 > end || std::strncmp(pos, "null", 4) != 0)
                error("expected 'null'");
            pos += 4;
            return JsonValue();
        }
        if (c == 't') {
            if (pos + 4 > end || std::strncmp(pos, "true", 4) != 0)
                error("expected 'true'");
            pos += 4;
            return JsonValue(true);
        }
        if (c == 'f') {
            if (pos + 5 > end || std::strncmp(pos, "false", 5) != 0)
                error("expected 'false'");
            pos += 5;
            return JsonValue(false);
        }
        if (c == '"') return JsonValue(parse_string());
        if (c == '[') return parse_array();
        if (c == '{') return parse_object();
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        error("unexpected character");
    }
};

} // anonymous namespace

JsonValue JsonValue::parse(std::string_view json) {
    Parser p(json);
    JsonValue result = p.parse_value();
    p.skip_whitespace();
    if (p.pos != p.end)
        p.error("trailing garbage after JSON value");
    return result;
}

} // namespace rtf
