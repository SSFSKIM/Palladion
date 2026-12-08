// The build job's stages (C1 FD3; gate K9.a): K1's build stages as library calls
// (palladion/ir/build.h), with the stages that are not K1's put in the places its header
// marks. The build computes nothing of its own beyond them.
//
//   from_wire, validate_stage                          K1
//   typeset_stage                                      here: Y6 through pld_typeset
//   solve_stage, resolve_stage                         K1
//   layout_stage                                       here: Y6's layout at key poses
//   bake_stage                                         K1
//   blob_stage                                         here: C6's blob store
//   entity_stage, finish                               K1
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <optional>
#include <span>

#include "palladion/ir/build.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::daemon::jobs {

/// Calls this process has made into the typesetting library (pld_typeset) from the build's
/// stages. Rendering and replay make none (FD3's closure): a closed package carries its
/// glyph outlines, so a render that moved this counter would have broken the closure.
std::uint64_t typeset_calls();

/// Typesets every Text and Equation node in one batch and writes `baked.typeset`: per node
/// its outlines as one PathData resource in frame units (the library's em times the style's
/// font_size, y up, origin at the first baseline) and its box (width, height, depth) in
/// frame units. A request the library refuses is a TYPESET_* error naming the node and its
/// source line, with the library's message. The one writer of `baked.typeset`.
bool typeset_stage(ir::PackageBuild& build, ir::Diagnostics& diagnostics);

/// Lays out every flex and grid container at its key poses with the library's layout (Y6) and
/// writes `baked.layout`: what an item's box is, the coordinates, and what a key pose is are in
/// src/layout.cpp's header. Refusals are LAYOUT_UNSUPPORTED or TYPESET_*, naming the node.
/// Makes one counted call into the library, holding one tree per root container per key pose
/// of that root, or none.
bool layout_stage(ir::PackageBuild& build, ir::Diagnostics& diagnostics);

/// The layout trees this process has sent to the library: one per root container per key pose
/// of that root (a measure of the stage's work, for its tests).
std::uint64_t layout_trees();

/// One blob a package names (its `blobs` table), and what the blob store holds for it.
struct BlobEntry {
  std::string id;           // "sha256:<64 hex>", as C6 names blobs
  std::uint64_t size = 0;   // as the package states it; 0 is a size not stated
  std::string role;         // the package's non-semantic label ("narration", ...)
  bool present = false;     // a file at its store path
  std::uint64_t stored = 0; // the stored file's size, when present
};

/// The store path of a blob: `<root>/sha256/<2 hex>/<64 hex>` (C6's local layout).
std::filesystem::path blob_path(const std::filesystem::path& root, const std::string& id);

/// Every blob the package names, in its table's (digest) order, looked up in the store
/// at `root` (none present when `root` is empty).
std::vector<BlobEntry> list_blobs(const schema::ScenePackage& package, const std::filesystem::path& root);

/// Checks that every blob the package names is in the store at `root`, with the size the
/// package states and the digest that is its id (C6-D8: the daemon checks existence and
/// digest when it closes the package). A blob that is absent is LOCK_BLOB_MISSING; one of
/// another size, another digest or unreadable is LOCK_BLOB_MISMATCH, C6's codes, each naming
/// the blob, its role and the store.
bool blob_stage(ir::PackageBuild& build, const std::filesystem::path& root, ir::Diagnostics& diagnostics);

struct BuildOptions {
  unsigned threads = 0;
  std::filesystem::path blob_root;  // the request's blobs root (C6's store); empty: none given
};

/// Every stage, in FD3's order, from the wire to the package.
std::optional<ir::BuiltPackage> build_package(std::span<const std::uint8_t> wire, ir::Diagnostics& diagnostics,
                                              const BuildOptions& options = {});

}  // namespace palladion::daemon::jobs
