/*
 * sap_certificate: this fork's own implementation of the two SAP-200 public-key operations that
 * apple-auth's src/sap/certificate.cpp (MIT, pin 98c862f) implements with MbedTLS:
 *   - certificate_parameters(): unpack Apple's SAP certificate container, check the chain, the
 *     Apple marker extension and the leaf key, and return the leaf RSA modulus and 8-byte key id;
 *   - rsa_public(): the raw RSA public operation (e = 65537) used by the SAP-200 setup request.
 * Upstream uses mbedtls_x509_crt/mbedtls_mpi; this fork already runs on Darwin's CommonCrypto for
 * the symmetric primitives, so this file carries a small DER reader and a big-integer modpow of its
 * own instead of adding MbedTLS. The certificate layout and the validation rules are protocol facts
 * documented in docs/troika/FAIRPLAY-APPSTORE.md; no MbedTLS or Apple code was copied.
 *
 * NOT TRIED ON A PHONE. Host test: core/tools/sap-certificate-host-test.sh.
 */
#include "sap/certificate.hpp"
#include "sap/data/certificate.hpp"
#include "adi/internal.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace apple_auth::detail::sap {
namespace {
[[noreturn]] void fail(const char* what) { throw std::invalid_argument(what); }

// ---- DER reader: definite lengths only, enough for X.509 certificates and RSA public keys ----

struct Element {
    std::uint8_t tag;
    ByteView value;
    ByteView raw;
};

Element read_element(ByteView in, std::size_t& offset) {
    if (offset >= in.size()) fail("Truncated DER element");
    const std::size_t start = offset;
    const std::uint8_t tag = in[offset++];
    if ((tag & 0x1f) == 0x1f) fail("Unsupported multi-byte DER tag");
    if (offset >= in.size()) fail("Truncated DER length");
    const std::uint8_t first = in[offset++];
    std::size_t length = 0;
    if (first < 0x80) {
        length = first;
    } else {
        const std::size_t count = first & 0x7f;
        if (count == 0 || count > 4) fail("Unsupported DER length");
        for (std::size_t i = 0; i < count; i++) {
            if (offset >= in.size()) fail("Truncated DER length");
            length = (length << 8) | in[offset++];
        }
    }
    if (length > in.size() - offset) fail("DER length exceeds its container");
    Element element{tag, in.subspan(offset, length), in.subspan(start, offset + length - start)};
    offset += length;
    return element;
}

std::vector<Element> children(ByteView value) {
    std::vector<Element> result;
    std::size_t offset = 0;
    while (offset < value.size()) result.push_back(read_element(value, offset));
    return result;
}

struct Certificate {
    ByteView der, tbs, signature, serial, modulus, exponent;
    std::vector<std::uint8_t> signature_oid;
};

Certificate parse_certificate(ByteView der) {
    Certificate cert{};
    cert.der = der;
    std::size_t offset = 0;
    Element outer = read_element(der, offset);
    if (offset != der.size() || outer.tag != 0x30) fail("Certificate is not a DER SEQUENCE");
    auto top = children(outer.value);
    if (top.size() != 3 || top[0].tag != 0x30 || top[1].tag != 0x30 || top[2].tag != 0x03)
        fail("Unsupported certificate structure");
    cert.tbs = top[0].raw;
    auto sig_alg = children(top[1].value);
    if (sig_alg.empty() || sig_alg[0].tag != 0x06) fail("Certificate has no signature algorithm OID");
    cert.signature_oid.assign(sig_alg[0].value.begin(), sig_alg[0].value.end());
    ByteView bits = top[2].value;
    if (bits.empty() || bits[0] != 0) fail("Unsupported certificate signature bit string");
    cert.signature = bits.subspan(1);

    auto tbs = children(top[0].value);
    std::size_t i = 0;
    if (!tbs.empty() && (tbs[0].tag & 0xc0) == 0x80) i = 1;  // [0] EXPLICIT version
    if (i >= tbs.size() || tbs[i].tag != 0x02) fail("Certificate has no serial number");
    ByteView serial = tbs[i].value;
    while (serial.size() > 1 && serial[0] == 0) serial = serial.subspan(1);
    cert.serial = serial;
    i++;  // signature algorithm; issuer, validity, subject and SPKI follow
    if (i + 4 >= tbs.size()) fail("Truncated TBSCertificate");
    i += 4;  // issuer, validity, subject, subjectPublicKeyInfo
    const Element& spki = tbs[i];
    if (spki.tag != 0x30) fail("Certificate has no SubjectPublicKeyInfo");
    auto spki_parts = children(spki.value);
    if (spki_parts.size() != 2 || spki_parts[0].tag != 0x30 || spki_parts[1].tag != 0x03)
        fail("Unsupported SubjectPublicKeyInfo");
    auto key_alg = children(spki_parts[0].value);
    static const std::uint8_t rsa_oid[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01};
    if (key_alg.empty() || key_alg[0].tag != 0x06 || key_alg[0].value.size() != sizeof(rsa_oid) ||
        !std::equal(key_alg[0].value.begin(), key_alg[0].value.end(), rsa_oid))
        fail("SAP certificate key is not RSA");
    ByteView key_bits = spki_parts[1].value;
    if (key_bits.empty() || key_bits[0] != 0) fail("Unsupported RSA key bit string");
    std::size_t key_offset = 0;
    Element key_seq = read_element(key_bits.subspan(1), key_offset);
    if (key_seq.tag != 0x30 || key_offset != key_bits.size() - 1) fail("Unsupported RSA public key");
    auto rsa = children(key_seq.value);
    if (rsa.size() != 2 || rsa[0].tag != 0x02 || rsa[1].tag != 0x02) fail("Unsupported RSA public key");
    ByteView modulus = rsa[0].value;
    while (modulus.size() > 1 && modulus[0] == 0) modulus = modulus.subspan(1);
    ByteView exponent = rsa[1].value;
    while (exponent.size() > 1 && exponent[0] == 0) exponent = exponent.subspan(1);
    cert.modulus = modulus;
    cert.exponent = exponent;
    return cert;
}

// ---- Big unsigned integers: little-endian 32-bit limbs, enough for RSA-2048/4096 public ops ----

using Limbs = std::vector<std::uint32_t>;

Limbs limbs_from_bytes(ByteView bytes) {
    Limbs out((bytes.size() + 3) / 4, 0);
    for (std::size_t i = 0; i < bytes.size(); i++) {
        const std::size_t position = bytes.size() - 1 - i;
        out[position / 4] |= static_cast<std::uint32_t>(bytes[i]) << (8 * (position % 4));
    }
    while (!out.empty() && out.back() == 0) out.pop_back();
    return out;
}

std::vector<std::uint8_t> limbs_to_bytes(const Limbs& value, std::size_t count) {
    std::vector<std::uint8_t> out(count, 0);
    for (std::size_t i = 0; i < count; i++) {
        const std::size_t position = count - 1 - i;
        if (position / 4 < value.size()) out[i] = static_cast<std::uint8_t>((value[position / 4] >> (8 * (position % 4))) & 0xff);
    }
    return out;
}

int compare(const Limbs& left, const Limbs& right) {
    if (left.size() != right.size()) return left.size() < right.size() ? -1 : 1;
    for (std::size_t i = left.size(); i-- > 0;) {
        if (left[i] != right[i]) return left[i] < right[i] ? -1 : 1;
    }
    return 0;
}

void subtract(Limbs& left, const Limbs& right) {
    std::uint64_t borrow = 0;
    for (std::size_t i = 0; i < left.size(); i++) {
        const std::uint64_t lhs = left[i];
        const std::uint64_t rhs = static_cast<std::uint64_t>(i < right.size() ? right[i] : 0) + borrow;
        if (lhs < rhs) {
            left[i] = static_cast<std::uint32_t>((std::uint64_t(1) << 32) + lhs - rhs);
            borrow = 1;
        } else {
            left[i] = static_cast<std::uint32_t>(lhs - rhs);
            borrow = 0;
        }
    }
}

Limbs multiply(const Limbs& left, const Limbs& right) {
    Limbs out(left.size() + right.size() + 1, 0);
    for (std::size_t i = 0; i < left.size(); i++) {
        unsigned __int128 carry = 0;
        for (std::size_t j = 0; j < right.size(); j++) {
            unsigned __int128 current = static_cast<unsigned __int128>(left[i]) * right[j] + out[i + j] + carry;
            out[i + j] = static_cast<std::uint32_t>(current);
            carry = current >> 32;
        }
        std::size_t k = i + right.size();
        while (carry != 0) {
            unsigned __int128 current = static_cast<unsigned __int128>(out[k]) + carry;
            out[k] = static_cast<std::uint32_t>(current);
            carry = current >> 32;
            k++;
        }
    }
    while (!out.empty() && out.back() == 0) out.pop_back();
    return out;
}

// (a * b) mod m, by schoolbook multiplication and bitwise long reduction: simple and auditable,
// and only called a couple of dozen times (setup and chain verification), never per signature.
Limbs modmul(const Limbs& left, const Limbs& right, const Limbs& modulus) {
    const Limbs product = multiply(left, right);
    Limbs remainder(modulus.size(), 0);
    for (std::size_t bit = product.size() * 32; bit-- > 0;) {
        std::uint32_t carry = (product[bit / 32] >> (bit % 32)) & 1;
        for (std::size_t i = 0; i < remainder.size(); i++) {
            const std::uint32_t next = remainder[i] >> 31;
            remainder[i] = (remainder[i] << 1) | carry;
            carry = next;
        }
        if (carry != 0 || compare(remainder, modulus) >= 0) subtract(remainder, modulus);
    }
    while (!remainder.empty() && remainder.back() == 0) remainder.pop_back();
    return remainder;
}

Limbs modpow(Limbs base, const Limbs& exponent, const Limbs& modulus) {
    Limbs result{1};
    for (std::size_t bit = exponent.size() * 32; bit-- > 0;) {
        result = modmul(result, result, modulus);
        if ((exponent[bit / 32] >> (bit % 32)) & 1) result = modmul(result, base, modulus);
    }
    return result;
}

// EMSA-PKCS1-v1_5 signature check for the two hashes SAP certificates use.
bool verify_signature(const Certificate& child, const Certificate& issuer) {
    std::vector<std::uint8_t> digest_info;
    static const std::uint8_t sha1_oid[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x05};
    static const std::uint8_t sha256_oid[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x0b};
    static const std::uint8_t sha1_prefix[] = {0x30, 0x21, 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e,
                                               0x03, 0x02, 0x1a, 0x05, 0x00, 0x04, 0x14};
    static const std::uint8_t sha256_prefix[] = {0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
                                                  0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20};
    if (child.signature_oid.size() == sizeof(sha1_oid) &&
        std::equal(child.signature_oid.begin(), child.signature_oid.end(), sha1_oid)) {
        digest_info.assign(std::begin(sha1_prefix), std::end(sha1_prefix));
        const auto digest = sha1(child.tbs);
        digest_info.insert(digest_info.end(), digest.begin(), digest.end());
    } else if (child.signature_oid.size() == sizeof(sha256_oid) &&
               std::equal(child.signature_oid.begin(), child.signature_oid.end(), sha256_oid)) {
        digest_info.assign(std::begin(sha256_prefix), std::end(sha256_prefix));
        const auto digest = sha256(child.tbs);
        digest_info.insert(digest_info.end(), digest.begin(), digest.end());
    } else {
        return false;
    }
    const std::size_t size = issuer.modulus.size();
    if (size < digest_info.size() + 11 || child.signature.size() != size) return false;
    const Limbs modulus = limbs_from_bytes(issuer.modulus);
    const Limbs signature = limbs_from_bytes(child.signature);
    if (compare(signature, modulus) >= 0) return false;
    const Limbs exponent = limbs_from_bytes(issuer.exponent);
    const auto encoded = limbs_to_bytes(modpow(signature, exponent, modulus), size);
    std::vector<std::uint8_t> expected(size, 0xff);
    expected[0] = 0x00;
    expected[1] = 0x01;
    const std::size_t tail = digest_info.size();
    expected[size - 1 - tail] = 0x00;
    std::copy(digest_info.begin(), digest_info.end(), expected.end() - static_cast<std::ptrdiff_t>(tail));
    return std::equal(encoded.begin(), encoded.end(), expected.begin());
}
}  // namespace

