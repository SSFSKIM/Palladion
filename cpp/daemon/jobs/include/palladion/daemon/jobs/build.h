// The build job's stages (C1 FD3; gate K9.a): K1's build stages as library calls
// (palladion/ir/build.h), with the stages that are not K1's put in the places its header
// marks. The build computes nothing of its own beyond them.
//
//   from_wire, validate_stage                          K1
//   typeset_stage                                      here: Y6 through pld_typeset
//   glyph_stage                                        here: C3's glyph binding (V8 may move it
//                                                      after layout, to bind re-wrapped text)
//   solve_stage, resolve_stage                         K1
//   layout_stage                                       here: Y6's layout at key poses
//   moving_stage                                       K1
//   the simulations (src/bakes.h)                      here: P3's, what of them is worked out (the `bake` job does)
//   the shaders (src/shader_stage.h)                   here: C12 N6's compile, beside all of the above
//   light_stage                                        K1; it asks the shaders what things look like: here (src/shader_answers.cpp and
//                                                      shader_stage.cpp's says())
//   blob_stage                                         here: C6's blob store
//   entity_stage, finish                               K1
//   the shaders' check                                 here: each run on what the finished scene gives it
#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <optional>
#include <span>

#include "palladion/ir/blobs.h"
#include "palladion/ir/build.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::daemon::jobs {

/// Calls this process has made into the typesetting library (pld_typeset) from the build's
/// stages. Rendering and replay make none (FD3's closure): a closed package carries its
/// glyph outlines, so a render that moved this counter would have broken the closure.
std::uint64_t typeset_calls();
/// Those the calling thread made. A job makes each of its own from the thread it runs on, and
/// others run beside it, so a job reports the difference of this count.
std::uint64_t typeset_calls_on_this_thread();

/// Typesets every Text and Equation node in one batch and writes `baked.typeset`: per node
/// its outlines as one PathData resource in frame units (the library's em times the style's
/// font_size, y up, origin at the first baseline) and its box (width, height, depth) in
/// frame units. A node that declares Glyph children (C3 AD9) also gets its items, every one the
/// library emits, in its emission order: each item's own outline as a resource
/// (daemon::item_outline, palladion/daemon/core/item_outline.h: the library's outline as
/// returned, so equal outlines are one resource), its transform from outline units to frame
/// units (the library's times the font size), its key (source range and the ordinal of
/// eval::item_keys) and its flags. A request the library refuses is a TYPESET_* error naming
/// the node and its source line, with the library's message. The font files that a text's style
/// names come from the blob store at `blobs` (font_files.h); one that isn't there is a LOCK_BLOB_*
/// error at the node's line. The one writer of `baked.typeset`.
bool typeset_stage(ir::PackageBuild& build, ir::Diagnostics& diagnostics, const std::filesystem::path& blobs = {});

/// Binds every declared Glyph to its item (C3 AD9): per Text or Equation with Glyph children,
/// the children's keys in node order, each child's own key then its alternates', against its
/// typeset items' keys (eval::bind_glyphs, GlyphBinding::Declared), writing each Glyph's `item`
/// and each alternate's. A mismatch is GLYPH_STRUCTURE_STALE naming the typeset node, its id and
/// source line. The one writer of `Glyph.item` and `GlyphAlt.item`, and a stage
/// of its own in the build's sequence, so it can move to after layout when text re-wraps (V8).
bool glyph_stage(ir::PackageBuild& build, ir::Diagnostics& diagnostics);

// Measurement-only outputs. Ordinary builds store only child placements;
// text ink is available while the layout stage owns the typesetter's answer.
struct LayoutMeasurement {
  struct Ink {
    std::uint32_t node;
    double x0, y0, x1, y1;
  };
  schema::LayoutBoxT root;
  std::vector<Ink> text_ink;
};

/// Lays out every flex and grid container at its key poses with the library's layout (Y6) and
/// writes `baked.layout`: what an item's box is, the coordinates, and what a key pose is are in
/// src/layout.cpp's header. Refusals are LAYOUT_UNSUPPORTED or TYPESET_*, naming the node.
/// Makes one counted call into the library, holding: one tree per root container per key pose
/// of that root; one tree per root a spanned pose touches, where that pose's counterfactual
/// differs from the root's real tree at its end or just before; and one per typeset leaf that a
/// width reaches and that is out of its container's flow in a state on screen, setting it alone
/// on one line; or none. Before it, in a build where a turned, stretched or mirrored text in a
/// container's flow states `width`, or a pose assigns it one, one more, setting those texts
/// alone in one batch.
/// For a static read, also fill the named root's own box (measurement->root.node);
/// unlike its items it has no placement in a parent and never goes into baked.layout.
bool layout_stage(ir::PackageBuild& build, ir::Diagnostics& diagnostics, LayoutMeasurement* measurement = nullptr);

