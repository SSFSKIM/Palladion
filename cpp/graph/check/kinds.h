// graph-check's test kinds with real kernels (C12 N3, M3 part 1; the plan's "M3 — Fusion, reuse and insertion on the
// GPUs"): the `g.*` kinds, their forms, implementations and fused forms, over shaders/graph's kernels. For graph-check
// and its CPU test only, in no production library (the plan's D19).
//
// Every implementation declares its pipelines (Executable::pipelines); they are made when the snapshot is warmed on a
// device (Pipelines::warm), by an Owner before any frame (the threading model's rule 2), never in a record callback,
// which takes them from RecordContext::pipelines in declared order.
//
//   forms     g.f32 RGBA32Float exact   g.h16 RGBA16Float roundHalf   g.u8 RGBA8Unorm roundUnorm8   g.u32 R32Uint exact
//             g.f32b 16-byte records (a picture as bytes, cut into parts by slot_bytes_limit)
//             g.ids 4-byte records in Readback memory (an ids port: the CPU reads an ids root directly)
//             g.out 16-byte records in Readback memory (the output encode's root)
//   stage 1   g.field {seed}: identity group g.field, members g.field.gpu (a kernel) and g.field.cpu (CPU work into a
//             stream slot, copied to the texture): equal bytes, the CPU's being the reference
//             g.pkg.texel {source, salt, mask}: a package-style data texel (kPassNoAddress), separate form, R32Uint
//             g.pkg.texel.h16 {source, salt}: the same into a binary16 product (the wrapper's roundHalf)
//   stage 6   g.source {seed}: hashed values, written in tiles (the dispatch split, `dispatch_limit`)
//             g.shapes {seed, cell}: flat cells with entity ids (an ids port)
//             g.<op>.<form> {p: 8 floats}, op mad (a*b+c), over (c+(1-a)*b), lerp; form h16, u8, f32: pointwise
//             g.hw8.F<n>, g.hw16.F<n> {p0, p1, p2}: recorded, the fused kernels with the targets' own 8-bit or binary16
//             pack and unpack in place of the forms' rounding (never a fused form; failing nothing)
//             g.blur {radius} keep, identity at 0;  g.warp {k: 4 floats} remap;  both with an ids port
//             g.tag {in, field (Data, optional)}: the picture with its w from the field
//             g.tagf {in, field (Data, optional)}: the picture replaced by a float field
//             g.throws {in}: its record callback throws (the harness's own test, in no arm)
//             g.points {chain, seed}: the fusion control's inputs (exact.h's control_inputs), CPU work into a stream slot
//             copied to the texture
//             g.tobytes, g.frombytes: a picture through the byte form g.f32b, by bands (the product split)
//             g.pkg.effect {source, gain, bias}: a package-style frame effect, separate form (and specialised: below)
//             g.pkg.grain {source, amount} stochastic: a package-style frame effect drawing on its node's seed, into an
//             8-bit product, separate form (and specialised: below)
//             g.pkg.filter {source, radius} keep: a package-style frame filter (a max over its reach)
//             g.run.<op>.<form> {p: 8 floats}, form h16 or f32; g.run.mad.h16.shared (shared storage); g.run.filter
//             {radius} keep; g.run.cpu {p: 8 floats} (CPU work puts p in a stream slot its kernel reads by address):
//             regional (L8), each recording the rectangle it is handed, the oracle arm's stages; never fused;
//             g.rec.table {p: 8 floats}: a Records table of two 16-byte records (form g.rec16); g.run.rec {in, table}:
//             regional, g.run.cpu's kernel with its operands read from the table; registered by register_runs, outside
//             the world (below)
//   stage 7   g.encode: the picture into Readback bytes, by bands; with target_memory 0 through a target and copies
//   fused     g.fuse.F1 g.mad.h16 > g.over.f32          g.fuse.F2 g.over.u8 > g.lerp.f32
//             g.fuse.F3 g.lerp.h16 > g.mad.u8 > g.over.f32   g.fuse.F4 g.mad.u8 > g.lerp.h16 > g.mad.f32
//             g.fuse.effect_encode g.pkg.effect > g.encode: the effect's specialised form
//             g.fuse.grain_encode g.pkg.grain > g.encode: the stochastic effect's specialised form
// Every package-style kernel is pushed its node's seed (node_seed), in both forms.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/ir/hash.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::check {

