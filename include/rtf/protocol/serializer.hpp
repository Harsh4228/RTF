#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rtf {

/// Builds a binary payload in little-endian byte order.
class Serializer {
public:
    Serializer& write_u8(uint8_t v);
    Serializer& write_u16(uint16_t v);
    Serializer& write_u32(uint32_t v);

    /// Writes a 2-byte LE length prefix followed by the string bytes.
    Serializer& write_string(std::string_view s);

    /// Move the accumulated buffer out (leaves the Serializer empty).
    std::vector<std::byte> take();

    /// Read-only view of the current buffer.
    [[nodiscard]] std::span<const std::byte> view() const noexcept;

private:
    std::vector<std::byte> buf_;
};

// ─────────────────────────────────────────────────────────────────────────────

/// Reads values from a binary payload in little-endian byte order.
class Deserializer {
public:
    explicit Deserializer(std::span<const std::byte> data);

    uint8_t     read_u8();
    uint16_t    read_u16();
    uint32_t    read_u32();

    /// Reads a 2-byte LE length-prefixed string.
    std::string read_string();

    /// Returns false if any read has gone out of bounds.
    [[nodiscard]] bool ok() const noexcept;

private:
    std::span<const std::byte> data_;
    size_t                     pos_{0};
    bool                       ok_{true};
};

} // namespace rtf
