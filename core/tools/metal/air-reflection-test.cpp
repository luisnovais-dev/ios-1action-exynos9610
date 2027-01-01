/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* Host test for bridge/NBAirReflection.h: reflection read from a
 * function's own AIR metadata, with no index invented.
 *
 *   llvm-as -o /tmp/argbuf_direct.bc tools/air/argbuf_direct.ll
 *   llvm-as -o /tmp/reflection_vertex.bc tools/air/reflection_vertex.ll
 *   (an llvm-as whose bitcode the AIR reader takes: LLVM 18 does, a much
 *   newer clang -x ir emits module records the reader refuses by name)
 *   for f in tools/mesa/air/air_bitcode.c tools/mesa/air/air_module.c \
 *            tools/mesa/air/air_layout.c tools/metal/bridge/air-compat/ralloc.c; do
 *     clang -c -I tools/mesa/air -I tools/metal/bridge/air-compat \
 *         $f -o /tmp/$(basename $f).o; done
 *   clang++ -std=c++17 -I tools/metal -I tools/metal/bridge -I tools/mesa/air \
 *       -I tools/metal/bridge/air-compat \
 *       tools/metal/air-reflection-test.cpp /tmp/air_bitcode.c.o \
 *       /tmp/air_module.c.o /tmp/air_layout.c.o /tmp/ralloc.c.o \
 *       -o /tmp/air-reflection-test
 *   /tmp/air-reflection-test /tmp/argbuf_direct.bc /tmp/reflection_vertex.bc
 *
 * (run from core/; llvm-as assembles the .ll fixtures the same way) */
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "bridge/NBAirReflection.h"

static int failures = 0;

static void check(bool condition, const std::string &what) {
    if (!condition) {
        printf("FAIL %s\n", what.c_str());
        failures++;
    }
}

static std::vector<uint8_t> readFile(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("FAIL cannot open %s\n", path);
        failures++;
        return {};
    }
    std::vector<uint8_t> bytes;
    uint8_t chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
        bytes.insert(bytes.end(), chunk, chunk + n);
    fclose(f);
    return bytes;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        printf("usage: %s argbuf_direct.bc reflection_vertex.bc\n", argv[0]);
        return 2;
    }

    /* argbuf_direct: buffer(0) params, sampler(0), texture(0),
     * texture(1), sampler(1), all named in the fixture's metadata */
    std::vector<uint8_t> direct = readFile(argv[1]);
    nb_reflection::FunctionReflection r = nb_reflection::extract(
        direct.data(), direct.size(), "argbuf_direct");
    check(r.ok, "argbuf_direct extracts: " + r.error);
    check(r.stage == "air.fragment", "argbuf_direct stage is fragment");
    check(r.arguments.size() == 5, "argbuf_direct has 5 arguments");
    if (r.arguments.size() == 5) {
        const auto &a = r.arguments;
        check(a[0].kind == 0 && a[0].index == 0 && a[0].name == "params" &&
                  a[0].access == 0 && a[0].active,
              "params is buffer 0, read, active");
        check(a[0].bufferDataSize == 4 && a[0].bufferAlignment == 4,
              "params size/alignment from air.arg_type_size");
        check(a[1].kind == 3 && a[1].index == 0 &&
                  a[1].name == "nearestSampler",
              "nearestSampler is sampler 0");
        check(a[2].kind == 2 && a[2].index == 0 && a[2].name == "texA" &&
                  a[2].textureType == 2 && a[2].textureDataType == 3 &&
                  !a[2].depthTexture,
              "texA is texture 0, 2D float");
        check(a[3].kind == 2 && a[3].index == 1 && a[3].name == "texB",
              "texB is texture 1");
        check(a[4].kind == 3 && a[4].index == 1 &&
                  a[4].name == "linearSampler",
              "linearSampler is sampler 1");
    }
    check(r.vertexAttributes.empty(), "fragment has no vertex attributes");
    check(r.constants.empty(), "argbuf_direct has no function constants");

    /* a name the module does not carry is refused, not guessed */
    nb_reflection::FunctionReflection missing = nb_reflection::extract(
        direct.data(), direct.size(), "no_such_function");
    check(!missing.ok, "unknown entry point refused");

    /* reflection_vertex: attributes 0/1/3, buffer(2), one constant */
    std::vector<uint8_t> vertex = readFile(argv[2]);
    nb_reflection::FunctionReflection v = nb_reflection::extract(
        vertex.data(), vertex.size(), "reflection_vertex");
    check(v.ok, "reflection_vertex extracts: " + v.error);
    check(v.stage == "air.vertex", "reflection_vertex stage is vertex");
    check(v.vertexAttributes.size() == 3, "3 vertex attributes");
    if (v.vertexAttributes.size() == 3) {
        const auto &at = v.vertexAttributes;
        check(at[0].index == 0 && at[0].name == "position" &&
                  at[0].dataType == 6 && at[0].active,
              "position attribute 0 float4 active");
        check(at[1].index == 1 && at[1].name == "texcoord" &&
                  at[1].dataType == 4 && !at[1].active,
              "texcoord attribute 1 float2 unused");
        check(at[2].index == 3 && at[2].name == "color" &&
                  at[2].dataType == 6 && at[2].active,
              "color attribute 3 float4 active");
    }
    check(v.stageInputAttributes.size() == 3, "3 stage input attributes");
    check(v.arguments.size() == 1, "1 buffer argument");
    if (v.arguments.size() == 1) {
        const auto &a = v.arguments[0];
        check(a.kind == 0 && a.index == 2 && a.name == "mvp" &&
                  a.bufferDataSize == 64 && a.bufferAlignment == 16 &&
                  a.bufferDataType == 15,
              "mvp is buffer 2, float4x4, 64 bytes, align 16");
    }
    check(v.constants.size() == 1, "1 function constant");
    if (v.constants.size() == 1) {
        const auto &c = v.constants[0];
        check(c.name == "mode" && c.index == 0 && c.dataType == 33 &&
                  c.required,
              "mode constant uint index 0 required");
    }

    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("air-reflection-test: all checks passed\n");
    return 0;
}