// ---- The CPU twins of the kernels' integers (shaders/graph/testops.slang, kinds.slang, pkgtypes.slang) ------------

std::uint32_t mix(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d);
float unit(std::uint32_t h);
std::array<float, 4> source_texel(std::uint32_t x, std::uint32_t y, std::uint32_t seed);
/// g.shapes at a pixel: its colour and its entity id.
std::array<float, 4> shapes_texel(std::uint32_t x, std::uint32_t y, std::uint32_t seed, std::uint32_t cell);
std::uint32_t shapes_id(std::uint32_t x, std::uint32_t y, std::uint32_t seed, std::uint32_t cell);
std::uint32_t field_value(std::uint32_t x, std::uint32_t y, std::uint32_t seed);
std::uint32_t hash_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t salt, std::uint32_t mask,
                         std::uint32_t seed);
/// g.warp's inverse map at pixel (x, y): the nearest source texel, or false outside the frame.
bool warp_source(std::uint32_t x, std::uint32_t y, const std::array<float, 4>& k, std::uint32_t width,
                 std::uint32_t height, std::uint32_t& sx, std::uint32_t& sy);

/// A node's seed: the first four bytes of its hash, little-endian (the seed every package-style kernel is pushed, in
/// its separate and its specialised form alike).
std::uint32_t node_seed(const ir::Hash& node_hash);

/// What the harness gives every record callback and CPU work as the frame's data (InstanceContext::frame).
struct CheckFrame {
  std::uint32_t width = 0, height = 0;  // the frame's extent
};

// ---- Threads per group -------------------------------------------------------------------------------------------

/// An entry's threads per group along x, y and z: its [numthreads], as the module's reflection gives them
/// (ShaderEntry.threads). Nothing here assumes 8x8 or 64: a dispatch covers its extent with the entry's own counts, and
/// a one-dimensional dispatch takes the pipeline's product (Pipeline::groupThreads) when it equals the entry's x.
/// Throws when the module describes no compute entry of that name: an error of registration, never of a record callback.
using Threads = std::array<std::uint32_t, 3>;
Threads threads(const std::shared_ptr<const gpu::ShaderModule>& m, std::string_view entry);
/// The same, for an entry dispatched along x alone: throws unless its y and z counts are 1.
Threads threads_1d(const std::shared_ptr<const gpu::ShaderModule>& m, std::string_view entry);

// ---- Registration ------------------------------------------------------------------------------------------------

/// The forms, kinds, implementations (each declaring its pipelines, Executable::pipelines), fused forms, preset lines
/// and graph tuning fields above, on the builder. Throws on a refusal. `module_of`, when given, maps each module a
/// pipeline is declared from to the one declared in its place (graph-cost's salted copy of the class: salt.h); every
/// other part of the registration is the same.
using ModuleOf =
    std::function<std::shared_ptr<const gpu::ShaderModule>(const std::shared_ptr<const gpu::ShaderModule>&)>;
void register_check(Registry& r, const ModuleOf& module_of = {});

/// The fused forms of the fusion arm, each with its chain's kinds, in link order.
struct Chain {
  std::string fused;                  // g.fuse.F<n>
  std::vector<std::string> links;     // the kinds
  /// The recorded hardware-rounding kinds (fused_hw8.slang, fused_hw16.slang): the fused kernel with the 8-bit, or the
  /// binary16, products rounded by the target's own pack and unpack. Empty where the chain elides no product of that
  /// form.
  std::string hw8, hw16;
};
const std::vector<Chain>& chains();

/// g.layers (moving coverage and ordered over), g.shutter (list resolve), and their singleton fused form.
void register_shutter(Registry& r);

/// g.fit {seed, load}: g.field's group under a fit check (Executable::fits), an extension of the world like the
/// shutter's. Member g.fit.gpu declares `load` units of work it does not do, at kFitLoadPs each beside the placeholder's
/// fixed term, and says it fits where that is within the device's hard ceiling, or, on a device with none, within
/// kFitOwnPs, a limit of its own; g.fit.cpu always fits. Equal bytes: g.field's.
void register_fit(Registry& r);
inline constexpr std::uint64_t kFitLoadPs = 1'000'000;
inline constexpr std::uint64_t kFitOwnPs = 25'000'000'000;

