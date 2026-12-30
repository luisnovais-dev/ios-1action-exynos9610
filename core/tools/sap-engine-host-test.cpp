// Host test for the SAP-200 engine: this fork's sap_certificate.cpp plus the vendored apple-auth
// src/sap/session.cpp (MIT, pin 98c862f), linked with the fork's CommonCrypto shim and ADI sources.
// Driven by core/tools/sap-engine-host-test.sh: a synthetic RSA-2048 chain (generated there with
// openssl, with Apple's SAP marker OID 1.2.840.113635.100.6.12.2 = ASN1:NULL on the leaf) is packed
// in Apple's container, parsed and checked, rsa_public() is compared with Python's pow(), and a
// SapSession built with fixed entropy must produce the 354-byte SAP-200 setup request.
// Not a phone test; for a real Apple setup handshake see sap-online-host-test.mm.
#include "sap/certificate.hpp"
#include "apple_auth/core.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using apple_auth::Bytes;
using apple_auth::ByteView;

static Bytes read_file(const char *path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "sap-engine-host-test: cannot read %s\n", path);
        std::exit(2);
    }
    return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static std::string hex(const std::uint8_t *data, std::size_t size)
{
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2);
    for (std::size_t i = 0; i < size; i++) {
        out.push_back(digits[data[i] >> 4]);
        out.push_back(digits[data[i] & 15]);
    }
    return out;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: sap-engine-host-test CONTAINER [RSA-INPUT] [--session]\n");
        return 2;
    }
    const Bytes container = read_file(argv[1]);
    try {
        const auto parameters = apple_auth::detail::sap::certificate_parameters(ByteView(container));
        std::printf("modulus=%s\n", hex(parameters.modulus.data(), parameters.modulus.size()).c_str());
        std::printf("identifier=%s\n", hex(parameters.identifier.data(), parameters.identifier.size()).c_str());
        if (argc >= 3 && std::strcmp(argv[2], "--session") != 0) {
            const Bytes input = read_file(argv[2]);
            const auto value = apple_auth::detail::sap::rsa_public(ByteView(input), ByteView(parameters.modulus));
            std::printf("rsa=%s\n", hex(value.data(), value.size()).c_str());
        }
        if (argc >= 3 && (std::strcmp(argv[2], "--session") == 0 ||
                          (argc >= 4 && std::strcmp(argv[3], "--session") == 0))) {
            apple_auth::SapEntropy entropy{};
            entropy.initial.fill(0x11);
            entropy.profile.fill(0x22);
            entropy.certificate.fill(0x33);
            apple_auth::SapSession session(ByteView(container), apple_auth::SapPlatform::macos, entropy);
            const auto request = session.request();
            const bool prefix_ok = request.size() >= 10 && request[0] == 1 && request[1] == 8 &&
                                   std::equal(request.begin() + 2, request.begin() + 10,
                                              parameters.identifier.begin());
            std::printf("request_length=%zu\n", request.size());
            std::printf("request_prefix_ok=%d\n", prefix_ok ? 1 : 0);
            std::printf("request=%s\n", hex(request.data(), request.size()).c_str());
            std::printf("ready_before_finish=%d\n", session.ready() ? 1 : 0);
        }
    } catch (const std::exception &error) {
        std::printf("error=%s\n", error.what());
        return 1;
    }
    return 0;
}
