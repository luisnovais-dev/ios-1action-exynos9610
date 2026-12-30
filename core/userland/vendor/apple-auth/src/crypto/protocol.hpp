// NOT vendored from apple-auth: this fork's own stand-in for its src/crypto/protocol.hpp
// (MbedTLS-backed), for the vendored src/store/** KBSYNC code. Only the helpers the store code
// calls are declared here; aes_cbc is implemented in core/userland/src/sap_store_crypto.cpp on
// Darwin's CommonCrypto, like the rest of this fork's crypto shim.
#pragma once

#include "apple_auth/core.hpp"
#include "crypto/backend.hpp"

#include <climits>
#include <string>

namespace apple_auth::crypto {

inline void require(bool valid, const std::string& message) {
    if (!valid) {
        throw Error(ErrorCode::invalid_data, message);
    }
}

inline Bytes random_bytes(std::size_t size) {
    require(size <= INT_MAX, "Random buffer exceeds limit");
    Bytes output(size);
    random(output);
    return output;
}

// AES-128/256-CBC; decrypt + padding selects PKCS#7 (CommonCrypto's kCCOptionPKCS7Padding).
Bytes aes_cbc(ByteView input, ByteView key, ByteView iv, bool decrypt, bool padding);

} // namespace apple_auth::crypto
