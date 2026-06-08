#pragma once

#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace rtf {

enum class JsonType { Null, Bool, Number, String, Array, Object };

class JsonValue {
public:
    // ── Constructors ──────────────────────────────────────────────────────────

    JsonValue();                                     // null
    JsonValue(std::nullptr_t);                       // null
    explicit JsonValue(bool v);
    explicit JsonValue(double v);
    explicit JsonValue(int v);
    explicit JsonValue(long long v);
    explicit JsonValue(std::string v);
    explicit JsonValue(std::string_view v);
    explicit JsonValue(const char* v);
    explicit JsonValue(std::vector<JsonValue> arr);
    explicit JsonValue(std::unordered_map<std::string, JsonValue> obj);

    // ── Type queries ──────────────────────────────────────────────────────────

    JsonType type() const noexcept;

    bool is_null()   const noexcept;
    bool is_bool()   const noexcept;
    bool is_number() const noexcept;
    bool is_string() const noexcept;
    bool is_array()  const noexcept;
    bool is_object() const noexcept;

    // ── Value accessors (throw if wrong type) ─────────────────────────────────

    bool        as_bool()   const;
    double      as_number() const;
    std::string as_string() const;

    const std::vector<JsonValue>&                     as_array()  const;
    const std::unordered_map<std::string, JsonValue>& as_object() const;

    // ── Object access (returns null JsonValue if key missing) ─────────────────

    const JsonValue& operator[](const std::string& key) const;
    JsonValue&       operator[](const std::string& key);

    // ── Array access ──────────────────────────────────────────────────────────

    const JsonValue& operator[](size_t idx) const;
    JsonValue&       operator[](size_t idx);

    bool contains(const std::string& key) const;

    // ── Serialization / parsing ───────────────────────────────────────────────

    /// Serialize to JSON string. indent=-1 → compact; indent>=0 → pretty.
    std::string dump(int indent = -1) const;

    /// Parse JSON string. Throws std::runtime_error on invalid input.
    static JsonValue parse(std::string_view json);

    // ── Factory helpers ───────────────────────────────────────────────────────

    static JsonValue object(std::initializer_list<std::pair<std::string, JsonValue>> pairs);
    static JsonValue array (std::initializer_list<JsonValue> items);

private:
    JsonType type_{JsonType::Null};

    std::variant<
        std::monostate,                                   // Null
        bool,                                             // Bool
        double,                                           // Number
        std::string,                                      // String
        std::vector<JsonValue>,                           // Array
        std::unordered_map<std::string, JsonValue>        // Object
    > value_;

    std::string dump_impl(int indent, int depth) const;

    // Null sentinel returned by const operator[] when key/index absent
    static const JsonValue& null_sentinel();
};

} // namespace rtf
