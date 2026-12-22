#include "trust/ed25519.h"

#include <cstring>
#include <vector>

extern "C" {
#include "trust/third_party/tweetnacl.h"
}

#include <fcntl.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <cstdlib>
#endif

// TweetNaCl's keypair entry points reference this symbol. EdgeFlow only ever
// verifies signatures in production; the symbol is still required at link time.
extern "C" void randombytes(unsigned char* data, unsigned long long size) {
#if defined(__APPLE__) || defined(__FreeBSD__)
    arc4random_buf(data, static_cast<std::size_t>(size));
#else
    int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) {
        std::memset(data, 0, static_cast<std::size_t>(size));
        return;
    }
    std::size_t offset = 0;
    while (offset < size) {
        const ssize_t got = ::read(fd, data + offset, static_cast<std::size_t>(size) - offset);
        if (got <= 0) break;
        offset += static_cast<std::size_t>(got);
    }
    ::close(fd);
#endif
}

namespace edgeflow::trust {

bool verify_ed25519(
    const std::uint8_t public_key[32],
    const std::uint8_t* message,
    std::size_t message_size,
    const std::uint8_t signature[64]) {
    if (public_key == nullptr || signature == nullptr ||
        (message == nullptr && message_size != 0)) {
        return false;
    }
    std::vector<unsigned char> signed_message(64 + message_size);
    std::memcpy(signed_message.data(), signature, 64);
    if (message_size != 0) {
        std::memcpy(signed_message.data() + 64, message, message_size);
    }
    std::vector<unsigned char> opened(64 + message_size);
    unsigned long long opened_size = 0;
    const int rc = crypto_sign_open(
        opened.data(), &opened_size, signed_message.data(),
        static_cast<unsigned long long>(signed_message.size()), public_key);
    return rc == 0 && opened_size == message_size;
}

}  // namespace edgeflow::trust
