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

namespace palladion::render::regions { class FrameContext; }

namespace palladion::render::kept {

inline constexpr std::uint32_t kMostKeys = 6, kMostLevels = 3, kNoPart = 255, kNoMap = 0xFFFFFFFFu;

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
  std::uint32_t stride[kMostKeys]{}, pad[2]{};
  KeyPlace key[kMostKeys];
  std::uint32_t part[kMostKeys][6];
};
static_assert(sizeof(Finder) == 64 + 16 + 32 + 112 * kMostKeys + 24 * kMostKeys);
struct Tables {
  struct Light {
    std::uint64_t lamps = 0, round = 0;
  } key[kMostKeys];
  std::uint64_t span[kMostLevels]{};
  std::uint64_t copies = 0;
  view3d::abi::CopiedPlaces places;
};
static_assert(offsetof(Tables, places) == 16 * kMostKeys + 8 * kMostLevels + 8);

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

/// Of a view that reads keys (regions::Producers::kept). Of a span `keys` are the one that its picture is not of, that one, and
/// then the instants between them at which it asks, whose own data `between` has in the same order.
struct FrameData {
  struct Level {
    std::uint32_t before = 0, after = 0;  // of `keys`
    std::uint32_t map = kNoMap;           // 0 or 1: which of the two their span's map is of; kNoMap: one key alone answers
    float weight = 0;                     // how far to the second
    bool operator==(const Level&) const = default;
  };
  std::vector<Seen> keys;
  std::vector<Level> levels;  // the coarsest first
  std::vector<std::shared_ptr<const regions::FrameContext>> between;

  /// Of a picture of `d` at `step` that reads them, found once for all who ask.
  std::shared_ptr<const Places> places(const scene::FrameDescription& d, std::uint32_t step) const;

 private:
  struct Found;
  std::shared_ptr<Found> found_ = begin();
  static std::shared_ptr<Found> begin();
};

/// uint4 a pixel of a key's first component, for lamps in so many nodes.
constexpr std::uint32_t stride_of(std::uint32_t nodes) { return nodes <= 2 ? 1 : 1 + (nodes - 2 + 3) / 4; }
/// The nodes of a scene's lamps' shares, or none where they are asked for another way (view3d::many_lamps).
std::vector<std::vector<std::uint32_t>> nodes_of(const scene::Scene3&);

/// What a kernel finds places by, from a picture of `d` at `step`, seen by `camera`, in the keys: Finder and what comes after it,
/// to `to`. finder_bytes of it, a multiple of 16.
std::size_t finder_bytes(const view3d::FrameData&, std::size_t keys);
void put_finder(const view3d::FrameData&, std::uint32_t step, const view3d::SurfaceCamera& camera, const FrameData& keys, std::byte* to);

}  // namespace palladion::render::kept
