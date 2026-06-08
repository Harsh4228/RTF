#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace rtf {

/// Wire format: [4 bytes LE: total_len][2 bytes LE: type_id][payload bytes]
/// total_len includes the 6-byte header.
struct Message {
    uint16_t             type{0};
    std::vector<std::byte> payload;

    /// Serialise the message to a flat byte buffer ready to send.
    [[nodiscard]] std::vector<std::byte> serialize() const;

    /// Try to deserialise one message from the front of `data`.
    /// On success, `consumed` is set to the number of bytes consumed and the
    /// Message is returned.  Returns std::nullopt when more data is needed.
    static std::optional<Message> deserialize(std::span<const std::byte> data,
                                              size_t& consumed);
};

} // namespace rtf
