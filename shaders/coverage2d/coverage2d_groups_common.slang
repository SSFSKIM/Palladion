// What the passes of a step with groups or paints share (coverage2d_fold.slang, coverage2d_cover.slang,
// coverage2d_lay.slang): what its tiles' groups leave, and the coverage of the tiles that keep some, or show a draw that
// isn't a solid of normal blending. bin_layout.h has the plan and every word; the rules are Fold's (src/fold.cpp) and
// `grouped_coverage`'s (src/cpu.cpp), whose lists and values these equal. The records member's kernels composite what
// comes out, so nothing here knows a colour.
#pragma once
#define PAINTS 1
#define FOLDS 1
#include "coverage2d_fine_common.slang"

#define gCtr g.report
// What this pass leaves in the last word of K_ERROR where a pool has no more for it, and with that what stops it.
#ifndef PAST
#define PAST 1u
#define failedBefore() failed()
#else
bool failedBefore() {
  uint e = g.report[K_ERROR+5]&~PAST;
  [ForceUnroll] for (uint i=0u; i<5u; ++i) e |= g.report[K_ERROR+i];
  return e != 0u;
}
#endif
uint regOff(uint r) { return cU(C_REG+2u*r); }
uint found(uint index) { return K_PAIRS+2u*index+1u; }
// The next `n` of a pool; true where they lie in it. Else the frame is refused.
bool take(uint index, uint n, out uint base) {
  InterlockedAdd(gCtr[found(index)],n,base);
  if (base+n <= cU(C_PROMISE+index)) return true;
  InterlockedOr(gCtr[K_ERROR+5],PAST);
  return false;
}
// Whether a pass failed. One lane asks for its group: these passes can fail while they run, and no lane may leave the
// others at a barrier.
groupshared bool sRefused;
bool refused(uint lid) {
  if (lid == 0u) sRefused = failedBefore();
  GroupMemoryBarrierWithGroupSync();
  return sRefused;
}
// The same of a pass that takes from `pool`, B_PIXELS or B_CHUNK_WORDS. Where a step may pass its room there (B_ROUGH), its
// groups go on counting once it has, so that the frame asks for as much as it needs and is drawn again once.
bool refused(uint lid, uint pool) {
  if (lid == 0u) {
    bool past = gCtr[found(B_ROUGH)-1u] != 0u && (pool == B_PIXELS || gCtr[found(B_PIXELS)] <= cU(C_PROMISE+B_PIXELS));
    for (uint i=0u; i<5u; ++i) if (gCtr[K_ERROR+i] != 0u) past = false;
    sRefused = failed() && !past;
  }
  GroupMemoryBarrierWithGroupSync();
  return sRefused;
}
uint cover_at(uint part) { return cU(C_COVER+part); }
