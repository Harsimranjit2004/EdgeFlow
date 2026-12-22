#pragma once

#include <cstddef>
#include <cstdint>

namespace edgeflow::trust {

// Ed25519 signature verification over the vendored TweetNaCl public-domain
// implementation (core/src/trust/third_party/tweetnacl.{c,h}).
bool verify_ed25519(
    const std::uint8_t public_key[32],
    const std::uint8_t* message,
    std::size_t message_size,
    const std::uint8_t signature[64]);

}  // namespace edgeflow::trust
