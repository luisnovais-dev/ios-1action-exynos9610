/*
 * sap_store_crypto: the one cryptographic helper the vendored apple-auth store code calls
 * that is not in this fork's existing CommonCrypto shim: aes_cbc (AES-128/256-CBC, optional PKCS#7
 * padding). Written from scratch against Darwin's CCCrypt; see src/crypto/protocol.hpp for why
 * this fork does not vendor apple-auth's MbedTLS-backed protocol.hpp.
 * NOT TRIED ON A PHONE. Host test: core/tools/sapd-host-test.sh (KBSYNC routes).
 */
#include "crypto/protocol.hpp"

#include <CommonCrypto/CommonCryptor.h>

namespace apple_auth::crypto {

Bytes aes_cbc(ByteView input, ByteView key, ByteView iv, bool decrypt, bool padding) {
    require((key.size() == 16 || key.size() == 32) && iv.size() == 16 && input.size() <= INT_MAX,
            "Invalid AES dimensions");
    Bytes output(input.size() + 32);
    std::size_t moved = 0;
    const CCOperation operation = decrypt ? kCCDecrypt : kCCEncrypt;
    const CCOptions options = padding ? kCCOptionPKCS7Padding : 0;
    const CCCryptorStatus status = CCCrypt(operation,
                                           kCCAlgorithmAES,
                                           options,
                                           key.data(),
                                           key.size(),
                                           iv.data(),
                                           input.data(),
                                           input.size(),
                                           output.data(),
                                           output.size(),
                                           &moved);
    if (status != kCCSuccess) {
        throw Error(ErrorCode::invalid_data, "AES decryption or padding failed");
    }
    output.resize(moved);
    return output;
}

} // namespace apple_auth::crypto
