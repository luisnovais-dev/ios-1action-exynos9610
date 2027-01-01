/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* The stitching decision, as plain data, so it can be tested on a computer without the iOS SDK
 * (tools/metal/stitch-graph-test.cpp) and used unchanged by both copies of the frontend.
 *
 * What this composes, and why only that: the bridge (NativeMetalObjects.h) makes a library from
 * one blob of metallib or AIR bytes and a function from a name in that library; it has no entry
 * for a stitched library, and the metal2vulkan runtime links a function that is already
 * stitched but does not compose a graph. So a graph is composed here exactly when the composed
 * function is provably the one function the graph calls: one function node, whose arguments are
 * the graph inputs 0, 1, 2, ... in order, with no control dependencies and no attributes. The
 * frontend then makes that function again from the bytes its source function carries, under the
 * graph's name, in a library whose names are the graphs'. A descriptor with no graphs composes
 * as the library of its functions under their own names. Several graphs, from several source
 * libraries, compose into one such library.
 *
 * Everything else is refused with the exact reason, naming the graph and the node: a nested
 * function node (composing it needs the stitching ABI of air.stitching_info -- load_argument,
 * copy_from_buffer, store_return_value, destroy -- which neither the bridge nor the runtime
 * implements), permuted, repeated or missing inputs, control dependencies, attributes, descriptor
 * options, binary archives, an unknown node, a function the descriptor does not carry, or a
 * source function carrying no bytes to make it again from. A refusal here is never generic: the
 * caller logs the reason this returns, beside the whole graph it already logs. */
#ifndef NB_STITCH_GRAPH_H
#define NB_STITCH_GRAPH_H
#include <string>
#include <vector>

