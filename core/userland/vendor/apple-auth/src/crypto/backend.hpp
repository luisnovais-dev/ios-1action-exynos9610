#pragma once
/*
 * NOT vendored from apple-auth: this fork's own stand-in for its src/crypto/backend.hpp (MbedTLS),
 * just enough for the vendored src/adi/core.cpp to compile against Darwin's own CommonCrypto
 * instead (core/userland/src/inject_anisette_crypto.cpp has the rest; see
 * core/userland/vendor/apple-auth/README.md for why MbedTLS is not needed here).
 */
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace apple_auth::crypto {

inline void check(int status, const char* message) {
    if (status != 0) {
        throw std::runtime_error(message);
    }
}

inline void wipe(void* data, std::size_t size) noexcept {
    if (size != 0) {
        volatile auto* p = static_cast<volatile std::uint8_t*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            p[i] = 0;
        }
    }
}

// Defined in core/userland/src/inject_anisette_crypto.cpp (Security.framework's SecRandomCopyBytes).
void random(std::span<std::uint8_t> output);

} // namespace apple_auth::crypto

/*
 * Textbook base64 (RFC 4648, table only, no padding surprises), standing in for the one MbedTLS
 * call src/adi/core.cpp makes; not a cryptographic primitive and not apple-auth's expression of it.
 */
inline int mbedtls_base64_encode(unsigned char* dst, std::size_t dlen, std::size_t* olen,
                                 const unsigned char* src, std::size_t slen) {
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const std::size_t needed = 4 * ((slen + 2) / 3);
    *olen = needed;
    if (slen == 0) {
        return 0;
    }
    if (dst == nullptr || dlen < needed) {
        return -1; // MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL, by value, not by name: that header is not included
    }
    std::size_t in = 0, out = 0;
    while (in + 3 <= slen) {
        const std::uint32_t n = (src[in] << 16) | (src[in + 1] << 8) | src[in + 2];
        dst[out++] = static_cast<unsigned char>(table[(n >> 18) & 0x3F]);
        dst[out++] = static_cast<unsigned char>(table[(n >> 12) & 0x3F]);
        dst[out++] = static_cast<unsigned char>(table[(n >> 6) & 0x3F]);
        dst[out++] = static_cast<unsigned char>(table[n & 0x3F]);
        in += 3;
    }
    const std::size_t left = slen - in;
    if (left == 1) {
        const std::uint32_t n = src[in] << 16;
        dst[out++] = static_cast<unsigned char>(table[(n >> 18) & 0x3F]);
        dst[out++] = static_cast<unsigned char>(table[(n >> 12) & 0x3F]);
        dst[out++] = '=';
        dst[out++] = '=';
    } else if (left == 2) {
        const std::uint32_t n = (src[in] << 16) | (src[in + 1] << 8);
        dst[out++] = static_cast<unsigned char>(table[(n >> 18) & 0x3F]);
        dst[out++] = static_cast<unsigned char>(table[(n >> 12) & 0x3F]);
        dst[out++] = static_cast<unsigned char>(table[(n >> 6) & 0x3F]);
        dst[out++] = '=';
    }
    return 0;
}
