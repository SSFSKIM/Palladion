// The expression pre-pass ABI (C1 FD11, contract Y7): what a compute pre-pass that
// evaluates an ExprIR surface reads and writes, the same for both evaluators (the
// tape interpreter and a compiled kernel), so one bind group serves either.
//
// One bind group, group 0, five storage bindings. Every payload is an array of
// 4-byte scalars, so its byte layout cannot differ between SPIR-V and MSL (C1 FD7's
// payload rule holds by construction; the interpreter's Slang module, from which the
// group's layout is generated, is checked by tools/shaders, and a compiled kernel
// is checked against that layout when its pipeline is created).
//
//   0  job     uint[]   read     the dispatch record, kJob* words below
//   1  leaves  float[]  read     leaf values: KernelGeometry.params verbatim (step-major,
//                                 leaf i of step s at s * leafStride + i)
//   2  aux     uint[]   read     compiled kernel: hoisted constants as f32 bits, in
//                                 Lowered::constants order; tape: the tape (tape.h)
//   3  uv      float[]  read     kModePoints: (u, v) per sample; otherwise unread (bind
//                                 any buffer of at least 8 bytes)
//   4  out     uint[]   write    the output regions below (floats stored as their bits)
//
// Dispatch: threads (kGroupSize, 1, 1); groups (ceil(count / kGroupSize), steps, 1).
// Thread (i, s) evaluates sample i of shutter step s.
//
// Output, per step s, as word offsets into `out` (count = samples per step, cells =
// (gridU - 1) * (gridV - 1) in grid mode with gridV > 1, else 0):
//   A = job[kJobOutA] + s * count * 6:  sample i at A + 6 i: P.xyz, N.xyz      (the draw stream)
//   B = job[kJobOutB] + s * count * 6:  sample i at B + 6 i: dP/du.xyz, dP/dv.xyz
//                                        (the derivative stream: only for a surface prepared
//                                        with it, prepass.h; else job[kJobOutB] = kNoRegion
//                                        and B takes no space)
//   F = job[kJobOutF] + s * count:      sample i at F + i:   flags (kFlag* bits)
//   I = job[kJobOutI] + s * cells * 6:  cell c at I + 6 c: two triangles, uint32 indices
//                                        into the step's draw stream (the index stream)
//   S = job[kJobOutS] + s * W:          the step's W = ceil((gridU + gridV) / kGroupSize) seam
//                                        words (kSeam* bits), after I, where there are cells
//                                        (else W = 0); job[kJobOutS] = kNoRegion where there
//                                        is no seam word (kJobOutS, below). They are the
//                                        pre-pass's own words: no reader of the streams
//                                        reads them
// Collapsed leaves (kJobLeafStride 0) are one step; otherwise there is one set per step,
// in step order.
//
// The grid: sample i is (x, y) = (i % gridU, i / gridU), u-major rows: x runs along u, y
// along v, and both ends of the domain are samples: u = u0 + (u1 - u0) * (x / (gridU - 1)),
// v likewise. Sizes: a surface's grid is gridU >= 2 by gridV >= 2 and a curve's gridU >= 2
// by gridV = 1, or the grid is empty (gridU * gridV = 0: no pass is recorded). The pre-pass
// refuses any other size: a KernelGeometry when it is prepared (at load), a Grid when it is
// recorded (nothing is recorded; prepass.h). Explicit points (kModePoints) have no grid.
// Cell c = (x, y) for x < gridU - 1, y < gridV - 1, at
// c = y * (gridU - 1) + x, has corners i00 = y gridU + x, i10 = i00 + 1, i01 = i00 + gridU,
// i11 = i01 + 1 and the triangles (i00, i10, i11) and (i00, i11, i01) (when exactly one of
// u1 < u0 and v1 < v0 holds, (i00, i11, i10) and (i00, i01, i11)): the diagonal from
// (u0, v0) towards (u1, v1), each counter-clockwise seen from the side N points to, where
// N = normalize(cross(dP/du, dP/dv)) for a surface (normalize(dP/du) for a curve,
// kJobSurface 0, which has no cells). The curve mode is reached only through record()
// with a grid, by the checks against the CPU evaluator (and by a later child if it draws
// 3D curves): a KernelGeometry in a snapshot is always a surface, and nothing in a
// snapshot produces a curve today. A triangle with a position-flagged vertex is
// written degenerate, as its first index three times, so a draw of the two streams as
// given draws nothing of it.
//
// A range that closes on itself is welded in the draw stream, at each step from that
// step's own positions, after the fallback normals; only a surface's (kJobSurface 1,
// gridV >= 2): a curve is left as it is. The u range closes when gridU >= 3, every pair of
// end samples (0, y), (gridU - 1, y) coincides within the seam bound (a pair both
// position-flagged counts as coinciding, one flagged as not), and some grid edge along u
// at either end, beside a pair, has non-zero length (so a range collapsed to a point, as
// a surface scaled to zero, does not close). An edge with a position-flagged end counts
// neither there nor in the bound's c. Where it closes, sample (gridU - 1, y)'s position is
// written with (0, y)'s bits, a position-flagged one too (within a closed range a pair is
// flagged on both sides or on neither, and neither side is drawn); v likewise with rows.
// The corner (gridU - 1, gridV - 1) takes (0, gridV - 1)'s bits when u alone closes,
// (gridU - 1, 0)'s when v alone does, and (0, 0)'s when both do. Normals,
// derivatives, flags and the index stream stay each side's own, so a crease where a
// range closes shades as it would without the weld. The seam has two dispatches of its own
// (expr_seam.slang), each over gridV + gridU threads a step, recorded only where there is a
// seam word: one in the fix-up pass decides, thread i the u pair of row i for i < gridV and
// the v pair of column i - gridV after it, and each workgroup of kGroupSize threads writes
// its pairs' bits, combined (kSeamOpenU or V where a pair does not coincide, kSeamExtentU or
// V where an edge beside it has length), to its own seam word, zero included, so every seam
// word has one writer in every recording; one in the flags pass reads the step's words and,
// where a range closes, one thread for each last-column and each last-row sample writes the
// sample's position from its source's (the corner's writer is the last column's thread where
// u closes, the last row's where v alone does). The bound, for each coordinate k:
//   |a_k - b_k| <= 2^-14 (n - 1) c + 2^-18 max(|a_k|, |b_k|),
// n the samples along the range and c the longest grid edge (its largest coordinate
// difference) along it at either end in
// the pair's row and the rows beside it (a pole row takes its ring's). A pair whose c is
// not finite does not coincide. The first term
// allows for the f32 rounding of the end parameter as the expression carries it (half an
// ulp of f32(2 pi) is 2^-25 of the closing curve's length), the second for f32 rounding
// of a coordinate of that magnitude (a coordinate's own: a large one excuses no gap in
// another); measured at K8.s, closed seams sit between
// 2^-11 and 2^-9.4 of the bound at unit scale and at 1/4 of it for a range that starts at
// 1000 rad. Left as without the weld: a range that closes with a flip (a Moebius band) or
// with a shift along the other parameter; a range closed along only part of its edge;
// and a range whose end parameter is so large that its rounding passes the bound: half an
// ulp of the angle the expression carries passes 2^-14 of a 2 pi range from 8192 rad
// (ulp 2^-10), and with the expression's own rounding of the argument (1.5 ulp measured
// at 1000 rad) from about 4096 rad, so an angle range that begins beyond a few thousand
// radians may not close. Welded although perhaps meant open: a slit narrower than the
// bound, at most 1/16384 of the closing curve's length under a uniform parameterisation
// (0.74 px for a circle across a 3840-px frame), plus 2^-18 of the slit's coordinates
// where they are far from the origin.
//
// A fold: a surface that reads a table with corners (SampledFunction.corners) along u or along v (eval/expr_graph.h Fold)
// has two slopes where a line of the grid meets one of the table's entries, one on each side, and the evaluators' rule gives
// the sample one of the two. engine.expr_surface (render/exprnodes) therefore evaluates such a surface once more for each side
// that a cell can lie on, over a domain moved a 64th of a cell that way, and takes the normals from there: on every line of
// the grid that meets an entry, each cell's corners have the normal of the cell's own side and the sample's own position, bit
// for bit (layout.h says where they lie, expr_folds.slang how a cell comes by them). Whatever has two slopes there has two
// normals, the tables' or not. A corner on no such line is the sample's own (its sides are there, and nothing names them), so a
// surface without corners, and a folded one between its entries, is as abi.h says without this paragraph. An entry that falls between two lines of the grid is no line's:
// the cell that holds it goes straight from line to line and is lit from the one side's slope to the other's. The present
// renderer's pre-pass (prepass.h) has no sides, and is lit across a fold.
//
// Nothing written is NaN or infinite. Where a value is not finite, it is replaced and
// flagged: a position by 0 (kFlagPosition; the index stream drops its triangles), a
// derivative component by 0 (kFlagDerivative), and a normal whose derivative normal is
// not finite or is zero by a fallback (kFlagNormalFallback): the mesh normal of the
// ring of the eight grid neighbours, in counter-clockwise (x, y) order, the sum of
// cross(Q_k - P, Q_k+1 - P) over consecutive neighbours Q_k, Q_k+1 that both lie in the
// grid and are not position-flagged, normalized, negated when the domain's orientation is
// (one of u and v runs backwards), so it faces N's side as the winding does. For a curve
// the fallback is the direction from its previous to its next sample (either end standing
// in for a missing neighbour), negated when u1 < u0. Three passes write the streams: the
// evaluation pass (A, B, F), the fix-up pass (fallback normals and the index stream, and the
// seam's decision, S) and the flags pass (kFlagNormalUndetermined, and the seam's copy: a
// closed range's positions, above). No dispatch reads a word another thread of it writes
// (the decision's workgroups combine their bits in group memory). A seam dispatch shares its
// pass with the pass's main dispatch, with no barrier between them, so their word sets per
// step are disjoint. Fix-up pass: the main dispatch reads F, the P words of A of each sample
// whose normal falls back and of its eight neighbours, and the N words of sample 0 and of
// each such sample, and writes those N words and I; the decision reads the P words and F of
// the first two and last two columns and rows and writes S. Flags pass: the main dispatch
// reads F and the N words of A and writes F; the copy reads S and the P words of the first
// column and row and writes those of the last column and row. Neither of a pass's two
// dispatches writes a word the other reads or writes. Where the seam's dispatches are
// recorded, the two passes name `out` in ComputePassDesc::raceFreeBuffers: Vulkan's
// synchronisation validation, which tracks a buffer whole, reports on them there, and the
// RHI counts those reports instead of failing; these sets are the proof that they are safe.
// Where the fallback is undetermined too (no usable
// neighbours, a zero or non-finite sum, or explicit points) the normal is 0 and
// kFlagNormalUndetermined is set as well. Flags are diagnostics: a draw needs none.
//
// Who owns the buffers: the pre-pass (prepass.h) allocates each surface's output and
// rewrites it every time it records; a consumer reads it in the frame it was recorded
// for, through passes that declare it (derived synchronisation orders them), and keeps
// nothing across frames.
#pragma once
#include <cstdint>

