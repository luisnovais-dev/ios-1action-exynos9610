; A vertex entry point for tools/metal/air-reflection-test.cpp: three
; [[attribute(n)]] inputs at the non-contiguous indices 0, 1 and 3 (the
; shape docs/air.md read out of QuartzCore's std_vert0_lpf, texcoord
; unused), one [[buffer(2)]] argument and one function constant. The
; reflection extractor must answer exactly these indices, names and
; types, and nothing it was not told.
;
;   vertex Out reflection_vertex(float4 position [[attribute(0)]],
;                                float2 texcoord [[attribute(1)]],
;                                float4 color    [[attribute(3)]],
;                                constant float4x4 &mvp [[buffer(2)]])
;
;   llvm-as -o reflection_vertex.bc tools/air/reflection_vertex.ll

source_filename = "reflection_vertex"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-ios16.5.0"

@__fc_mode = external addrspace(2) global i32

define <{ <4 x float> }> @reflection_vertex(<4 x float> %0, <2 x float> %1, <4 x float> %2, ptr addrspace(2) %3) local_unnamed_addr {
  %m0 = load <4 x float>, ptr addrspace(2) %3, align 16
  %o = insertvalue <{ <4 x float> }> undef, <4 x float> %m0, 0
  ret <{ <4 x float> }> %o
}

!air.version = !{!0}
!air.language_version = !{!1}
!air.vertex = !{!2}
!air.function_constants = !{!8}

!0 = !{i32 2, i32 6, i32 0}
!1 = !{!"Metal", i32 3, i32 0, i32 0}
!2 = !{ptr @reflection_vertex, !3, !5}
!3 = !{!4}
!4 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!5 = !{!6, !7, !9, !10}
!6 = !{i32 0, !"air.vertex_input", !"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!7 = !{i32 1, !"air.vertex_input", !"air.location_index", i32 1, i32 1, !"air.arg_type_name", !"float2", !"air.arg_name", !"texcoord", !"air.arg_unused"}
!8 = !{ptr addrspace(2) @__fc_mode, !"uint", !"mode", i32 0, i1 true}
!9 = !{i32 2, !"air.vertex_input", !"air.location_index", i32 3, i32 1, !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!10 = !{i32 3, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_size", i32 64, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4x4", !"air.arg_name", !"mvp"}
