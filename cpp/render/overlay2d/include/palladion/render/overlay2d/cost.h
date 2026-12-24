// The bound on one dispatch for the overlay resolve (C12 N4's 2D nodes, D21's overlay half; the design's 4.6),
// declared through N3's types (graph/exec.h: Cost, CutAxis, Sizes::counts). Nothing here estimates or cuts: the
// lowering does both from the declaration.
//
// The fused form's resolve is one pass over one axis of its own, `overlay2d.groups`: the simple list's workgroups, then
// the complex list's, laid end to end. A unit is one workgroup's tiles (64 / wide_w of a list, the kernel's tpw), so the
// finest chunk is one workgroup whatever D11's width is, and a chunk is a range of each list's groups. The boundary cut
// (node.h's ResolveForm::Boundary) is two passes instead, one per list, each over that list's own groups
// (kSimpleGroups, kComplexGroups), so no chunk crosses the boundary. Each tile is resolved alone into its own pixels,
// so no cut changes a byte.
//
// The work counts the estimate reads (per list, each with its worst unit, the heaviest group): its groups, its strip
// commands, and the mask and alpha data words its commands read. A chunk of e units is estimated (exec.h, Cost) as if
// it could hold e groups of either list, which bounds what it holds.
//
// The coefficients are one table per device class (cost_rows). apple_tile's rows are a provisional ceiling
// over what the mini measured (cost.cpp says from which points); vulkan_core's declares none (it holds no bound by
// default).
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/exec.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::render::overlay2d {

/// The pass's cut axis: its extent is this count (Sizes::counts), in workgroups of both lists.
inline constexpr char kGroups[] = "overlay2d.groups";
/// The per-list work counts the estimate may name (Cost::counts), each counted with its heaviest group as its worst unit.
inline constexpr char kSimpleGroups[] = "overlay2d.simple_groups";
inline constexpr char kComplexGroups[] = "overlay2d.complex_groups";
inline constexpr char kSimpleCommands[] = "overlay2d.simple_commands";
inline constexpr char kComplexCommands[] = "overlay2d.complex_commands";
inline constexpr char kSimpleDataWords[] = "overlay2d.simple_data_words";
inline constexpr char kComplexDataWords[] = "overlay2d.complex_data_words";
/// Both lists' commands and data words, each counted with the heaviest group of either list as its worst unit: a chunk
/// of e groups holds at most e times it, whichever lists they are in (the per-list counts each bound only their own
/// list, so a term on both would charge a one-group chunk the worst group of each).
inline constexpr char kCommands[] = "overlay2d.commands";
inline constexpr char kDataWords[] = "overlay2d.data_words";
/// The deepest thread's work, which a dispatch costs at least whatever its group count (each thread resolves one pixel
/// through every command of its tile): the heaviest tile's commands, and the most data words one thread reads, over
/// every pixel of every tile: a covered pixel reads 2 words for each MASK or ALPHA command over its column
/// (tier0_resolve_common.slang, cover: its 64-sample mask, or its column's coverage and point bits) and none for a FILL.
/// Each is the frame's value as total and worst and per dispatch (Count::per_dispatch): a dispatch is charged one depth
/// whatever its size, and totals once each of the chunk's declared dispatches.
inline constexpr char kDepthThreadCommands[] = "overlay2d.depth_thread_commands";
inline constexpr char kDepthThreadDataWords[] = "overlay2d.depth_thread_data_words";
/// Each list's own deepest thread (the boundary cut's rows, ResolveForm::Boundary): the same two figures over that list's
/// tiles alone (ListWork::worst_tile_commands, worst_thread_data_words), per dispatch. A dispatch of one list is charged
/// its own list's depth, never the other list's.
inline constexpr char kSimpleDepthThreadCommands[] = "overlay2d.simple_depth_thread_commands";
inline constexpr char kSimpleDepthThreadDataWords[] = "overlay2d.simple_depth_thread_data_words";
inline constexpr char kComplexDepthThreadCommands[] = "overlay2d.complex_depth_thread_commands";
inline constexpr char kComplexDepthThreadDataWords[] = "overlay2d.complex_depth_thread_data_words";
/// The fragment work of the complex list's 4x4-complex sub-tiles (each pixel keeps up to KF = 6 fragments,
/// tier0_resolve_common.slang's Fragments), bounded from the strips alone: a fragment's state exists only as the kernel
/// runs, but its masks are in the strips. Per pixel of a complex sub-tile (tiles[3]'s bit), over its commands in order:
/// - kComplexBoundBlends bounds the fragments blended (overFixed). A FILL or ALPHA command blends all KF (applyAll). A
///   MASK command with a non-empty mask blends at most the fragments the masks so far cut the samples into: while the
///   pixel has seen at most two distinct partial masks, all translucent, no fragment can overflow (at most 4 cells) and
///   the fragments are the cells, so a mask already seen covers at most 2^(distinct - 1) of them and any other mask
///   meets at most 2^distinct; after a third distinct partial mask, or an opaque partial one (which may merge into a
///   fragment of its colour), at most KF.
/// - kComplexBoundCuts counts the applications that can cut a fragment (split or overflow merge): every partial MASK
///   application but a translucent one whose mask the pixel has already seen while it has seen at most two (a mask
///   that is a union of the fragments cuts none).
/// An opaque full paint (a FILL, an ALPHA at coverage 255, a MASK of every sample) leaves the pixel one fragment again,
/// as at its start (applyAll's and applyMask's opaque paths), so the masks seen before it are forgotten.
/// Every thread of a complex wide tile runs its commands, the frame's edge included, so the edge's pixels count.
inline constexpr char kComplexBoundBlends[] = "overlay2d.complex_bound_blends";
inline constexpr char kComplexBoundCuts[] = "overlay2d.complex_bound_cuts";
/// The deepest thread's bound cuts (kComplexBoundCuts at one pixel, the most of any pixel of the chunk's complex
/// sub-tiles), per dispatch as the other depths: a thread walks its pixel's commands in order, each cut a split or merge
/// over its fragments, so a dispatch costs at least its deepest pixel's fragment work whatever its group count. Its
/// commands depth alone prices a command of stripes' (one cut a pixel) and crossing's (a cut every command) alike.
inline constexpr char kComplexDepthThreadBoundCuts[] = "overlay2d.complex_depth_thread_bound_cuts";

/// One list's work, in the strip buffer's own counts: its tiles and groups, and its commands and data words in all and
/// in its heaviest group; and its deepest thread's (kDepthThread*), with its heaviest tile's words.
struct ListWork {
  std::uint32_t tiles = 0, groups = 0;
  std::uint64_t commands = 0, data_words = 0;              // over the list
  std::uint64_t worst_commands = 0, worst_data_words = 0;  // in its heaviest group
  std::uint64_t worst_tile_commands = 0;                   // its heaviest tile's commands (a thread's loop)
  std::uint64_t worst_tile_data_words = 0;                 // its heaviest tile's data words
  std::uint64_t worst_thread_data_words = 0;               // the most words one thread reads
  std::uint64_t bound_blends = 0, bound_cuts = 0;          // over the list (kComplexBoundBlends, kComplexBoundCuts)
  std::uint64_t worst_bound_blends = 0, worst_bound_cuts = 0;  // in its heaviest group of each
  std::uint64_t worst_thread_bound_cuts = 0;                   // the most bound cuts at one pixel
  bool operator==(const ListWork&) const = default;
};

struct Work {
  std::uint32_t tiles_per_group = 1;  // 64 / wide_w: one workgroup's tiles, the axis's unit
  ListWork simple, complex;
  std::uint64_t thread_commands = 0, thread_data_words = 0;  // the deepest thread's over both lists (kDepthThread*)
  bool operator==(const Work&) const = default;
};
/// `fragment_bounds`: whether the complex list's fragment bounds (kComplexBound*: a walk over every complex pixel's
/// masks) are counted; without them they read 0. Only a row that prices them needs them (prices_fragment_bounds), so
/// a section's work leaves them out and the node's sizes counts them where its plan's rows price them.
Work work_of(const tier0::StripBuffer& strips, bool fragment_bounds = true);
/// The complex list's fragment bounds added to `w` (work_of(strips, false)'s), as work_of(strips, true) counts them.
void add_fragment_bounds(const tier0::StripBuffer& strips, Work& w);
/// Whether `cost` prices a fragment-bound count (its counts or its provisional figure's).
bool prices_fragment_bounds(const graph::Cost& cost);

/// Why `strips`' two lists do not partition its raster's wide tiles ("" where they do): each of the tiles_x x tiles_y
/// tiles in exactly one of `simple` and `complex`, each index in range and listed once. The node refuses a section
/// whose lists do not (sizes), since its two lists' passes together write every pixel exactly once and nothing else
/// writes them. A raster of no tile partitions trivially (both lists empty).
std::string partition_error(const tier0::StripBuffer& strips);

/// The work counts the node's sizes give (the axis's extent first).
std::vector<graph::Count> counts(const Work& w);

/// A chunk of the axis (RecordContext::chunk, in groups) as the dispatches it records: per list, its first tile and
/// tile count (none for a list the chunk does not reach, or an empty one).
struct ListRange {
  bool complex = false;
  std::uint32_t first = 0, count = 0;  // in tiles of the list
  bool operator==(const ListRange&) const = default;
};
std::vector<ListRange> chunk_ranges(const Work& w, std::uint64_t begin, std::uint64_t end);
/// The boundary cut's chunk (ResolveForm::Boundary): groups [begin, end) of one list's own axis (kSimpleGroups or
/// kComplexGroups) as that list's tiles; none where the range holds no tile of it (an empty list's chunk).
std::optional<ListRange> list_chunk(const Work& w, bool complex, std::uint64_t begin, std::uint64_t end);

/// The work of one list range (a chunk's dispatch on that list), counted as work_of counts a list: the timed sweep's
/// per-chunk counts (tests/sweep_gpu_test.cpp). Nothing where the range is outside the list.
ListWork range_work(const tier0::StripBuffer& strips, const ListRange& r, std::uint32_t tiles_per_group,
                    bool fragment_bounds = true);

/// Today's grid for a dispatch over `tiles` tiles: (min(groups, 65535), ceil(groups / 65535)).
struct Grid {
  std::uint32_t x = 0, y = 0;
};
Grid grid(std::uint32_t tiles, std::uint32_t tiles_per_group);
/// The fused form's grid over `groups` units (both lists' groups; bind.py's FUSED reads the same from the pushed
/// lengths): ceil(groups / 65535) rows of ceil(groups / rows), so it launches fewer than `rows` groups past them.
Grid fused_grid(std::uint64_t groups);

/// The resolve's estimate on one device class: a Cost, or none where the class declares no estimate.
struct CostRow {
  gpu::DeviceClass device_class = gpu::DeviceClass::VulkanCore;
  std::optional<graph::Cost> cost;  // the one-template forms' (Fused, and Separate's comparison arm)
  /// The boundary cut's two rows, keyed by list (ResolveForm::Boundary): the simple template's over kSimpleGroups and
  /// the simple list's counts, the complex template's over kComplexGroups and the complex list's.
  std::optional<graph::Cost> simple, complex;
};

/// The node's table, one row per class it registers on (D21; cost.cpp says where each figure comes from).
std::span<const CostRow> cost_rows();

/// B, the bracket constant of the sitting apple_tile's row is calibrated from (graph/check/calibrate.h, CostCalibration::
/// bracket_ns), at which judge_runs caps what it subtracts (RunJudgeOptions::calibrated_bracket_ns); it names the same
/// run id as the row's comment. None while the row is Provisional: the sitting's accepted fit sets both together.
inline constexpr std::optional<std::uint64_t> kOverlay2dBracketNs = std::nullopt;

/// What the pass declares from `rows` on `device_class`: the row's Cost (none where the row has none).
std::optional<graph::Cost> declared_cost(std::span<const CostRow> rows, gpu::DeviceClass device_class);
/// What the boundary cut's template for one list declares from `rows` on `device_class` (CostRow::simple or complex).
std::optional<graph::Cost> declared_list_cost(std::span<const CostRow> rows, gpu::DeviceClass device_class, bool complex);

}  // namespace palladion::render::overlay2d