/// The per-lifetime fill's kinds (InstanceContext::lifetime_fill), an extension of the world like the shutter's:
///   g.lifetime        {in}: a picture through own scratch declared lifetime-local (SlotTemplate::lifetime_local),
///                     written whole ("stage", csToBytes), rewritten under a ReadWrite use ("touch") and read back
///                     ("unstage", csFromBytes); two in one unit share the scratch under reuse
///   g.lifetime.false  the same with a false declaration: "stage" and "touch" skip the last record, which "unstage"
///                     reads, so its output depends on what the slot held before its lifetime (the negative control)
///   g.cutstage        {in}: a picture through undeclared own scratch written by one whole Write the time rule cuts
///                     into chunks (CutAxis "records"), read back whole: reuse shares it under the cut-Write rule
///   g.cutstage.uneven the same, with a dense place in its price that shortens the chunks there (Count::prefix)
///   g.ink             {seed}: 16x16 tiles, one in eight stored, over shaders/graph/defined.slang; the pixels of the
///                     others are left unwritten, as the form says (Component::defined_by)
///   g.inked           {in, ink}: in + ink where the ink's tile is stored, in elsewhere
///   g.inked.false     the same without the test (the negative control)
///   g.sum             {pictures: a list}: their sum, in one Write cut like g.cutstage's, over shaders/graph/
///                     table.slang; each chunk's range and the pictures' handles are in its row of the pass's table
///                     (PassTemplate::table)
///   g.sum.false       the same, a word its kernel adds left out of every row (the negative control)
///   g.pane            {in}, {seed, pane}: in, and a pane of that seed over it where `pane` is not 0, made by a pass of
///                     its own and judged, over shaders/graph/absent.slang; else the frame has none of its slots
///                     (Sizes::absent)
///   g.pane.never      the same with no pane, whatever its parameter: it declares neither slot, pass nor judged point
///   g.colours         {seed}: a list of colours, one a texel, in bytes, over shaders/graph/holds.slang
///   g.led             {in}, {seed}: in, and two lists of colours over it: the first made here ("first"), and found by the
///                     last pass ("follow") by the address that "point" wrote into an own slot, which says so
///                     (Fragment::holds); the second made in between ("second"), of the same size
///   g.led.input       {in, first}, {seed}: the same, where the first list is an input
///   g.led.false, g.led.input.false  the same without the declaration (the negative controls)
void register_lifetime(Registry& r);
/// What g.ink {seed} says of a texel of a picture `width` wide: the ink of a stored tile, zeros in an empty one.
std::array<float, 4> ink_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t seed);
/// The colour of a texel in a list of `seed`, of a picture `width` wide: g.led {seed} makes those of seed and seed + 1.
std::array<float, 4> colour_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t seed);
/// What g.pane {seed, 1} adds to a texel of a picture `width` wide.
std::array<float, 4> pane_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t seed);

/// The recycle arm's kinds (recycle_arm.h), an extension of the world like the lifetime's, over shaders/graph/
/// recycle.slang, with y10.v1 (register_engine_forms):
///   g.rview, g.rview.cut  {step, demand}: y10.v1 written whole, its four textures by "render" (the cut kind's render
///                         heavy and cut on its own axis "pixels") and its store by "resolve", which writes the judged
///                         report of the capacity "store": `demand` where it exceeds the store's records, else 0.
///                         Their main product is declared recyclable (Fragment::recyclable) with `declare`. "render"
///                         writes nothing outside what is needed of the view (RecordContext::needed).
///   g.rfold               {views: a list}: regional, a pass per step summing view k into an accumulator, in step order,
///                         the picture written at the last step
///   g.rfold.4, g.rfold.8  the same with that many views a pass: a pass writes each view's term, the next sums them
///   g.rfold.acc           the same in one pass on the Step axis, accumulating into the picture
///   g.rsep, g.rpost       {gain}: input * gain + 1/8; g.rpost regional, g.rsep not
/// `reads`: what the folds read of each view, and state that they read (Executable::input_region).
enum class RecycleReads : std::uint8_t {
  Whole,     // each view whole, and nothing stated
  Unstated,  // recycle_read's rectangle of each step, a pixel outside it adding nothing; and nothing stated
  Honest,    // the same, stated
  Lying,     // the same, and recycle_stated's smaller rectangle stated
};
/// `shared`: the views' kinds are Reuse::Shared.
void register_recycle(Registry& r, bool declare, RecycleReads reads = RecycleReads::Whole, bool shared = false);
/// The rectangle a fold reads of step `step`'s view of a frame of width by height (at least 64 by 64), but under
/// RecycleReads::Whole: the whole at step 0, nothing at step 1, a rectangle of its own at each later one.
Region recycle_read(std::uint32_t step, std::uint32_t width, std::uint32_t height);
/// What a lying fold states of it: the same with a margin left out on each side but the top, inside it; nothing where it
/// reads nothing.
Region recycle_stated(std::uint32_t step, std::uint32_t width, std::uint32_t height);
/// The seed g.rview's kernels take at `step`.
std::uint32_t recycle_view_seed(std::uint32_t step);

