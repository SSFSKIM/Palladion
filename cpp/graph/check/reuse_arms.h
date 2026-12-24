// graph-check's part 2 arms (C12 N3's M3): reuse equals rendering again, and products of other frames, over an extension
// of the world of its own (register_reuse), so the class graph-cost salts and times does not move. The comparison and
// the runner are the shared library's (palladion/graph/check/reuse.h).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "harness.h"
#include "palladion/graph/check/reuse.h"

namespace palladion::graph::check {

/// The arms' kinds, `shared` ones being registered kinds copied under another id (the same kernels):
///   g.mad.h16.shared {p, load}   g.mad.h16's arithmetic, in a group of two members of equal bytes: .whole, one
///                                dispatch, and .halves, two
///   g.over.u8.shared, g.lerp.h16.shared, g.mad.u8.shared   {p}
///   g.src.shared {p}             g.mad.h16.shared's arithmetic with one member, for a place other frames read
///   g.shapes.shared {seed, cell}, g.blur.shared {radius}   two kinds with an ids port
///   g.part.records {in}          a shared picture as g.f32b records, laid out for the capacity "records" where the
///                                table holds more than the picture's
///   g.part.picture {in}          its reader, over whatever parts the stored product has
///   g.window {in, frames}        its input and the frames read at -2, -1, +1 and +2 of it, weighted
///   fused: g.fuse.F1.shared      g.mad.h16.shared (.whole) > g.over.f32, where its `load` is at most kReuseLoadMost
///          g.fuse.F2.shared      g.over.u8.shared > g.lerp.f32
///          g.fuse.F3.shared      g.lerp.h16.shared > g.mad.u8.shared > g.over.f32
///          g.fuse.F4.shared      g.mad.u8 > g.lerp.h16.shared > g.mad.f32
void register_reuse(Registry& r);
inline constexpr std::uint32_t kReuseLoadMost = 4;

/// What the arms share: register_reuse's snapshot warmed on `base`'s device, and the bench over it.
struct ReuseWorld {
  std::shared_ptr<const RegistrySnapshot> registry;
  reuse::Bench bench;
};
/// Null pipelines, with `error`, where they cannot be warmed. `submit_waits`: Bench::submit_waits.
ReuseWorld reuse_world(const Exec& base, bool submit_waits, std::string* error);

/// Reuse equals rendering again: compare_forms over the four fused forms (reuse.h lists the runs); F1 past its fit
/// check, where a kept product is not elided and says so before the resolver answers; one product stored at two splits,
/// by the split size and, under one key, by a capacity its reader does not share; and a frame whose shared products'
/// ids are demanded, which gives the picture and the ids it gives keeping them where it publishes them from units of
/// their own, drawing each again for its ids, and where its own unit hosts them, or one, drawing each hosted one once.
void reuse_arm(const Exec& base, bool submit_waits = false, std::vector<std::vector<std::uint8_t>>* captures = nullptr);

/// Other frames: a scene of kWindowFrames whose every frame reads its place at the two frames either side, rendered in
/// order with all of them in flight and shuffled, each also over a store that permits a frame's unit to host what it
/// publishes (which it does where it reads nothing still in flight), and as two shards split at every boundary with a
/// store each, its graph built again each time. Each frame has the CPU's bytes (exact.h's model and the window's
/// weights), the same frame key and the same product key per (frame, place) however it was reached, and another key and
/// other bytes when any one neighbour is another picture; each store holds one production of every frame its shard's
/// windows reach, the scene's first and last frames (whose windows are partly absent) included.
void other_frames_arm(const Exec& base, bool submit_waits = false,
                      std::vector<std::vector<std::uint8_t>>* captures = nullptr);
inline constexpr std::uint32_t kWindowFrames = 6;
inline constexpr std::int32_t kWindowReach = 2;

}  // namespace palladion::graph::check
