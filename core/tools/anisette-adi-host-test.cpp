// Host link/run check for core/userland/vendor/apple-auth (the ADI module) plus this fork's own
// CommonCrypto crypto shim (core/userland/src/inject_anisette_crypto.cpp). Not a phone test, and
// not a real provisioning attempt: the "challenge" is 8 made-up bytes, not a genuine SPIM blob from
// gsa.apple.com, so apple_auth::Error "SPIM challenge framing or authentication is invalid" is the
// PASSING result -- it means the vendored code ran its real validation (AES/SHA through our own
// CommonCrypto backend) far enough to reject a bad input on its own terms, with no crash and no
// undefined symbol. See core/tools/anisette-adi-host-test.sh and
// core/userland/vendor/apple-auth/README.md.
#include "apple_auth/core.hpp"
#include <cstdio>
#include <cstring>
#include <vector>

int main() {
    using namespace apple_auth;
    try {
        HardwareId hw{};
        hw.fill(0x42);
        std::vector<std::uint8_t> challenge(8, 0x11);
        ProvisioningSession session(challenge, hw, 1798000000u, ProfilePlatform::mac);
        auto req = session.request();
        std::fprintf(stderr, "anisette-adi-host-test: FAILED (a made-up challenge should not validate): "
                             "request() produced %zu bytes\n", req.size());
        return 1;
    } catch (const Error& e) {
        const auto expect = "SPIM challenge framing or authentication is invalid";
        const bool ok = std::strcmp(e.what(), expect) == 0;
        std::fprintf(stderr, "anisette-adi-host-test: %s: apple_auth::Error (code %d): %s\n",
                     ok ? "ok" : "FAILED (unexpected message)", static_cast<int>(e.code()), e.what());
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "anisette-adi-host-test: FAILED (unexpected exception): %s\n", e.what());
        return 1;
    }
}
