// Who answers for a formula in a kernel of the engine's: the interpreter, from the tape, where FORMULA_TAPE is defined; else the
// formula's own instructions, which take the place of formulaPlace's body as they stand here, once for each structure
// (cpp/render/exprnodes, place.h). The includer has surface_place.slang.
#pragma once
#ifdef FORMULA_TAPE
#define EXPR_TAPE_ALONE
struct ExprParams { uint* job; float* leaves; uint* aux; float* uv; uint* outw; };
static ExprParams gExpr;
#define kPi kExprPi  // shading.slang has one of its own
#include "expr/expr_interp.slang"
#undef kPi
SurfacePlace formulaPlace(float2 uv, float* leaves, uint* aux) {
    gExpr.leaves = leaves, gExpr.aux = aux;
    const Sample at = { float3(uv, 0.0), float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), 0u };
    SurfacePlace o;
    tapeAt(at, o.at, o.u, o.v);
    return o;
}
#else
// Of no use as it stands: reads what the formula reads, so that nothing of it is taken away as unused.
[noinline]
SurfacePlace formulaPlace(float2 uv, float* leaves, uint* aux) {
    const SurfacePlace o = { float3(uv, leaves[1]), float3(uv.y, asfloat(aux[1]), uv.x), float3(leaves[0], uv) };
    return o;
}
#endif