/// L8's regional kinds (g.run.*, above), an extension of the world like the shutter's: outside the warmed class that
/// graph-cost salts and times (their pipelines repeat module and entry pairs the world already declares). With them a
/// Records table (g.rec.table) and its regional reader (g.run.rec). Their regional passes declare the placeholder's
/// form at `texel_ps` a tap: one tap a pixel, and filter_taps(radius) for g.run.filter (Provisional).
/// `texel_ps` none (the default) is the declared table: the placeholder's 500 ps a tap (kPlaceholderTexelPs), except
/// g.run.filter on apple_tile, which declares its Calibrated row (kinds.cpp) under RunCosts::Taps. An explicit
/// `texel_ps`, 500 included, is the placeholder form on every class: the time-cut arms' raised figure and the chunk
/// runs' (chunk_runs.h), whose cuts are derived from it.
/// How register_runs prices g.run.filter (kinds.cpp states each): Taps, its filter_taps(radius) taps a pixel (the Runs
/// arm's banded and cut lowerings, the timing arm), or on apple_tile at the declared table the Calibrated row;
/// Reference, the whole-extent oracle's figure, deliberately below the kernel's time so the oracle is never cut
/// (test-world only; no production implementation may copy it). Sweep (the calibration job,
/// graph-cost-calibrate-filter): the Taps placeholder form with the lowering's texel count beside it at 0 ps, so a
/// run's columns hold texels too and the fit can price them; the cut is the placeholder's (test-only: no production
/// table may hold a zero coefficient).
enum class RunCosts : std::uint8_t { Taps, Reference, Sweep };
/// The placeholder's per-tap figure for the regional stages (placeholder_cost's 0.5 ns a texel).
inline constexpr std::uint64_t kPlaceholderTexelPs = 500;
/// B, the bracket constant recorded by the calibration that made g.run.filter's Cost Calibrated on `c`
/// (CostCalibration::bracket_ns), which judge_runs caps its subtraction at (RunJudgeOptions::calibrated_bracket_ns); it
/// names the same run id as the row's comment in kinds.cpp. apple_tile: 2,833 ns, from run
/// 20261217-115209-c12-n3-gate-resit-90088820c-748e5de-18245 with that row. None on every other class, where the Cost is
/// Provisional.
constexpr std::optional<std::uint64_t> filter_bracket_ns(gpu::DeviceClass c) {
  if (c == gpu::DeviceClass::AppleTile) return 2'833;
  return std::nullopt;
}
/// Only the calibration job supplies a candidate: its own fitted filter row, in place of the installed one.
void register_runs(Registry& r, std::optional<std::uint64_t> texel_ps = std::nullopt, RunCosts costs = RunCosts::Taps,
                   std::optional<Cost> candidate = std::nullopt);
/// The placeholder estimate every g.* pass that dispatches or draws declares (kinds.cpp): 10 us a dispatch and 0.5 ns a
/// texel of the work's raster.
Cost placeholder_cost();
/// The texels g.run.filter's kernel (pkgtypes.slang's MaxFilter) reads a pixel at `radius`.
std::uint64_t filter_taps(std::uint32_t radius);
/// g.run.filter's largest radius: its parameter is an enumeration of 0 to this (T12 refuses any other by name).
inline constexpr std::uint32_t kFilterMaxRadius = 4;

/// A seeded value for a link's 8 floats, in the ranges that keep each operation's result in [0, 1).
std::array<float, 8> link_params(const std::string& kind, std::uint32_t seed);

}  // namespace palladion::graph::check
