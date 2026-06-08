#include "rtf/protocol/message.hpp"

#include <cstring>

namespace rtf {

// ── Serialise ─────────────────────────────────────────────────────────────────

std::vector<std::byte> Message::serialize() const {
    // total_len = 4 (length field) + 2 (type field) + payload
    const uint32_t total = static_cast<uint32_t>(6u + payload.size());

    std::vector<std::byte> buf;
    buf.reserve(total);

    // 4-byte LE length
    buf.push_back(static_cast<std::byte>( total        & 0xFF));
    buf.push_back(static_cast<std::byte>((total >>  8) & 0xFF));
    buf.push_back(static_cast<std::byte>((total >> 16) & 0xFF));
    buf.push_back(static_cast<std::byte>((total >> 24) & 0xFF));

    // 2-byte LE type
    buf.push_back(static_cast<std::byte>( type       & 0xFF));
    buf.push_back(static_cast<std::byte>((type >> 8) & 0xFF));

    // payload
    buf.insert(buf.end(), payload.begin(), payload.end());
    return buf;
}

// ── Deserialise ───────────────────────────────────────────────────────────────

std::optional<Message> Message::deserialize(std::span<const std::byte> data,
                                             size_t& consumed) {
    constexpr size_t kHeaderSize = 6; // 4 (len) + 2 (type)

    if (data.size() < kHeaderSize)
        return std::nullopt;

    // Read 4-byte LE total_len
    uint32_t total_len =
          (static_cast<uint32_t>(data[0]))
        | (static_cast<uint32_t>(data[1]) <<  8)
        | (static_cast<uint32_t>(data[2]) << 16)
        | (static_cast<uint32_t>(data[3]) << 24);

    if (total_len < kHeaderSize)
        return std::nullopt; // malformed

    if (data.size() < total_len)
        return std::nullopt; // need more data

    // Read 2-byte LE type
    uint16_t type_id =
          (static_cast<uint16_t>(data[4]))
        | (static_cast<uint16_t>(data[5]) << 8);

    Message msg;
    msg.type = type_id;

    const size_t payload_len = total_len - kHeaderSize;
    msg.payload.resize(payload_len);
    std::memcpy(msg.payload.data(), data.data() + kHeaderSize, payload_len);

    consumed = total_len;
    return msg;
}

} // namespace rtf