/// The layout trees this process has sent to the library: one per root container per key pose
/// of that root (a measure of the stage's work, for its tests).
std::uint64_t layout_trees();

/// One blob a package names (its `blobs` table), and what the blob store holds for it.
struct BlobEntry {
  std::string id;           // "sha256:<64 hex>", as C6 names blobs
  std::uint64_t size = 0;   // as the package states it; 0 is a size not stated
  std::string role;         // the package's non-semantic label ("narration", ...)
  std::string name;         // what the script calls it, where the package says so (a picture's file)
  bool present = false;     // a file at its store path
  std::uint64_t stored = 0; // the stored file's size, when present
};

/// The store path of a blob: `<root>/sha256/<2 hex>/<64 hex>` (C6's local layout).
std::filesystem::path blob_path(const std::filesystem::path& root, const std::string& id);

/// The blobs in the store at `root`, for whoever draws from them: each mapped, and hashed when it is first read whole.
std::shared_ptr<const ir::Blobs> blobs_at(const std::filesystem::path& root);

/// Every blob the package names, in its table's (digest) order, looked up in the store
/// at `root` (none present when `root` is empty).
std::vector<BlobEntry> list_blobs(const schema::ScenePackage& package, const std::filesystem::path& root);

/// Checks that every blob the package names is in the store at `root`, with the size the
/// package states and the digest that is its id (C6-D8: the daemon checks existence and
/// digest when it closes the package). A blob that is absent is LOCK_BLOB_MISSING; one of
/// another size, another digest or unreadable is LOCK_BLOB_MISMATCH, C6's codes, each naming
/// the blob, its role and the store. A file whose digest this process remembers (C6-D8: by
/// device, inode, size, modification and change time, for a file both of whose times were a
/// second older than its hash and whose change time is not a whole second, as on a file system
/// that records only seconds) is compared by that digest and not read.
bool blob_stage(ir::PackageBuild& build, const std::filesystem::path& root, ir::Diagnostics& diagnostics);

/// The blob files this process has read and hashed in the blob stage (a measure of its work,
/// for its tests: a file whose digest is remembered does not move it).
std::uint64_t blob_hashes();

namespace detail {
/// Moves the clock the blob stage's memo compares a file's times with (0 outside tests), so a
/// test makes a file it just wrote old enough to be remembered without a sleep. Empties the
/// memo: a digest admitted under one clock is not trusted under another.
void set_blob_clock_offset(std::chrono::nanoseconds offset);
}  // namespace detail

/// How far a simulation of the scene (package.fbs Bake) is worked out.
struct BakeState {
  std::uint32_t node = 0;  // the Bake
  std::string called;      // the first thing that it moves, as a script calls it
  std::uint32_t done = 0;  // samples there are
  std::uint32_t of = 0;
  std::uint32_t before = 0;  // steps still to be worked out before the first of them
  std::int64_t begin = 0, step = 0;  // Flicks: the scene's time at the first of them, and from one to the next
  bool own_time = false;  // that is a time of its own, not the scene's
};

struct BuildOptions {
  unsigned threads = 0;
  std::filesystem::path blob_root;  // the request's blobs root (C6's store); empty: none given
  /// When set, each stage that ran, in order, with its wall time in seconds ("finish" last):
  /// the edit loop's build phases, by owner (K9.c).
  std::vector<std::pair<std::string, double>>* stage_seconds = nullptr;
  /// What builds before this one measured of the light that surfaces send on, by what that read: same bytes, less waiting.
  eval::KeptSentLight* kept_light = nullptr;
  std::uint32_t light_places = 1024;  // the most that it is told at
  /// Its shaders' code for the other backend is asked for and not waited for (jobs.fbs BuildRequest.drawn_here).
  bool drawn_here = false;
  std::vector<BakeState>* bakes = nullptr;  // when set, the scene's simulations
};
/// The one that the daemon's build jobs share.
eval::KeptSentLight& kept_sent_light();

/// Every stage, in FD3's order, from the wire to the package.
std::optional<ir::BuiltPackage> build_package(std::span<const std::uint8_t> wire, ir::Diagnostics& diagnostics,
                                              const BuildOptions& options = {});

}  // namespace palladion::daemon::jobs