CertificateParameters certificate_parameters(ByteView data) {
    if (data.size() < 6 || data[0] != 1 || data[1] == 0 || data[1] > 8)
        fail("Unsupported SAP certificate container");
    std::vector<Certificate> chain;
    std::size_t offset = 2;
    for (unsigned index = 0; index < data[1]; index++) {
        if (data.size() - offset < 4) fail("Truncated SAP certificate length");
        std::uint32_t length = 0;
        for (int byte = 0; byte < 4; byte++) length = (length << 8) | data[offset++];
        if (length == 0 || length > data.size() - offset) fail("Truncated SAP certificate data");
        Certificate certificate = parse_certificate(data.subspan(offset, length));
        if (!chain.empty() && !verify_signature(certificate, chain.back()))
            fail("Invalid SAP certificate chain signature");
        chain.push_back(certificate);
        offset += length;
    }
    const Certificate& leaf = chain.back();
    // Apple's SAP leaf marker extension (OID 1.2.840.113635.100.6.12.2) holds a DER NULL:
    // extension ::= SEQUENCE { OID, [critical BOOLEAN], OCTET STRING { 05 00 } }. Apple's live
    // certificate marks it critical (01 01 ff); a non-critical one is accepted too.
    static const std::uint8_t oid_head[] = {0x06, 0x0a};
    std::vector<std::uint8_t> marker(std::begin(oid_head), std::end(oid_head));
    marker.insert(marker.end(), certificate_marker.begin(), certificate_marker.end());
    bool marker_ok = false;
    auto at = leaf.der.begin();
    while ((at = std::search(at, leaf.der.end(), marker.begin(), marker.end())) != leaf.der.end()) {
        std::size_t position = static_cast<std::size_t>(at - leaf.der.begin()) + marker.size();
        if (position + 2 <= leaf.der.size() && leaf.der[position] == 0x01 && leaf.der[position + 1] == 0x01)
            position += 3;
        if (position + 4 <= leaf.der.size() && leaf.der[position] == 0x04 && leaf.der[position + 1] == 0x02 &&
            leaf.der[position + 2] == 0x05 && leaf.der[position + 3] == 0x00) {
            marker_ok = true;
            break;
        }
        at++;
    }
    if (!marker_ok) fail("SAP certificate has no Apple marker extension");
    if (leaf.modulus.size() != 256 || leaf.exponent.size() != 3 || leaf.exponent[0] != 0x01 ||
        leaf.exponent[1] != 0x00 || leaf.exponent[2] != 0x01)
        fail("Unsupported SAP certificate key or identifier");
    if (leaf.serial.size() != 8) fail("Unsupported SAP certificate key or identifier");
    CertificateParameters result{};
    std::copy(leaf.modulus.begin(), leaf.modulus.end(), result.modulus.begin());
    std::copy(leaf.serial.begin(), leaf.serial.end(), result.identifier.begin());
    return result;
}

std::array<std::uint8_t, 256> rsa_public(ByteView encoded, ByteView modulus) {
    if (encoded.size() != 256 || modulus.size() != 256 || (modulus[0] & 0x80) == 0 ||
        (modulus[255] & 1) == 0)
        fail("Expected a 256-byte RSA block and odd 2048-bit modulus");
    const Limbs key = limbs_from_bytes(modulus);
    const Limbs input = limbs_from_bytes(encoded);
    if (compare(input, key) >= 0) fail("RSA input exceeds modulus");
    static const std::uint8_t exponent_bytes[] = {0x01, 0x00, 0x01};
    const Limbs exponent = limbs_from_bytes(ByteView(exponent_bytes, sizeof(exponent_bytes)));
    const auto value = limbs_to_bytes(modpow(input, exponent, key), 256);
    std::array<std::uint8_t, 256> output{};
    std::copy(value.begin(), value.end(), output.begin());
    return output;
}
}  // namespace apple_auth::detail::sap
