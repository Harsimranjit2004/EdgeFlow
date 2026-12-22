#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace edgeflow::model {

// Minimal SHA-256 for content identity in model management (no external deps).
class Sha256 {
public:
    Sha256();
    void update(const void* data, std::size_t size);
    std::string hex_digest(); // lowercase 64-char hex

private:
    void transform(const std::uint8_t block[64]);

    std::uint32_t state_[8];
    std::uint64_t bit_length_ = 0;
    std::uint8_t buffer_[64];
    std::size_t buffer_size_ = 0;
};

// Hashes a file in binary mode. Returns false when the file cannot be read.
bool sha256_file(const std::string& path, std::string* out_hex, std::uint64_t* out_size);

// Returns true when `text` is exactly 64 lowercase hex characters.
bool is_sha256_hex(const std::string& text);

}  // namespace edgeflow::model
