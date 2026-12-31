#!/usr/bin/env python3
"""Static Gate 1 checks for the Metal frontend, runnable without the iOS SDK.

The frontend only compiles with Xcode's SDK (Foundation/Metal), which a Linux
host has not got, so this checks the properties the glmetal8 run proved are
load-bearing, in both copies of the frontend:

- every object class declares the Metal protocol it answers (frameworks check
  conformsToProtocol:, not just selectors: Core Image's stitched-library path
  rejected NBFunction with "descriptor.functions[0] does not conform to
  MTLFunction" on 2026-12-30);
- NBFunction answers the reflection accessors a conforming MTLFunction is
  expected to have, so reading them cannot die on an unrecognised selector;
- the nil/foreign render pipeline diagnostic logs its callers once;
- NBFunction carries the real bytes it was made from (the
  selector Core Image and SpriteKit died on in the glmetal9 run), refuses by
  name when it carries none, and every library/function creation site passes
  those bytes on, so no path silently loses them;
- the stitching refusal logs the whole graph (descriptor, archives, functions,
  graphs, attributes, nodes with arguments and control dependencies) line by
  line to NSLog and to the pipelines.log journal, ending with a summary line,
  so the graph is recoverable from a session log without truncation;
- stitching composes where composition is provable (bridge/NBStitchGraph.h: one
  function node, graph inputs in order, made again from the source function's
  carried bytes under the graph's name) and refuses everything else by exact
  name, in both copies; the synthetic graphs of stitch-graph-test.cpp are
  compiled and run here, labelled synthetic, proving the decision and nothing
  about the real CoreImage or SpriteKit graph;
- every device query logs its first ask with the caller, and the six queries
  the runtime has no answer for are answered by name without inventing
  capacity (threadgroup memory from the runtime's own public answer,
  amplification one, flags not offered, gpuCoreCount still zero), so a
  session names the query before an MPS crash instead of hypothesising it;
- every distinct render/compute pipeline creation ask is censused with its
  caller and outcome, the asynchronous forms are timed to completion, tile
  and mesh variants and dynamic libraries are refused by name instead of
  inherited silent nil, and nil pipelines are journalled with their time
  and a recovery line, so SceneKit's nil separates into never-asked,
  asked-and-refused, asked-and-made or completion outside the window;
- descriptor fields the bridge does not carry (alpha-to-coverage/one, linked
  functions, amplification, indirect command buffers, shader validation,
  tessellation, tile/imageblock pass fields) and encoder store actions and
  sample positions are named once when non-default, tying a wrong sRGB/MSAA
  pass to state the bridge never saw;
- NBFunction answers bitCodeOffset/bitCodeLength from the carried bytes
  (bridge/NBMetallibFunction.h: NAME/OFFT/MDSZ entry, AIR64 slice of a
  universal blob, offset from the whole libraryData blob), refusing by name
  with NSUIntegerMax where the container does not carry the function, and
  the neighbouring MTLFunction surface (patchType, patchControlPointCount,
  argument encoder refused by name, library installName nil named) cannot
  die on an unrecognised selector on the stitching path; the synthetic
  containers of metallib-function-test.cpp are compiled and run here;
- NBTexture and NBBuffer answer makeAliasable (the selector MPS died on in
  mps.blur/mps.probe on glmetal10) by marking the resource aliasable with
  its allocation unchanged, isAliasable answering that flag, and the
  neighbouring texture/buffer surface the metal.api census named missing
  (hazardTrackingMode, isSparse, tail, compressionType, allocatedSize
  zero named, shared handle refused by name, debug markers, a stable
  gpuResourceID) cannot die on an unrecognised selector;
- render/compute pipelines carry an identity logged at creation, first
  encoder use and destruction unused, with the descriptor summary and the
  real function names (foreign functions included), so SceneKit's made
  pipeline and nil encoder draw separate into made-and-used,
  made-but-discarded or a variant asked by another path; the pipeline
  surface the metal.api census named missing (mesh/object widths,
  imageblock, function tables and additional binary functions refused by
  name) is answered honestly;
- every distinct render pass shape is censused (attachment formats, sizes,
  samples, load/store, clear colour, resolve target) and a pipeline whose
  colour format or sample count does not match the pass it draws into is
  named once, tying the sRGB/MSAA wrong pass to a mismatch or clearing it;
  sampleTimestamps answers the host clock by name and counter sampling is
  refused by name, the surface metal.gputime can ask;
- libraryData answers an emulated MTLLibraryData object with the iOS 16
  runtime-header base layout and a logging vtable (an NSData and a NULL both
  segfaulted the caller, glmetal14-16), bitCodeHash answers the module
  SHA-256 and bitcodeData answers the module slice of a metallib;
- bitCodeFileSize answers the embedded module's length at bitCodeOffset
  (the whole library segfaulted the caller on glmetal14), the
  device memory answers are honest (half the physical memory recommended,
  large-allocation live total allocated), the pipeline summary carries
  writeMask/blending/rasterization/topology and depth-stencil creation is
  censused, the glmetal13 session's named gaps;
- a bundle lookup for default.metallib in the MPSMatrix bundle that the
  system image leaves empty is answered from the boot image's
  /redwood/lib/mpsmatrix copy, nothing else redirected, bridging until a
  system image selected with the file is written by its own front;
- the render-pass census carries attachment and resolve identity
  (gpuResourceID, usage, storage, level, slice), the pipeline/pass
  mismatch compares depth/stencil formats too without the depth-only
  false positive, and the pipeline census caps (512 creations, 1024
  objects) name their suppression, tying the sRGB/MSAA magenta to the
  resolved texture actually sampled;
- large allocations (>=16 MB) are censused with live/peak totals and the
  process footprint, frees likewise, and a memory-pressure source returns
  the allocator's free pages and logs level, footprint and relief, so the
  metal.mem.room pressure separates from the tab's accumulated work
  without hiding the real footprint;
- the first draw of each pipeline into each pass shape is censused with
  primitive/count, target identity, encoder state (viewport, scissor,
  cull/winding/fill, depth-stencil, blend) and last bindings, and the
  encoder draw total is censused at endEncoding, tying SceneKit's white
  draw to what it wrote, or did not write, and where;
- newDefaultLibraryWithBundle censuses the ask once per bundle and searches
  the bundle root, Resources/ and the same-named sub-framework, refusing by
  bundle name when the system image carries no such file, and
  sysimage/select-system.py keeps the MPSMatrix default.metallib whose
  absence aborted metal.mps on glmetal11, so the next session separates
  never-asked, asked-and-found and asked-and-absent;
- while command buffers keep committing, a timestamped perf-bracket line
  every two seconds (commits, passes, hottest thermal sensor) brackets the
  kernel's ten-second DVFS summary, so clock and temperature during a
  metal.perf stretch are recorded inside it, not inferred afterwards;
- devices/troika/mkimage.sh forces restart_to=fastboot into every test image
  (AGENTS.md) and refuses another restart_to=;
- the clean_checklogs boot job removes only the two System Check tab logs
  (gpucheck.log, proven name, and metalcheck.log, symmetric name the session
  verifies) from the app containers, and its launchd plist runs it at load
  with the console as output, so the session image starts both tabs with no
  marker from earlier launches and deletes nothing else.

Exit 0 with one line per check, or exit 1 naming the first failure.
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[3]
FRONTENDS = [
    ROOT / "metal-wip/frontend/NativeBridgeMetalFrontend.mm",
    ROOT / "core/userland/src/metalvk/NativeBridgeMetalFrontend.mm",
]
PROTOCOLS = {
    "NBBuffer": "MTLBuffer",
    "NBTexture": "MTLTexture",
    "NBLibrary": "MTLLibrary",
    "NBFunction": "MTLFunction",
    "NBComputePipeline": "MTLComputePipelineState",
    "NBRenderPipeline": "MTLRenderPipelineState",
    "NBSampler": "MTLSamplerState",
    "NBDepthStencil": "MTLDepthStencilState",
    "NBEvent": "MTLEvent",
    "NBSharedEvent": "MTLSharedEvent",
    "NBFence": "MTLFence",
    "NBQueue": "MTLCommandQueue",
    "NBCommandBuffer": "MTLCommandBuffer",
    "NBComputeEncoder": "MTLComputeCommandEncoder",
    "NBRenderEncoder": "MTLRenderCommandEncoder",
    "NBBlitEncoder": "MTLBlitCommandEncoder",
    "NBHeap": "MTLHeap",
    "NBBinaryArchive": "MTLBinaryArchive",
    "NBParallelCommandRecorder": "MTLRenderCommandEncoder",
    "NBParallelEncoder": "MTLParallelRenderCommandEncoder",
}
FUNCTION_ACCESSORS = ["vertexAttributes", "stageInputAttributes",
                      "functionConstantsDictionary"]


def fail(message):
    print(f"frontend-conformance-check: FAIL {message}", file=sys.stderr)
    return 1


def main():
    for frontend in FRONTENDS:
        text = frontend.read_text()
        rel = frontend.relative_to(ROOT)
        for cls, proto in PROTOCOLS.items():
            pattern = rf"@interface {cls} : \w+ <{proto}>"
            if not re.search(pattern, text):
                return fail(f"{rel}: {cls} does not declare <{proto}>")
        print(f"ok {rel}: {len(PROTOCOLS)} protocol conformances declared")
        for accessor in FUNCTION_ACCESSORS:
            if accessor not in text:
                return fail(f"{rel}: NBFunction lacks {accessor}")
        print(f"ok {rel}: NBFunction reflection accessors present")
        if "logForeignPipelineCallers" not in text:
            return fail(f"{rel}: foreign pipeline caller diagnostic missing")
        print(f"ok {rel}: foreign pipeline caller diagnostic present")
        for needle in ["newLibraryWithStitchedDescriptor", "stitched library refused",
                       "stitched library composed", "stitched library asked",
                       "NBStitchGraph.h", "nb_stitch::plan", "stitchedNames",
                       "stitchedSources", "nbLibraryFromCarriedBytes",
                       "recommendedMaxWorkingSetSize", "currentAllocatedSize",
                       "heapBufferSizeAndAlignWithLength", "foreign binary archive:"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        if "stitched libraries are not composed on this device yet" in text:
            return fail(f"{rel}: generic stitching refusal is back")
        print(f"ok {rel}: stitching composition, exact refusal and capacity answers present")
        for needle in ["- (void *)libraryData",
                       "libraryData answered:", "NBLibraryDataObject",
                       "libraryData vtable slot", "if(slot==21)", "else if(slot==22)",
                       "libraryData vtable slot %d (offset 0x%x) entered",
                       "libraryData vtable slot %d (offset 0x%x) returned",
                       "- (const void *)bitCodeHash",
                       "- (NSData *)bitcodeData",
                       "bitcodeData refused:", "libraryDataBytes",
                       "libraryDataKind", '@"metallib"', '@"air-bitcode"']:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        # The slot stub logs entered before any copy and never walks the stack
        # (glmetal19 hung with no slot line; the foreign-caller walk was one of
        # the two stub changes against glmetal18).
        stub = text[text.index("static uintptr_t nbLibraryDataStub"):]
        stub = stub[:stub.index("template<int Slot>")]
        if stub.index("entered a=0x%llx") > stub.index("if(slot==21)"):
            return fail(f"{rel}: slot entered log is not before the slot 21 copy")
        if "nbFirstForeignCaller" in stub or "backtrace" in stub:
            return fail(f"{rel}: slot stub walks the stack again")
        # Every creation site must hand the bytes on: wrapped foreign function,
        # specialized, plain and zero-constants functions, and the three library
        # constructors (data, file, bare AIR). Seven assignments of the bytes
        # to a library or function, plus the two property declarations.
        assignments = text.count("libraryDataBytes=")
        if assignments < 7:
            return fail(f"{rel}: only {assignments} libraryDataBytes assignments, "
                        "a creation site drops the bytes")
        print(f"ok {rel}: libraryData emulated object, bytes carried "
              f"({assignments} creation-site assignments)")
        for needle in ["NBMetallibFunction.h", "nb_metallib::find",
                       "- (NSUInteger)bitCodeOffset", "bitCodeOffset answered:",
                       "bitCodeOffset refused:", "- (NSUInteger)bitCodeLength",
                       "libraryDataFunctionName", "patchType",
                       "patchControlPointCount",
                       "newArgumentEncoderWithBufferIndex:",
                       "argument buffers are tier 0", "installName"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        if text.count("libraryDataFunctionName=") < 4:
            return fail(f"{rel}: a creation site drops the name inside the bytes")
        print(f"ok {rel}: bitCodeOffset derived from carried bytes, "
              "neighbouring function surface answered or refused by name")
        for needle in ["stitchLogLine", "stitch descriptor", "stitch archive",
                       "stitch function", "stitch graph", "attribute",
                       "arguments [", "controlDependencies [",
                       "input argumentIndex", "stitch graph log end",
                       "STITCH t=", "CENSUS t="]:
            if needle not in text:
                return fail(f"{rel}: stitch graph log lacks {needle}")
        print(f"ok {rel}: stitch graph log complete and journalled")
        for needle in ["device answer first ask", "nbFirstForeignCaller",
                       "maxComputeThreadgroupMemory", "maxThreadgroupMemoryLength",
                       "maxVertexAmplificationCount", "gpuCoreCount",
                       "first ask logged", "censusRenderPipeline",
                       "censusComputePipeline", "censusAsyncPipeline",
                       "render pipeline %@ label=", "async %s pipeline",
                       "newRenderPipelineStateWithTileDescriptor",
                       "newRenderPipelineStateWithMeshDescriptor",
                       "newDynamicLibrary", "NILPIPELINE t=",
                       "render pipeline valid after",
                       "descriptor fields not carried to the bridge",
                       "alphaToCoverage", "linkedFunctions",
                       "setColorStoreAction", "setSamplePositions"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        if "gAnswers" in text:
            return fail(f"{rel}: silent gAnswers table is back")
        print(f"ok {rel}: device-query census, pipeline census and dropped-field census present")
        for needle in ["makeAliasable answered:", "aliasableFlag",
                       "- (BOOL)isAliasable {return _aliasableFlag;}",
                       "gpuResourceID", "rootResource", "isShareable",
                       "hazardTrackingMode", "isSparse", "firstMipmapInTail",
                       "tailSizeInBytes", "compressionType",
                       "allowGPUOptimizedContents", "texture allocatedSize answered 0",
                       "newSharedTextureHandle refused:", "addDebugMarker:",
                       "removeAllDebugMarkers"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: makeAliasable and neighbouring resource surface present")
        for needle in ["pipelineID", "render pipeline object id=%llu made",
                       "first used in encoder", "discarded unused",
                       "descriptorSummary", "meshThreadExecutionWidth",
                       "objectThreadExecutionWidth", "imageblockSampleLength",
                       "threadgroupSizeMatchesTileSize",
                       "newVisibleFunctionTable refused:",
                       "newIntersectionFunctionTable refused:",
                       "AdditionalBinaryFunctions refused:",
                       "staticThreadgroupMemoryLength"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: pipeline identity and missing pipeline surface present")
        for needle in ["render pass %@", "passSummary", "pipeline/pass mismatch:",
                       "sampleTimestamps answered from the host clock",
                       "counterSets", "supportsCounterSampling answered NO"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: render-pass census, mismatch naming and GPU-time surface present")
        for needle in ["perf bracket t=", "nbPerfHeartbeatStart",
                       "kern.hakios.thermal_max_mc"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: perf bracket heartbeat present")
        for needle in ["newDefaultLibraryWithBundle", "default library %@ for bundle",
                       "no default.metallib in bundle", "Resources/default.metallib",
                       "Frameworks/%@.framework/default.metallib"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: default-library census and bundle search present")
        for needle in ["draw census pipeline id=%llu", "draw total pipeline id=%llu",
                       "censusDraw:", "currentPipelineID", "passTargetID",
                       "bindingSummary", "stateSummary"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: draw census present")
        for needle in ["large alloc %s", "large free", "memory pressure level",
                       "malloc_zone_pressure_relief", "nbMemoryPressureStart",
                       "phys_footprint", "large texture fmt"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: large-allocation census and pressure relief present")
        for needle in ["passDepthFormat", "depthFormat", "census cap reached",
                       "usage%lu storage%lu level%lu slice%lu"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: pass identity, depth/stencil mismatch and census caps present")
        for needle in ["nbMPSMatrixLibraryBridgeStart", "/redwood/lib/mpsmatrix/default.metallib",
                       "MPSMatrix default.metallib answered from"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: MPSMatrix library bridge present")
        for needle in ["bitCodeFileSize answered:", "physicalMemory/2",
                       "gLargeLiveBytes.load()", "writeMask%lu blend%d raster%d",
                       "depthStencil state made", "emulated MTLLibraryData object",
                       "bitcodeData answered:"]:
            if needle not in text:
                return fail(f"{rel}: {needle} missing")
        print(f"ok {rel}: bitCodeFileSize, honest memory answers and descriptor census present")

    compiler = shutil.which("c++") or shutil.which("clang++") or shutil.which("g++")
    if not compiler:
        return fail("no host C++ compiler for the synthetic stitching graphs")
    with tempfile.TemporaryDirectory() as tmp:
        binary = pathlib.Path(tmp) / "stitch-graph-test"
        build = subprocess.run(
            [compiler, "-std=c++17", "-Wall", "-Wextra",
             f"-I{ROOT / 'core/tools/metal'}", "-o", str(binary),
             str(ROOT / "core/tools/metal/stitch-graph-test.cpp")],
            capture_output=True, text=True)
        if build.returncode != 0:
            return fail(f"synthetic stitching graphs do not compile: {build.stderr}")
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        print(run.stdout, end="")
        if run.returncode != 0:
            return fail("synthetic stitching graphs failed")
    print("ok core/tools/metal/stitch-graph-test.cpp: synthetic graphs composed/refused as named")
    with tempfile.TemporaryDirectory() as tmp:
        binary = pathlib.Path(tmp) / "metallib-function-test"
        build = subprocess.run(
            [compiler, "-std=c++17", "-Wall", "-Wextra",
             f"-I{ROOT / 'core/tools/metal'}", "-o", str(binary),
             str(ROOT / "core/tools/metal/metallib-function-test.cpp")],
            capture_output=True, text=True)
        if build.returncode != 0:
            return fail(f"synthetic metallib containers do not compile: {build.stderr}")
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        print(run.stdout, end="")
        if run.returncode != 0:
            return fail("synthetic metallib containers failed")
    print("ok core/tools/metal/metallib-function-test.cpp: synthetic module offsets derived/refused as named")

    select_system = (ROOT / "core/sysimage/select-system.py").read_text()
    for kept in ["MPSCore.framework/default.metallib",
                 "MPSImage.framework/default.metallib",
                 "MPSMatrix.framework/default.metallib"]:
        if kept not in select_system:
            return fail(f"select-system.py does not keep {kept}")
    print("ok core/sysimage/select-system.py: MPSCore/MPSImage/MPSMatrix metallibs kept")

    mkimage = (ROOT / "core/devices/troika/mkimage.sh").read_text()
    if 'ARGS="restart_to=fastboot $ARGS"' not in mkimage:
        return fail("mkimage.sh does not add restart_to=fastboot")
    if "restart_to= must be fastboot" not in mkimage:
        return fail("mkimage.sh does not refuse another restart_to=")
    print("ok core/devices/troika/mkimage.sh: restart_to=fastboot forced")

    cleaner = (ROOT / "core/tools/metal/clean_checklogs.c").read_text()
    log_names = set(re.findall(r'"(\w+\.log)"', cleaner))
    if log_names != {"gpucheck.log", "metalcheck.log"}:
        return fail(f"clean_checklogs.c removes {sorted(log_names)}, "
                    "not only the two tab logs")
    for needle in ["/private/var/mobile/Containers/Data/Application",
                   "/private/var/mobile/Documents/", "clean_checklogs: removed"]:
        if needle not in cleaner:
            return fail(f"clean_checklogs.c lacks {needle}")
    plist = (ROOT / "core/tools/metal/com.hakios.cleanchecklogs.plist").read_text()
    for needle in ["com.hakios.cleanchecklogs", "/redwood/bin/clean_checklogs",
                   "RunAtLoad", "/dev/console"]:
        if needle not in plist:
            return fail(f"com.hakios.cleanchecklogs.plist lacks {needle}")
    print("ok core/tools/metal/clean_checklogs.c: boot job removes only the "
          "two tab logs, plist runs it at load")
    print("frontend-conformance-check: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
