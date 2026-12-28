// What a frame's nodes are told of the instants that its light is read from, and how a place of one picture is found at
// another instant (shaders/kept/there.slang).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/eval/tables.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/description.h"

namespace palladion::render::kept {

inline constexpr std::uint32_t kMostKeys = 2;

/// A key as those that read it have it: the scene at its instant, in whose view it is a picture of this size, its margin with it.
struct Seen {
  std::shared_ptr<const scene::FrameDescription> seen;
  std::uint32_t width = 0, height = 0;
  std::shared_ptr<const view3d::FrameData> view;  // its own: where its corners are
};
// there.slang's.
struct KeyPlace {
  view3d::SurfaceCamera camera;
  float ahead[4], x[4], y[4];
};
static_assert(sizeof(KeyPlace) == 112);
struct Carried {
  float row[3][4];
  std::uint32_t there = 0, number = 0, pad[2]{};
};
static_assert(sizeof(Carried) == 64);
struct CopiedThere {
  std::uint64_t which = 0, matrices = 0;
  float space[3][4], below[3][4];
  std::uint32_t child = 0, rows = 0, pad[2]{};
};
struct ReshapedThere {
  std::uint64_t now = 0, then = 0, corners = 0;
  std::uint32_t first = 0, pad = 0;
  float here[3][4], there[3][4];
};
static_assert(sizeof(CopiedThere) == 128 && sizeof(ReshapedThere) == sizeof(CopiedThere));  // they lie among one another
struct Finder {
  view3d::SurfaceCamera camera;
  std::uint32_t draws = 0, chunks = 0, carried = 0, keys = 0;
  KeyPlace key[kMostKeys];
};
static_assert(sizeof(Finder) == 64 + 16 + 112 * kMostKeys);
struct Tables {
  std::uint64_t key[kMostKeys]{};
  std::uint64_t copies = 0, pad = 0;
  view3d::abi::CopiedPlaces places;
};
static_assert(offsetof(Tables, places) == 8 * kMostKeys + 16);

/// A draw of which no one matrix says where it is at a key's instant: its copies stand elsewhere (`rows`), or it has another shape there,
/// of the same triangles (none). Carried::number counts them. The addresses are left out.
struct Elsewhere {
  std::uint32_t key = 0, draw = 0, other = 0;  // `other`: the draw there
  std::shared_ptr<const eval::RowWork> rows;
  CopiedThere copied;
  ReshapedThere reshaped;
};
/// By draw of `from`, which draw it is there: a thing is known by its node and its place among that node's draws.
std::vector<std::uint32_t> draws_there(const scene::Scene3& from, const scene::Scene3& there);
inline constexpr std::uint32_t kNotThere = 0xFFFFFFFFu;

/// Where a picture's draws are in the keys.
struct Places {
  std::vector<Carried> carried;  // by key, and then by draw
  std::vector<Elsewhere> elsewhere;
};
Places places_there(const scene::FrameDescription&, std::uint32_t step, std::span<const Seen> keys);
/// Whose rows those are, each once.
std::vector<std::shared_ptr<const eval::RowWork>> works_there(std::span<const Elsewhere>);
/// Of which keys corners are read, ascending; where there are any, the picture's own are too.
std::vector<std::uint32_t> reshaped_in(std::span<const Elsewhere>);

/// Of a view that reads two keys, or one twice (regions::Producers::kept).
struct FrameData {
  std::vector<Seen> keys;
  std::uint32_t before = 0, after = 0;  // of `keys`
  float weight = 0;                     // how far to the second

  /// Of a picture of `d` at `step` that reads them, found once for all who ask.
  std::shared_ptr<const Places> places(const scene::FrameDescription& d, std::uint32_t step) const;

 private:
  struct Found;
  std::shared_ptr<Found> found_ = begin();
  static std::shared_ptr<Found> begin();
};

/// What a kernel finds places by, from a picture of `d` at `step`, seen by `camera`, in the keys: Finder and what comes after it,
/// to `to`. finder_bytes of it, a multiple of 16.
std::size_t finder_bytes(const view3d::FrameData&, std::size_t keys);
void put_finder(const view3d::FrameData&, std::uint32_t step, const view3d::SurfaceCamera& camera, const FrameData& keys, std::byte* to);

}  // namespace palladion::render::kept
