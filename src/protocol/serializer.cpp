#include "rtf/protocol/serializer.hpp"

#include <cstring>
#include <stdexcept>

namespace rtf {

// ── Serializer ────────────────────────────────────────────────────────────────

Serializer& Serializer::write_u8(uint8_t v) {
    buf_.push_back(static_cast<std::byte>(v));
    return *this;
}

Serializer& Serializer::write_u16(uint16_t v) {
    buf_.push_back(static_cast<std::byte>( v       & 0xFF));
    buf_.push_back(static_cast<std::byte>((v >> 8) & 0xFF));
    return *this;
}

Serializer& Serializer::write_u32(uint32_t v) {
    buf_.push_back(static_cast<std::byte>( v        & 0xFF));
    buf_.push_back(static_cast<std::byte>((v >>  8) & 0xFF));
    buf_.push_back(static_cast<std::byte>((v >> 16) & 0xFF));
    buf_.push_back(static_cast<std::byte>((v >> 24) & 0xFF));
    return *this;
}

Serializer& Serializer::write_string(std::string_view s) {
    if (s.size() > 0xFFFF)
        throw std::runtime_error("rtf::Serializer::write_string: string too long");

    const auto len = static_cast<uint16_t>(s.size());
    write_u16(len);

    const auto* src = reinterpret_cast<const std::byte*>(s.data());
    buf_.insert(buf_.end(), src, src + s.size());
    return *this;
}

std::vector<std::byte> Serializer::take() {
    return std::move(buf_);
}

std::span<const std::byte> Serializer::view() const noexcept {
    return {buf_.data(), buf_.size()};
}

// ── Deserializer ──────────────────────────────────────────────────────────────

Deserializer::Deserializer(std::span<const std::byte> data)
    : data_(data) {}

uint8_t Deserializer::read_u8() {
    if (!ok_ || pos_ + 1 > data_.size()) {
        ok_ = false;
        return 0;
    }
    return static_cast<uint8_t>(data_[pos_++]);
}

uint16_t Deserializer::read_u16() {
    if (!ok_ || pos_ + 2 > data_.size()) {
        ok_ = false;
        return 0;
    }
    const uint16_t v =
          static_cast<uint16_t>(data_[pos_    ])
        | static_cast<uint16_t>(static_cast<uint16_t>(data_[pos_ + 1]) << 8);
    pos_ += 2;
    return v;
}

uint32_t Deserializer::read_u32() {
    if (!ok_ || pos_ + 4 > data_.size()) {
        ok_ = false;
        return 0;
    }
    const uint32_t v =
          static_cast<uint32_t>(data_[pos_    ])
        | (static_cast<uint32_t>(data_[pos_ + 1]) <<  8)
        | (static_cast<uint32_t>(data_[pos_ + 2]) << 16)
        | (static_cast<uint32_t>(data_[pos_ + 3]) << 24);
    pos_ += 4;
    return v;
}

std::string Deserializer::read_string() {
    const uint16_t len = read_u16();
    if (!ok_ || pos_ + len > data_.size()) {
        ok_ = false;
        return {};
    }
    const auto* src = reinterpret_cast<const char*>(data_.data() + pos_);
    std::string s(src, len);
    pos_ += len;
    return s;
}

bool Deserializer::ok() const noexcept {
    return ok_;
}

} // namespace rtf