namespace palladion::render::expr::abi {

inline constexpr std::uint32_t kGroup = 0;
inline constexpr std::uint32_t kBindingJob = 0;
inline constexpr std::uint32_t kBindingLeaves = 1;
inline constexpr std::uint32_t kBindingAux = 2;
inline constexpr std::uint32_t kBindingUv = 3;
inline constexpr std::uint32_t kBindingOut = 4;
inline constexpr std::uint32_t kBindingCount = 5;

inline constexpr std::uint32_t kGroupSize = 64;

// Job record words. Floats are stored as their f32 bits.
inline constexpr std::uint32_t kJobCount = 0;       // samples per step
inline constexpr std::uint32_t kJobMode = 1;        // kModePoints or kModeGrid
inline constexpr std::uint32_t kJobGridU = 2;
inline constexpr std::uint32_t kJobGridV = 3;
inline constexpr std::uint32_t kJobU0 = 4;          // f32
inline constexpr std::uint32_t kJobU1 = 5;          // f32
inline constexpr std::uint32_t kJobV0 = 6;          // f32
inline constexpr std::uint32_t kJobV1 = 7;          // f32
inline constexpr std::uint32_t kJobSurface = 8;     // 1: surface normal; 0: curve tangent
inline constexpr std::uint32_t kJobLeafStride = 9;  // leaves per step in `leaves`; 0 when collapsed
inline constexpr std::uint32_t kJobOutA = 10;
inline constexpr std::uint32_t kJobOutB = 11;    // kNoRegion: no derivative stream
inline constexpr std::uint32_t kJobOutF = 12;
inline constexpr std::uint32_t kJobOutI = 13;
// kNoRegion: no seam word, so nothing is welded and the seam's dispatches are not recorded:
// a curve, explicit points, and a recording with PrepassOptions::bench.no_seam (benchmarks
// and tests only, never a render: the reference the seam's tests compare with).
inline constexpr std::uint32_t kJobOutS = 14;
inline constexpr std::uint32_t kJobTextureStride = 15;  // textures per step (exprnodes' Record::textures); 0 when collapsed
inline constexpr std::uint32_t kJobWords = 16;
inline constexpr std::uint32_t kNoRegion = 0xFFFFFFFFu;

// A seam word's bits (S above).
inline constexpr std::uint32_t kSeamOpenU = 1;
inline constexpr std::uint32_t kSeamOpenV = 2;
inline constexpr std::uint32_t kSeamExtentU = 4;
inline constexpr std::uint32_t kSeamExtentV = 8;

inline constexpr std::uint32_t kModePoints = 0;
inline constexpr std::uint32_t kModeGrid = 1;
// Above the mode, how many steps share one index stream, which then lies at kJobOutI alone: it leaves out a triangle that has a
// position-flagged corner at any of them. 0: each step has its own. Only the fix-up pass looks here.
inline constexpr std::uint32_t kModeSteps = 8;
// Of a kernel of three parameters, the points of a mesh at one step, where each goes. `uv` has a place and a normal a point, as
// the draw stream, and `out` takes the same at kJobOutA: the place, or the one it had where the kernel gives none that is
// finite, and the normal turned by the kernel's slope, or as it was where that turns it nowhere. There are no flags, no index
// stream and no seam, one step, and its leaves from the first on. Four words are named anew.
inline constexpr std::uint32_t kModePlaces = 2;
inline constexpr std::uint32_t kJobPlacesValues = kJobGridU;   // a number goes along with each point: where the first lies in `uv`,
inline constexpr std::uint32_t kJobPlacesStride = kJobGridV;   // how many words apart they are,
inline constexpr std::uint32_t kJobPlacesValuesTo = kJobOutB;  // and where they go in `out`, one after another; or kNoRegion
inline constexpr std::uint32_t kJobPlacesRestTo = kJobOutI;    // where the places it was told go, three words each; or kNoRegion
// Where such a kernel reads rows of a table (Lowered::formed), it says where the points go in each of several forms, form after form:
// kJobCount is the points of them all. `leaves` then has the values of the rows, and `aux` the leaves too, from kJobPlacesOf on, behind a
// Use (rows.h) for each of the kernel's values, whose `at` is of the step that is worked out. Four words more are named.
inline constexpr std::uint32_t kJobPlacesPoints = kJobU0;  // of one form
inline constexpr std::uint32_t kJobPlacesForm = kJobU1;    // words from one form to the next in `out`
inline constexpr std::uint32_t kJobPlacesRows = kJobV0;    // where `aux` says the row of each form; kNoRegion: a form's number is its row's
inline constexpr std::uint32_t kJobPlacesOf = kJobV1;

inline constexpr std::uint32_t kFlagNormalFallback = 1u << 0;
inline constexpr std::uint32_t kFlagDerivative = 1u << 1;
inline constexpr std::uint32_t kFlagPosition = 1u << 2;
inline constexpr std::uint32_t kFlagNormalUndetermined = 1u << 3;

// Words per sample in regions A and B, and per cell in region I.
inline constexpr std::uint32_t kStreamFloats = 6;
inline constexpr std::uint32_t kCellIndices = 6;
// The draw stream as vertex attributes: Float3 position at 0, Float3 normal at 12, stride 24.
inline constexpr std::uint32_t kDrawStride = 24;

// Output size: per step, kSampleBytes per sample (A, F), kDerivativeSampleBytes more per
// sample with the derivative stream (B), kCellBytes per cell (I) and kSeamBytes per seam word
// (S, W words where there are cells), so a job writes steps * (count * (kSampleBytes
// [+ kDerivativeSampleBytes]) + cells * kCellBytes + W * kSeamBytes) bytes in one buffer:
// 28 bytes a sample, or 52 with derivatives, 24 a cell and 4 a seam word.
// The pre-pass refuses (prepass.h) a job over the device's largest storage binding, or of
// more than kMaxSamplesPerStep samples per step or kMaxSteps steps (the dispatch sizes every
// Vulkan device takes: 65535 groups per dimension); nothing is truncated or split.
inline constexpr std::uint32_t kSampleBytes = 4 * (kStreamFloats + 1);
inline constexpr std::uint32_t kDerivativeSampleBytes = 4 * kStreamFloats;
inline constexpr std::uint32_t kCellBytes = 4 * kCellIndices;
inline constexpr std::uint32_t kSeamBytes = 4;
inline constexpr std::uint32_t kMaxSamplesPerStep = 65535u * kGroupSize;
inline constexpr std::uint32_t kMaxSteps = 65535u;

}  // namespace palladion::render::expr::abi
