; A vertex entry point for tools/metal/air-reflection-test.cpp: one
; [[buffer(1)]] argument of struct type whose air.struct_type_info names
; four members -- a float4, a float, a nested struct and a float array --
; the shape glmetal34's SceneKit asked bufferStructType for and got nil.
; The reflection extractor must answer the member table exactly as the
; metadata declares it, offsets and names included.
;
;   struct Inner { float2 scale; };
;   struct NodeUniforms { float4 tint; float intensity; Inner inner;
;                         float weights[2]; };
;   vertex Out reflection_struct(constant NodeUniforms &node [[buffer(1)]])
;
;   llvm-as -o reflection_struct.bc tools/air/reflection_struct.ll

source_filename = "reflection_struct"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64-apple-ios16.5.0"

%struct.Inner = type { <2 x float> }
%struct.NodeUniforms = type { <4 x float>, float, %struct.Inner, [2 x float] }

define <{ <4 x float> }> @reflection_struct(ptr addrspace(2) %0) local_unnamed_addr {
  %tint = load <4 x float>, ptr addrspace(2) %0, align 16
  %o = insertvalue <{ <4 x float> }> undef, <4 x float> %tint, 0
  ret <{ <4 x float> }> %o
}

!air.version = !{!0}
!air.language_version = !{!1}
!air.vertex = !{!2}

!0 = !{i32 2, i32 6, i32 0}
!1 = !{!"Metal", i32 3, i32 0, i32 0}
!2 = !{ptr @reflection_struct, !3, !5}
!3 = !{!4}
!4 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!5 = !{!6}
!6 = !{i32 0, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !7, !"air.arg_type_size", i32 48, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"NodeUniforms", !"air.arg_name", !"node"}
!7 = !{i32 0, i32 16, i32 0, !"float4", !"tint", i32 16, i32 4, i32 0, !"float", !"intensity", !"air.struct_type_info", !8, i32 24, i32 8, i32 0, !"Inner", !"inner", i32 32, i32 4, i32 2, !"float", !"weights"}
!8 = !{i32 0, i32 8, i32 0, !"float2", !"scale"}
