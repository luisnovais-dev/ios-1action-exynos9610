/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* Pipeline/function reflection read from a function's own AIR module, as
 * plain data, so it can be tested on a computer without the iOS SDK
 * (tools/metal/air-reflection-test.cpp) and used unchanged by both copies
 * of the frontend.
 *
 * Why: on glmetal29 SpriteKit's Jet allocated and filled the buffers
 * FastSingle should draw from (640/320/160 bytes of data, a 120-byte index
 * buffer of real quads) and then drew with no bindings at all. The one
 * thing it asked for and did not get was reflection: the pipeline was
 * created with options=3 (MTLPipelineOptionArgumentInfo |
 * MTLPipelineOptionBufferTypeInfo) and answered nil, and the function's
 * vertexAttributes, stageInputAttributes and functionConstantsDictionary
 * answered empty. A framework that binds by reflection cannot bind what
 * reflection does not name.
 *
 * What this reads, and nothing else: the entry point's interface metadata
 * in the module the function already carries -- air.buffer / air.texture /
 * air.sampler / air.indirect_buffer inputs with their air.location_index
 * (Metal's [[buffer(n)]] / [[texture(n)]] / [[sampler(n)]]), access keys,
 * air.arg_name, air.arg_type_name, air.arg_type_size and
 * air.arg_type_align_size; the air.struct_type_info member table of a
 * struct-typed buffer (offset, size, element count, type name and member
 * name per member, a nested air.struct_type_info before a member whose
 * own type is a struct, an air.indirect_argument descriptor after an
 * argument-buffer member -- the shape tools/air/kinput.py and
 * air_to_nir.c already read off Apple's output); air.vertex_input /
 * air.fragment_input /
 * air.stage_in attributes with their [[attribute(n)]] index; and
 * !air.function_constants. The module is parsed by the repo's own AIR
 * reader (tools/mesa/air/air_module.c, MIT, Darwin on redwood
 * contributors), linked into the frontend with the shim in
 * bridge/air-compat/. No index, name or size here is invented: a field
 * the metadata does not carry is left at the value that says so (empty
 * name, MTLDataTypeNone, zero size) and named in notes, and a module that
 * does not parse, or carries no entry point of the asked name, is refused
 * with the reason.
 *
 * The numeric kind/access/dataType/textureType fields are the public
 * MTLArgumentType / MTLArgumentAccess / MTLDataType / MTLTextureType
 * values from the SDK's MTLArgument.h and MTLTexture.h, so the frontend
 * can hand them to the reflection objects unchanged. */
#ifndef NB_AIR_REFLECTION_H
#define NB_AIR_REFLECTION_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "air_module.h"
#include "air-compat/util/ralloc.h"

namespace nb_reflection {

/* One member of a struct-typed buffer, from air.struct_type_info. */
struct StructMember {
    std::string name;       /* the member name the metadata carries */
    std::string typeName;   /* its type spelling ("float4x4", "Inner") */
    uint64_t offset = 0;    /* byte offset in the struct */
    uint64_t size = 0;      /* the size field: the member's, or one
                               element's when elementCount says array */
    uint64_t elementCount = 0; /* the count field, 0 when not an array */
    unsigned dataType = 0;  /* MTLDataType: 1 struct, 2 array, else the
                               scalar/vector/matrix spelling's, 0 unknown */
    unsigned elementDataType = 0; /* an array member's element MTLDataType */
    bool hasArgumentIndex = false; /* an air.indirect_argument member */
    unsigned argumentIndex = 0;    /* its air.location_index */
    bool hasStructInfo = false;    /* a nested air.struct_type_info was
                                      carried, even an empty one */
    std::vector<StructMember> members; /* a nested struct's own table */
};

struct Argument {
    std::string name;       /* air.arg_name, empty when the module has none */
    std::string typeName;   /* air.arg_type_name, empty when absent */
    unsigned kind = 0;      /* MTLArgumentType: 0 buffer, 1 threadgroup, 2 texture, 3 sampler */
    unsigned index = 0;     /* air.location_index: the [[buffer(n)]] slot */
    unsigned access = 0;    /* MTLArgumentAccess: 0 read, 1 read-write, 2 write */
    bool active = true;     /* false when air.arg_unused */
    uint64_t bufferDataSize = 0;      /* air.arg_type_size / air.buffer_size */
    uint64_t bufferAlignment = 0;     /* air.arg_type_align_size */
    unsigned bufferDataType = 0;      /* MTLDataType of the pointee, 0 = none known */
    unsigned textureType = 2;         /* MTLTextureType, from the type name */
    unsigned textureDataType = 3;     /* MTLDataType of the texel, from the type name */
    bool depthTexture = false;
    unsigned arrayLength = 1;         /* the span after air.location_index */
    bool structTypeKnown = false;     /* air.struct_type_info was carried
                                         and parsed; false says members are
                                         unknown, never that there are none */
    std::vector<StructMember> structMembers;
};

struct Attribute {
    std::string name;
    std::string typeName;
    unsigned index = 0;     /* [[attribute(n)]] */
    unsigned dataType = 0;  /* MTLDataType, 0 = none known */
    bool active = true;     /* false when air.arg_unused */
};

struct Constant {
    std::string name;
    std::string typeName;
    unsigned index = 0;
    unsigned dataType = 0;  /* MTLDataType, 0 = none known */
    bool required = false;  /* the metadata's trailing i1 */
};

struct FunctionReflection {
    bool ok = false;
    std::string error;      /* the refusal, when ok is false */
    std::string entryName;  /* the entry point the metadata names */
    std::string stage;      /* air.vertex / air.fragment / air.kernel / air.visible */
    std::vector<Argument> arguments;
    std::vector<Attribute> vertexAttributes;
    std::vector<Attribute> stageInputAttributes;
    std::vector<Constant> constants;
    std::vector<std::string> notes; /* fields the metadata does not carry, named */
};

namespace detail {

inline const char *mdString(const air_md *node, unsigned i) {
    if (!node || i >= node->num_ops || !node->ops[i] ||
        node->ops[i]->kind != AIR_MD_STRING)
        return nullptr;
    return air_md_string(node->ops[i]);
}

inline bool mdInt(const air_md *node, unsigned i, uint64_t *out) {
    if (!node || i >= node->num_ops || !node->ops[i] ||
        node->ops[i]->kind != AIR_MD_VALUE)
        return false;
    return air_const_uint(node->ops[i]->value, out);
}

/* the index of the key itself, or -1; its value follows it */
inline int mdKey(const air_md *node, const char *key) {
    for (unsigned i = 0; node && i < node->num_ops; i++) {
        const char *s = mdString(node, i);
        if (s && !strcmp(s, key))
            return (int)i;
    }
    return -1;
}

inline bool mdKeyInt(const air_md *node, const char *key, uint64_t *out) {
    int i = mdKey(node, key);
    return i >= 0 && mdInt(node, (unsigned)i + 1, out);
}

inline const char *mdKeyString(const air_md *node, const char *key) {
    int i = mdKey(node, key);
    return i >= 0 ? mdString(node, (unsigned)i + 1) : nullptr;
}

inline const air_named_md *namedMd(const air_module *m, const char *name) {
    for (unsigned i = 0; i < m->num_named_md; i++)
        if (!strcmp(m->named_md[i].name, name))
            return &m->named_md[i];
    return nullptr;
}

/* MTLDataType for a Metal type name ("float4", "packed_uchar4",
 * "float4x4", ...), 0 (MTLDataTypeNone) when the name is not one of the
 * scalar/vector/matrix spellings. A struct or array pointee is the
 * caller's to name (1 / 2), from the LLVM type, not from the spelling. */
inline unsigned dataTypeForName(const std::string &raw) {
    std::string name = raw;
    if (!name.compare(0, 7, "packed_"))
        name = name.substr(7);
    struct Family { const char *base; unsigned first; };
    /* first is the scalar's MTLDataType; vector and matrix forms follow
     * it in the SDK's order (float, float2..4, float2x2..float4x4) */
    static const Family families[] = {
        {"float", 3}, {"half", 16}, {"int", 29}, {"uint", 33},
        {"short", 37}, {"ushort", 41}, {"char", 45}, {"uchar", 49},
        {"bool", 53}, {"long", 81}, {"ulong", 85},
    };
    for (const Family &f : families) {
        size_t n = strlen(f.base);
        if (name.compare(0, n, f.base))
            continue;
        std::string rest = name.substr(n);
        if (rest.empty())
            return f.first;
        if (rest.size() == 1 && rest[0] >= '2' && rest[0] <= '4')
            return f.first + (unsigned)(rest[0] - '1');
        if ((f.first == 3 || f.first == 16) && rest.size() == 3 &&
            rest[0] >= '2' && rest[0] <= '4' && rest[1] == 'x' &&
            rest[2] >= '2' && rest[2] <= '4')
            return f.first + 4 + (unsigned)(rest[0] - '2') * 3 +
                   (unsigned)(rest[2] - '2');
        return 0;
    }
    return 0;
}

/* MTLTextureType and texel MTLDataType from "texture2d<float, sample>",
 * "depth2d<float>", "texture2d_array<half, sample>" and their kin.
 * Returns false when the spelling is not a texture type name at all. */
inline bool textureTypeForName(const std::string &name, unsigned *textureType,
                               unsigned *dataType, bool *depth) {
    struct Shape { const char *prefix; unsigned type; bool depth; };
    static const Shape shapes[] = {
        {"texture1d_array", 1, false}, {"texture2d_array", 3, false},
        {"texture2d_ms_array", 8, false}, {"texture2d_ms", 4, false},
        {"texturecube_array", 6, false}, {"texture_buffer", 9, false},
        {"depth2d_array", 3, true}, {"depthcube_array", 6, true},
        {"texture1d", 0, false}, {"texture2d", 2, false},
        {"texture3d", 7, false}, {"texturecube", 5, false},
        {"depth2d", 2, true}, {"depthcube", 5, true},
    };
    for (const Shape &s : shapes) {
        size_t n = strlen(s.prefix);
        if (name.compare(0, n, s.prefix))
            continue;
        *textureType = s.type;
        *depth = s.depth;
        *dataType = 3; /* float, replaced below when the spelling names one */
        size_t open = name.find('<', n);
        if (open != std::string::npos) {
            size_t close = name.find_first_of(",>", open);
            std::string texel = name.substr(open + 1, close - open - 1);
            unsigned dt = dataTypeForName(texel);
            if (dt)
                *dataType = dt;
        }
        return true;
    }
    return false;
}

inline unsigned accessOf(const air_md *node) {
    bool read = mdKey(node, "air.read") >= 0 || mdKey(node, "air.sample") >= 0;
    bool write = mdKey(node, "air.write") >= 0;
    if (mdKey(node, "air.read_write") >= 0)
        return 1;
    if (read && write)
        return 1;
    return write ? 2 : 0;
}

inline const air_md *mdKeyNode(const air_md *node, const char *key) {
    int i = mdKey(node, key);
    if (i < 0 || (unsigned)i + 1 >= node->num_ops || !node->ops[i + 1] ||
        node->ops[i + 1]->kind != AIR_MD_NODE)
        return nullptr;
    return node->ops[i + 1];
}

/* An air.struct_type_info node into a member table. Each member is five
 * fixed fields -- byte offset, size, element count, type name, member
 * name -- optionally preceded by !"air.struct_type_info", !nested when
 * the member's own type is a struct, and optionally followed by
 * !"air.indirect_argument", !descriptor when it is an argument-buffer
 * member. A node that does not read that way is refused whole (false,
 * nothing appended), so a half-parsed table never poses as the struct. */
inline bool parseStructMembers(const air_md *node,
                               std::vector<StructMember> *out, unsigned depth) {
    if (!node || depth > 8)
        return false;
    std::vector<StructMember> members;
    unsigned i = 0;
    while (i < node->num_ops) {
        const air_md *nested = nullptr;
        const char *key = mdString(node, i);
        if (key && !strcmp(key, "air.struct_type_info")) {
            if (i + 1 >= node->num_ops || !node->ops[i + 1] ||
                node->ops[i + 1]->kind != AIR_MD_NODE)
                return false;
            nested = node->ops[i + 1];
            i += 2;
        }
        StructMember member;
        const char *typeName = mdString(node, i + 3);
        const char *name = mdString(node, i + 4);
        if (!mdInt(node, i, &member.offset) ||
            !mdInt(node, i + 1, &member.size) ||
            !mdInt(node, i + 2, &member.elementCount) || !typeName || !name)
            return false;
        member.typeName = typeName;
        member.name = name;
        i += 5;
        key = mdString(node, i);
        if (key && !strcmp(key, "air.indirect_argument")) {
            if (i + 1 >= node->num_ops || !node->ops[i + 1] ||
                node->ops[i + 1]->kind != AIR_MD_NODE)
                return false;
            uint64_t index = 0;
            int location = mdKey(node->ops[i + 1], "air.location_index");
            if (location >= 0 &&
                mdInt(node->ops[i + 1], (unsigned)location + 1, &index)) {
                member.hasArgumentIndex = true;
                member.argumentIndex = (unsigned)index;
            }
            i += 2;
        }
        member.hasStructInfo = nested != nullptr;
        if (nested &&
            !parseStructMembers(nested, &member.members, depth + 1))
            return false;
        member.elementDataType =
            nested ? 1 /* MTLDataTypeStruct */ : dataTypeForName(member.typeName);
        member.dataType = member.elementCount > 1
                              ? 2 /* MTLDataTypeArray */
                              : member.elementDataType;
        members.push_back(member);
    }
    *out = members;
    return true;
}

} /* namespace detail */

/* Read one function's reflection out of its module bytes. functionName
 * picks the entry point when the module carries several; empty takes the
 * first entry point the metadata names. */
inline FunctionReflection extract(const uint8_t *bytes, size_t length,
                                  const char *functionName) {
    using namespace detail;
    FunctionReflection out;
    if (!bytes || !length) {
        out.error = "no module bytes";
        return out;
    }
    const char *error = nullptr;
    air_module *m = air_module_read(nullptr, bytes, length, &error);
    if (!m) {
        out.error = error ? error : "the AIR reader refused the module";
        if (error)
            ralloc_free((void *)error);
        return out;
    }
    struct ModuleGuard {
        air_module *m;
        ~ModuleGuard() { ralloc_free(m); }
    } guard{m};

    static const char *stages[] = {"air.vertex", "air.fragment", "air.kernel",
                                   "air.visible"};
    const air_md *entry = nullptr;
    for (const char *stage : stages) {
        const air_named_md *named = namedMd(m, stage);
        for (unsigned i = 0; named && i < named->num_ops; i++) {
            const air_md *node = named->ops[i];
            if (!node || node->kind != AIR_MD_NODE || !node->num_ops ||
                !node->ops[0] || node->ops[0]->kind != AIR_MD_VALUE ||
                !node->ops[0]->value ||
                node->ops[0]->value->kind != AIR_VALUE_FUNCTION)
                continue;
            const char *name = node->ops[0]->value->name;
            if (functionName && *functionName &&
                (!name || strcmp(name, functionName)))
                continue;
            entry = node;
            out.stage = stage;
            out.entryName = name ? name : "";
            break;
        }
        if (entry)
            break;
    }
    if (!entry) {
        out.error = functionName && *functionName
                        ? std::string("no entry point named ") + functionName +
                              " in the module metadata"
                        : "no entry point in the module metadata";
        return out;
    }
    const air_function *fn = (const air_function *)entry->ops[0]->value;

    const air_md *inputs =
        entry->num_ops > 2 && entry->ops[2] &&
                entry->ops[2]->kind == AIR_MD_NODE
            ? entry->ops[2]
            : nullptr;
    for (unsigned i = 0; inputs && i < inputs->num_ops; i++) {
        const air_md *node = inputs->ops[i];
        if (!node || node->kind != AIR_MD_NODE)
            continue;
        uint64_t param = 0;
        mdInt(node, 0, &param);
        const air_type *paramType =
            param < fn->num_args ? fn->args[param].type : nullptr;
        const char *argName = mdKeyString(node, "air.arg_name");
        const char *argType = mdKeyString(node, "air.arg_type_name");
        bool unused = mdKey(node, "air.arg_unused") >= 0;
        uint64_t index = 0, span = 1;
        int location = mdKey(node, "air.location_index");
        bool hasIndex = location >= 0 && mdInt(node, (unsigned)location + 1, &index);
        if (hasIndex)
            mdInt(node, (unsigned)location + 2, &span);

        if (mdKey(node, "air.buffer") >= 0 ||
            mdKey(node, "air.indirect_buffer") >= 0) {
            Argument a;
            a.name = argName ? argName : "";
            a.typeName = argType ? argType : "";
            uint64_t addressSpace = 0;
            mdKeyInt(node, "air.address_space", &addressSpace);
            a.kind = addressSpace == 3 ? 1 : 0; /* threadgroup / buffer */
            a.index = (unsigned)index;
            a.access = accessOf(node);
            a.active = !unused;
            a.arrayLength = span ? (unsigned)span : 1;
            uint64_t size = 0, align = 0;
            if (mdKeyInt(node, "air.arg_type_size", &size) ||
                mdKeyInt(node, "air.buffer_size", &size))
                a.bufferDataSize = size;
            if (mdKeyInt(node, "air.arg_type_align_size", &align))
                a.bufferAlignment = align;
            const air_type *pointee =
                paramType && paramType->kind == AIR_TYPE_POINTER
                    ? paramType->elem
                    : nullptr;
            if (pointee && pointee->kind == AIR_TYPE_STRUCT)
                a.bufferDataType = 1; /* MTLDataTypeStruct */
            else if (pointee && pointee->kind == AIR_TYPE_ARRAY)
                a.bufferDataType = 2; /* MTLDataTypeArray */
            else
                a.bufferDataType = dataTypeForName(a.typeName);
            if (!a.bufferDataSize && pointee)
                a.bufferDataSize = air_type_alloc_size(m, pointee);
            if (!a.bufferAlignment && pointee)
                a.bufferAlignment = air_type_abi_align(m, pointee);
            /* glmetal34: SceneKit read scn_node's bufferDataType (struct)
             * and bufferStructType, got nil, and bound no vertex uniform,
             * while the fragment argument it binds never asks for a struct
             * type at all. The member table is in the module, in
             * air.struct_type_info; answer it, and name its absence. */
            if (const air_md *sti = mdKeyNode(node, "air.struct_type_info")) {
                a.structTypeKnown =
                    parseStructMembers(sti, &a.structMembers, 0);
                if (!a.structTypeKnown)
                    out.notes.push_back("buffer argument " + a.name +
                                        " air.struct_type_info does not "
                                        "parse as a member table");
            } else if (a.bufferDataType == 1) {
                out.notes.push_back("struct buffer argument " + a.name +
                                    " carries no air.struct_type_info, "
                                    "members unknown");
            }
            if (!hasIndex)
                out.notes.push_back("buffer argument " + a.name +
                                    " carries no air.location_index");
            out.arguments.push_back(a);
            continue;
        }
        if (mdKey(node, "air.texture") >= 0) {
            Argument a;
            a.name = argName ? argName : "";
            a.typeName = argType ? argType : "";
            a.kind = 2;
            a.index = (unsigned)index;
            a.access = accessOf(node);
            a.active = !unused;
            a.arrayLength = span ? (unsigned)span : 1;
            if (!textureTypeForName(a.typeName, &a.textureType,
                                    &a.textureDataType, &a.depthTexture))
                out.notes.push_back("texture argument " + a.name +
                                    " type name " + a.typeName +
                                    " names no texture shape");
            if (!hasIndex)
                out.notes.push_back("texture argument " + a.name +
                                    " carries no air.location_index");
            out.arguments.push_back(a);
            continue;
        }
        if (mdKey(node, "air.sampler") >= 0) {
            Argument a;
            a.name = argName ? argName : "";
            a.typeName = argType ? argType : "";
            a.kind = 3;
            a.index = (unsigned)index;
            a.access = 0;
            a.active = !unused;
            a.arrayLength = span ? (unsigned)span : 1;
            if (!hasIndex)
                out.notes.push_back("sampler argument " + a.name +
                                    " carries no air.location_index");
            out.arguments.push_back(a);
            continue;
        }
        if (mdKey(node, "air.vertex_input") >= 0 ||
            mdKey(node, "air.fragment_input") >= 0 ||
            mdKey(node, "air.stage_in") >= 0) {
            Attribute at;
            at.name = argName ? argName : "";
            at.typeName = argType ? argType : "";
            at.index = (unsigned)index;
            at.dataType = dataTypeForName(at.typeName);
            at.active = !unused;
            if (!hasIndex)
                out.notes.push_back("attribute " + at.name +
                                    " carries no air.location_index");
            /* A vertex function's inputs are its vertex attributes and
             * its stage inputs; a fragment function's are stage inputs
             * only, as MTLFunction's two properties divide them. */
            if (out.stage == "air.vertex")
                out.vertexAttributes.push_back(at);
            out.stageInputAttributes.push_back(at);
            continue;
        }
        /* system values, render targets and the rest are not arguments a
         * caller binds, so they are not reflection arguments */
    }

    const air_named_md *constants = namedMd(m, "air.function_constants");
    for (unsigned i = 0; constants && i < constants->num_ops; i++) {
        const air_md *node = constants->ops[i];
        if (!node || node->kind != AIR_MD_NODE || node->num_ops < 4)
            continue;
        /* !{ptr @g, !"uint", !"name", i32 index, i1 required} */
        Constant c;
        const char *type = mdString(node, 1);
        const char *name = mdString(node, 2);
        uint64_t index = 0, required = 0;
        mdInt(node, 3, &index);
        mdInt(node, 4, &required);
        c.name = name ? name : "";
        c.typeName = type ? type : "";
        c.index = (unsigned)index;
        c.dataType = dataTypeForName(c.typeName);
        c.required = required != 0;
        out.constants.push_back(c);
    }

    out.ok = true;
    return out;
}

} /* namespace nb_reflection */

#endif
