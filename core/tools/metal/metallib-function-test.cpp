/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* Synthetic MTLB containers, built byte by byte here and labelled synthetic, for the module
 * offset decision of bridge/NBMetallibFunction.h: the offset and length a function's
 * bitCodeOffset/bitCodeLength answer from the bytes it carries. This proves the parsing of
 * these shapes; it proves nothing about the real CoreImage library, whose acceptance is the
 * next session's evidence. Run by frontend-conformance-check.py. */
#include "bridge/NBMetallibFunction.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int failures;
static void check(bool ok, const char *what) {
    std::printf("%s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) failures++;
}
static void put16(std::vector<uint8_t> &b, size_t at, uint16_t v) {
    b[at] = v & 0xff; b[at + 1] = (v >> 8) & 0xff;
}
static void put32(std::vector<uint8_t> &b, size_t at, uint32_t v) {
    for (int i = 0; i < 4; i++) b[at + i] = (v >> (8 * i)) & 0xff;
}
static void put64(std::vector<uint8_t> &b, size_t at, uint64_t v) {
    for (int i = 0; i < 8; i++) b[at + i] = (v >> (8 * i)) & 0xff;
}
static void putBe32(std::vector<uint8_t> &b, size_t at, uint32_t v) {
    for (int i = 0; i < 4; i++) b[at + i] = (v >> (8 * (3 - i))) & 0xff;
}

/* A thin MTLB with two functions: alpha's module first (11 bytes), beta's after it (7 bytes). */
static std::vector<uint8_t> thin() {
    std::vector<uint8_t> b(0x58, 0);
    std::memcpy(b.data(), "MTLB", 4);
    put16(b, 4, 1); put16(b, 6, 2);
    const size_t funcs = b.size();
    b.resize(funcs + 4, 0);
    put32(b, funcs, 2);
    auto entry = [&b](const char *name, uint64_t moduleAt, uint64_t moduleSize) {
        const size_t at = b.size();
        b.resize(at + 4, 0);
        auto tag = [&b](const char *t, const uint8_t *value, uint16_t length) {
            const size_t q = b.size();
            b.resize(q + 6 + length, 0);
            std::memcpy(b.data() + q, t, 4);
            put16(b, q + 4, length);
            std::memcpy(b.data() + q + 6, value, length);
        };
        const std::string named = std::string(name) + '\0';
        tag("NAME", (const uint8_t *)named.data(), (uint16_t)named.size());
        uint8_t offt[24] = {};
        for (int i = 0; i < 8; i++) offt[16 + i] = (moduleAt >> (8 * i)) & 0xff;
        tag("OFFT", offt, 24);
        uint8_t mdsz[8] = {};
        for (int i = 0; i < 8; i++) mdsz[i] = (moduleSize >> (8 * i)) & 0xff;
        tag("MDSZ", mdsz, 8);
        const size_t q = b.size();
        b.resize(q + 4, 0);
        std::memcpy(b.data() + q, "ENDT", 4);
        put32(b, at, (uint32_t)(b.size() - at));
    };
    entry("alpha", 0, 11);
    entry("beta", 11, 7);
    const size_t modules = b.size();
    b.insert(b.end(), 18, 0xab);
    put64(b, 0x10, b.size());
    put64(b, 0x18, funcs);
    put64(b, 0x48, modules);
    put64(b, 0x50, 18);
    return b;
}

int main() {
    const std::vector<uint8_t> b = thin();
    const auto alpha = nb_metallib::find(b.data(), b.size(), "alpha");
    const auto beta = nb_metallib::find(b.data(), b.size(), "beta");
    check(alpha.found && alpha.length == 11 && beta.found && beta.length == 7 &&
          beta.offset == alpha.offset + 11 && beta.offset + beta.length == b.size(),
          "synthetic thin MTLB: each function module offset/length derived from NAME/OFFT/MDSZ");
    const auto missing = nb_metallib::find(b.data(), b.size(), "gamma");
    check(!missing.found && std::strstr(missing.why, "no function of that name"),
          "synthetic thin MTLB: a name the container does not carry is refused by name");
    check(!nb_metallib::find(b.data(), b.size(), "").found &&
          !nb_metallib::find(nullptr, 0, "alpha").found,
          "synthetic: no bytes or no name is refused, never a plausible zero");

    /* The same container as the AIR64 slice of a universal blob, after a foreign slice:
     * the offset is from the start of the whole blob libraryData hands back. */
    std::vector<uint8_t> fat(8 + 40, 0);
    putBe32(fat, 0, 0xcafebabe);
    putBe32(fat, 4, 2);
    putBe32(fat, 8, 0x0100000c);            /* a foreign slice first */
    putBe32(fat, 8 + 8, (uint32_t)fat.size());
    putBe32(fat, 8 + 12, 4);
    fat.insert(fat.end(), 4, 0x11);
    const size_t sliceAt = fat.size();
    putBe32(fat, 28, 0x01000017);           /* AIR64 */
    putBe32(fat, 28 + 8, (uint32_t)sliceAt);
    putBe32(fat, 28 + 12, (uint32_t)b.size());
    fat.insert(fat.end(), b.begin(), b.end());
    const auto wrapped = nb_metallib::find(fat.data(), fat.size(), "beta");
    check(wrapped.found && wrapped.offset == sliceAt + beta.offset && wrapped.length == 7,
          "synthetic universal MTLB: AIR64 slice picked, offset from the whole blob");

    std::vector<uint8_t> cut = b;
    cut.resize(cut.size() - 3);
    check(!nb_metallib::find(cut.data(), cut.size(), "beta").found,
          "synthetic truncated MTLB: refused instead of pointing outside the blob");
    std::vector<uint8_t> bad = b;
    bad[0] = 'X';
    check(!nb_metallib::find(bad.data(), bad.size(), "alpha").found,
          "synthetic non-MTLB bytes: refused by name");
    std::printf(failures ? "metallib-function-test: %d FAIL\n" : "metallib-function-test: all ok\n", failures);
    return failures ? 1 : 0;
}