namespace nb_stitch {

struct Function {
    std::string name;
    bool hasBytes = false;   /* the real metallib/AIR bytes to make it again from */
};

struct Node {
    enum Kind { Input, FunctionNode, Unknown } kind = Unknown;
    std::string name;                    /* FunctionNode: the function it calls; Unknown: its class */
    long argumentIndex = -1;             /* Input: which graph input it is */
    std::vector<long> arguments;         /* FunctionNode: node indices, -1 for a node not in the graph */
    std::vector<long> controlDependencies;
};

struct Graph {
    std::string name;
    std::vector<Node> nodes;
    long outputNode = -1;                /* index into nodes, -1 when the output is not among them */
    unsigned long attributeCount = 0;
};

struct Descriptor {
    std::vector<Function> functions;
    std::vector<Graph> graphs;
    unsigned long options = 0;
    unsigned long binaryArchiveCount = 0;
};

/* One composed function of the stitched library: the graph's name, made from the named source
 * function of the descriptor. */
struct Composed {
    std::string name;
    std::string sourceFunction;
};

struct Plan {
    bool composed = false;
    std::string refusal;                 /* exact, when composed is false */
    std::vector<Composed> functions;
};

inline Plan refuse(const std::string &why) {
    Plan plan;
    plan.refusal = why;
    return plan;
}

inline Plan plan(const Descriptor &descriptor) {
    if (descriptor.options != 0)
        return refuse("stitched descriptor options " + std::to_string(descriptor.options) +
                      " are not composed");
    if (descriptor.binaryArchiveCount != 0)
        return refuse("stitched descriptor binary archives (" +
                      std::to_string(descriptor.binaryArchiveCount) + ") are not consulted");
    if (descriptor.functions.empty())
        return refuse("stitched descriptor carries no functions");

    for (size_t i = 0; i < descriptor.functions.size(); i++) {
        if (descriptor.functions[i].name.empty())
            return refuse("stitched descriptor function " + std::to_string(i) + " has no name");
        for (size_t j = i + 1; j < descriptor.functions.size(); j++)
            if (descriptor.functions[i].name == descriptor.functions[j].name)
                return refuse("stitched descriptor carries function " +
                              descriptor.functions[i].name + " twice");
    }
    auto source = [&descriptor](const std::string &name) -> const Function * {
        for (const Function &function : descriptor.functions)
            if (function.name == name)
                return &function;
        return nullptr;
    };

    Plan result;
    if (descriptor.graphs.empty()) {
        for (const Function &function : descriptor.functions) {
            if (!function.hasBytes)
                return refuse("stitched function " + function.name +
                              " carries no library bytes to compose from");
            result.functions.push_back({function.name, function.name});
        }
        result.composed = true;
        return result;
    }

    for (const Graph &graph : descriptor.graphs) {
        const std::string where = "stitched graph " + (graph.name.empty() ? std::string("?") : graph.name);
        if (graph.name.empty())
            return refuse("a stitched graph has no function name");
        for (const Composed &done : result.functions)
            if (done.name == graph.name)
                return refuse(where + " is composed twice");
        if (graph.attributeCount != 0)
            return refuse(where + " carries " + std::to_string(graph.attributeCount) +
                          " attributes, which are not composed");
        if (graph.nodes.empty())
            return refuse(where + " has no nodes");
        if (graph.outputNode < 0 || graph.outputNode >= (long)graph.nodes.size())
            return refuse(where + " output node is not among its " +
                          std::to_string(graph.nodes.size()) + " nodes");
        const Node &output = graph.nodes[(size_t)graph.outputNode];
        if (output.kind == Node::Unknown)
            return refuse(where + " output node is an unknown node (" + output.name + ")");
        if (output.kind == Node::Input)
            return refuse(where + " output is input " + std::to_string(output.argumentIndex) +
                          ", not a function");
        if (!output.controlDependencies.empty())
            return refuse(where + " output function " + output.name + " has " +
                          std::to_string(output.controlDependencies.size()) +
                          " control dependencies, which are not composed");
        const Function *called = source(output.name);
        if (!called)
            return refuse(where + " calls " + output.name +
                          ", which the descriptor does not carry");
        if (!called->hasBytes)
            return refuse(where + " calls " + output.name +
                          ", which carries no library bytes to compose from");

        std::vector<bool> used(graph.nodes.size(), false);
        used[(size_t)graph.outputNode] = true;
        for (size_t i = 0; i < output.arguments.size(); i++) {
            const long argument = output.arguments[i];
            if (argument < 0 || argument >= (long)graph.nodes.size())
                return refuse(where + " argument " + std::to_string(i) +
                              " is not a node of the graph");
            const Node &node = graph.nodes[(size_t)argument];
            if (node.kind == Node::FunctionNode)
                return refuse(where + " argument " + std::to_string(i) + " is the nested function " +
                              node.name + ", whose composition needs the stitching ABI "
                              "(air.stitching_info) the bridge does not implement");
            if (node.kind == Node::Unknown)
                return refuse(where + " argument " + std::to_string(i) +
                              " is an unknown node (" + node.name + ")");
            if (node.argumentIndex != (long)i)
                return refuse(where + " argument " + std::to_string(i) + " is input " +
                              std::to_string(node.argumentIndex) +
                              ", not the graph inputs in order");
            used[(size_t)argument] = true;
        }
        for (size_t i = 0; i < graph.nodes.size(); i++) {
            if (used[i])
                continue;
            const Node &node = graph.nodes[i];
            if (node.kind == Node::FunctionNode)
                return refuse(where + " also calls " + node.name +
                              " outside its output, whose composition needs the stitching ABI "
                              "(air.stitching_info) the bridge does not implement");
            if (node.kind == Node::Unknown)
                return refuse(where + " node " + std::to_string(i) +
                              " is an unknown node (" + node.name + ")");
            return refuse(where + " input " + std::to_string(node.argumentIndex) +
                          " is not an argument of its output function " + output.name);
        }
        result.functions.push_back({graph.name, output.name});
    }
    result.composed = true;
    return result;
}

} /* namespace nb_stitch */
#endif
