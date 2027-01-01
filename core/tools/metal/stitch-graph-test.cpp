/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 troika contributors. */
/* Synthetic stitching graphs for bridge/NBStitchGraph.h, run on a computer: what this proves is
 * the composition decision over graphs shaped like the ones the documents describe, labelled
 * synthetic. It proves nothing about the real CoreImage or SpriteKit graph, which no session has
 * observed yet, and nothing on the device.
 *
 * The shapes: a descriptor with functions and no graphs; one graph calling one function with the
 * inputs in order (the passthrough a single-kernel stitch plausibly asks for); several such
 * graphs over functions from several libraries, composed into one library; a zero-argument
 * graph; and the refusals, each named exactly -- a nested function node like the ciKernelMain
 * shape the documents hypothesise (a write wrapping a read), permuted and repeated inputs,
 * control dependencies, attributes, options, binary archives, an unknown node, a function the
 * descriptor does not carry, a source function with no bytes, a duplicate name and an unused
 * input. */
#include "bridge/NBStitchGraph.h"
#include <cstdio>
#include <string>

using namespace nb_stitch;

static int failures;
static void check(bool ok, const std::string &what) {
    std::printf("%s %s\n", ok ? "ok" : "FAIL", what.c_str());
    if (!ok)
        failures++;
}
static Node input(long index) {
    Node node;
    node.kind = Node::Input;
    node.argumentIndex = index;
    return node;
}
static Node call(const std::string &name, std::vector<long> arguments) {
    Node node;
    node.kind = Node::FunctionNode;
    node.name = name;
    node.arguments = arguments;
    return node;
}
/* One graph: inputs 0..n-1 then the output call, as a descriptor lists them. */
static Graph passthrough(const std::string &graph, const std::string &function, long inputs) {
    Graph result;
    result.name = graph;
    for (long i = 0; i < inputs; i++)
        result.nodes.push_back(input(i));
    std::vector<long> arguments;
    for (long i = 0; i < inputs; i++)
        arguments.push_back(i);
    result.nodes.push_back(call(function, arguments));
    result.outputNode = inputs;
    return result;
}
static void refuses(const Descriptor &descriptor, const std::string &needle,
                    const std::string &what) {
    Plan plan = nb_stitch::plan(descriptor);
    check(!plan.composed && plan.refusal.find(needle) != std::string::npos,
          what + " (refusal: " + plan.refusal + ")");
}

int main() {
    {
        Descriptor descriptor;
        descriptor.functions = {{"kernel_a", true}, {"kernel_b", true}};
        Plan plan = nb_stitch::plan(descriptor);
        check(plan.composed && plan.functions.size() == 2 &&
                  plan.functions[0].name == "kernel_a" && plan.functions[1].sourceFunction == "kernel_b",
              "synthetic: functions without graphs compose under their own names");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}};
        descriptor.graphs = {passthrough("stitched_filter", "_filter", 3)};
        Plan plan = nb_stitch::plan(descriptor);
        check(plan.composed && plan.functions.size() == 1 &&
                  plan.functions[0].name == "stitched_filter" &&
                  plan.functions[0].sourceFunction == "_filter",
              "synthetic: one graph, inputs in order, composes under the graph name");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_from_stdlib", true}, {"_from_filters", true}, {"_unused", true}};
        descriptor.graphs = {passthrough("main_a", "_from_stdlib", 2),
                             passthrough("main_b", "_from_filters", 4),
                             passthrough("main_c", "_from_stdlib", 0)};
        Plan plan = nb_stitch::plan(descriptor);
        check(plan.composed && plan.functions.size() == 3 && plan.functions[2].sourceFunction == "_from_stdlib",
              "synthetic: several graphs over several libraries compose into one library");
    }
    {
        /* The hypothesised CoreImage shape: an output write wrapping a nested read. */
        Descriptor descriptor;
        descriptor.functions = {{"_ci_read_pixel", true}, {"_ci_write_pixel", true}};
        Graph graph;
        graph.name = "ciKernelMain";
        graph.nodes = {input(0), input(1), call("_ci_read_pixel", {0}), call("_ci_write_pixel", {2, 1})};
        graph.outputNode = 3;
        descriptor.graphs = {graph};
        refuses(descriptor, "nested function _ci_read_pixel",
                "synthetic: a nested function node is refused by name");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}};
        Graph graph = passthrough("main", "_filter", 2);
        graph.nodes[2].arguments = {1, 0};
        descriptor.graphs = {graph};
        refuses(descriptor, "argument 0 is input 1", "synthetic: permuted inputs are refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}};
        Graph graph = passthrough("main", "_filter", 2);
        graph.nodes[2].arguments = {0, 0};
        descriptor.graphs = {graph};
        refuses(descriptor, "argument 1 is input 0", "synthetic: a repeated input is refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}};
        Graph graph = passthrough("main", "_filter", 1);
        graph.nodes.push_back(input(1));
        descriptor.graphs = {graph};
        refuses(descriptor, "input 1 is not an argument", "synthetic: an unused input is refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}, {"_side", true}};
        Graph graph = passthrough("main", "_filter", 1);
        graph.nodes[1].controlDependencies = {0};
        descriptor.graphs = {graph};
        refuses(descriptor, "control dependencies", "synthetic: control dependencies are refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}};
        Graph graph = passthrough("main", "_filter", 1);
        graph.attributeCount = 1;
        descriptor.graphs = {graph};
        refuses(descriptor, "attributes", "synthetic: graph attributes are refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}};
        descriptor.graphs = {passthrough("main", "_filter", 1)};
        descriptor.options = 1;
        refuses(descriptor, "options 1", "synthetic: descriptor options are refused");
        descriptor.options = 0;
        descriptor.binaryArchiveCount = 1;
        refuses(descriptor, "binary archives", "synthetic: binary archives are refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}};
        Graph graph = passthrough("main", "_filter", 1);
        Node unknown;
        unknown.kind = Node::Unknown;
        unknown.name = "SomeNodeClass";
        graph.nodes[0] = unknown;
        descriptor.graphs = {graph};
        refuses(descriptor, "unknown node (SomeNodeClass)", "synthetic: an unknown node is refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_other", true}};
        descriptor.graphs = {passthrough("main", "_missing", 1)};
        refuses(descriptor, "does not carry", "synthetic: a missing function is refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", false}};
        descriptor.graphs = {passthrough("main", "_filter", 1)};
        refuses(descriptor, "no library bytes", "synthetic: a function without bytes is refused");
    }
    {
        Descriptor descriptor;
        descriptor.functions = {{"_filter", true}, {"_filter", true}};
        refuses(descriptor, "twice", "synthetic: a duplicate function is refused");
    }
    {
        Descriptor descriptor;
        refuses(descriptor, "no functions", "synthetic: an empty descriptor is refused");
    }
    std::printf(failures ? "stitch-graph-test: %d failures\n" : "stitch-graph-test: all checks passed\n",
                failures);
    return failures ? 1 : 0;
}
