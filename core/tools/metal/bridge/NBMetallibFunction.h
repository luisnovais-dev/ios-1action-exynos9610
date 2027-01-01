/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* Where one function's module sits inside the bytes a function carries, as plain data, so it can
 * be tested on a computer without the iOS SDK (tools/metal/metallib-function-test.cpp) and used
 * unchanged by both copies of the frontend.
 *
 * Why: on glmetal10 the libraryData answer was accepted and the caller (Metal itself, on the
 * CoreImage/SpriteKit stitched-library path) asked the next selector, -[NBFunction bitCodeOffset],
 * which did not exist and killed coreimage.software, coreimage.default and spritekit.texture
 * before any stitched descriptor was mounted. The offset it asks for is a fact of the bytes the
 * function already carries: in an MTLB container each function entry names the function (NAME),
 * the module's offset from the start of the modules section (OFFT, third word) and the module's
 * size (MDSZ), and the header names where the modules section starts. The same reading as
 * tools/metallib.py and userland/src/hakios_metallib.c, with every offset checked against the
 * size before it is used, because the bytes are whatever a program handed the device.
 *
 * A universal metallib (0xCAFEBABE, big endian, 20-byte entries as Mach-O's) gives its AIR64
 * slice, as Metal itself picks it and as the bridge's air_slice does; the offset returned is
 * from the start of the whole blob the caller was handed in libraryData, slice included, so
 * libraryData[bitCodeOffset .. bitCodeOffset+bitCodeLength] is the function's module.
 *
 * Nothing here invents an offset: a name the container does not carry, a container that does
 * not hold together and a fat blob with no AIR64 slice are refused with the reason, and the
 * caller logs the refusal by name instead of answering a plausible zero. */
#ifndef NB_METALLIB_FUNCTION_H
#define NB_METALLIB_FUNCTION_H
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace nb_metallib {

struct FunctionModule {
    bool found = false;
    uint64_t offset = 0;      /* the module's first byte, from the start of the whole blob */
    uint64_t length = 0;      /* the module's size (MDSZ) */
    const char *why = "";     /* the refusal, when found is false */
};

namespace detail {
inline bool inside(uint64_t at, uint64_t length, uint64_t size) {
    return at <= size && length <= size - at;
}
inline uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
inline uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32); }
inline uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
} /* namespace detail */

/* The module of the function called NAME inside DATA (SIZE bytes: an MTLB container, thin or
 * universal). NAME is matched exactly, without the entry's trailing NUL. */
inline FunctionModule find(const uint8_t *data, size_t size, const char *name) {
    using namespace detail;
    FunctionModule out;
    if (!data || !name || !name[0]) { out.why = "no bytes or no function name"; return out; }
    uint64_t base = 0, slice = size;
    if (size >= 4 && be32(data) == 0xcafebabe) {
        if (size < 8) { out.why = "fat container cut short"; return out; }
        const uint32_t count = be32(data + 4);
        bool picked = false;
        for (uint32_t i = 0; i < count && i < 16; i++) {
            const uint64_t at = 8 + 20ull * i;
            if (!inside(at, 20, size)) { out.why = "fat container cut short"; return out; }
            if (be32(data + at) == 0x01000017) {   /* AIR64, the slice Metal picks */
                base = be32(data + at + 8);
                slice = be32(data + at + 12);
                picked = true;
                break;
            }
        }
        if (!picked) { out.why = "fat container with no AIR64 slice"; return out; }
        if (!inside(base, slice, size)) { out.why = "AIR64 slice outside the blob"; return out; }
    }
    const uint8_t *b = data + base;
    if (slice < 0x58 || std::memcmp(b, "MTLB", 4) != 0) { out.why = "not an MTLB container"; return out; }
    const uint64_t total = le64(b + 0x10);
    const uint64_t funcs = le64(b + 0x18);
    const uint64_t modules = le64(b + 0x48);
    const uint64_t modulesLength = le64(b + 0x50);
    if (total > slice || !inside(funcs, 4, slice) || !inside(modules, modulesLength, slice)) {
        out.why = "MTLB header points outside the blob";
        return out;
    }
    const uint32_t count = le32(b + funcs);
    uint64_t p = funcs + 4;
    const size_t want = std::strlen(name);
    for (uint32_t i = 0; i < count; i++) {
        if (!inside(p, 4, slice)) { out.why = "function list cut short"; return out; }
        const uint32_t entry = le32(b + p);   /* counts from this field itself */
        if (entry < 4 || !inside(p, entry, slice)) { out.why = "function entry outside the blob"; return out; }
        const uint64_t end = p + entry;
        uint64_t q = p + 4;
        const uint8_t *entryName = nullptr;
        size_t entryNameLength = 0;
        uint64_t moduleAt = 0, moduleSize = 0;
        bool haveOfft = false, haveMdsz = false;
        while (q + 6 <= end) {
            const uint8_t *tag = b + q;
            if (std::memcmp(tag, "ENDT", 4) == 0) break;
            const uint16_t length = le16(b + q + 4);
            if (!inside(q + 6, length, end)) { out.why = "function tag outside its entry"; return out; }
            const uint8_t *value = b + q + 6;
            if (std::memcmp(tag, "NAME", 4) == 0) {
                entryName = value;
                entryNameLength = length;
                while (entryNameLength && entryName[entryNameLength - 1] == 0) entryNameLength--;
            } else if (std::memcmp(tag, "OFFT", 4) == 0 && length >= 24) {
                moduleAt = le64(value + 16);
                haveOfft = true;
            } else if (std::memcmp(tag, "MDSZ", 4) == 0 && length >= 8) {
                moduleSize = le64(value);
                haveMdsz = true;
            }
            q += 6 + length;
        }
        if (entryName && entryNameLength == want && std::memcmp(entryName, name, want) == 0) {
            if (!haveOfft || !haveMdsz) { out.why = "the function entry has no OFFT or MDSZ"; return out; }
            if (!inside(moduleAt, moduleSize, modulesLength)) {
                out.why = "the module points outside the modules section";
                return out;
            }
            out.found = true;
            out.offset = base + modules + moduleAt;
            out.length = moduleSize;
            return out;
        }
        p = end;
    }
    out.why = "the container carries no function of that name";
    return out;
}

} /* namespace nb_metallib */
#endif
