// Places that a kernel asks the shaders of a package about which surfaces wear (materials.h says what a view's surfaces make of
// them): light that goes from thing to thing meets a surface where no view shows it, and what the surface is there its author's code says, which
// no kernel but its own has. So whoever follows light does it in waves. A wave's threads each go on until they meet such a surface; then they write
// down the place into a slot of their own and put the slot on that shader's list (shaders/view3d/asked.slang). `groups` says how much there is on the lists;
// `answers` runs each shader over its own; and the next wave takes up those that asked. What a place is told is what a view's point
// is told, but for a pixel as wide as at the length of the whole way there, and changes to the next one as in a picture 1,024 times finer
// (docs/doperpowers/specs/2026-12-25-materials-exactly.md).
//
// An implementation that asks has four slots for it and three kinds of passes: `begin` once, and for each wave but the last one `groups` and
// `answers`, by turns 0 and 1. The waves' own passes write Work and are dispatched from Groups.
//
// Copies of a thing with numbers of their own for its shader can't be asked about yet, nor painted surfaces (refusal).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/materials/materials.h"
#include "palladion/scene/description.h"

namespace palladion::render::materials {

class Asked {
 public:
  enum Slot : std::uint32_t { Initial, Work, Made, Groups, kSlots };
  static constexpr std::uint64_t kSlotsMost = std::uint64_t(1) << 20;
  struct Room {
    std::uint64_t slots = 0;  // places at once
    std::uint32_t own = 0;    // words that the asker keeps for each; they lie on 16 bytes
  };
  /// Why a frame's surfaces can't be asked about, as the end of a sentence that begins "a frame with", or null.
  static const char* refusal(const scene::Scene3&);

  /// The shaders' modules and pipelines go behind `x`'s, for a node whose own slots begin with `first` for this, and whose input `textures` are those
  /// that shaders make.
  Asked(std::shared_ptr<const package::Package>, graph::Executable& x, gpu::DeviceClass, std::uint32_t first, std::uint32_t textures);

  static std::vector<graph::SlotTemplate> slots();
  /// Their bytes at the end of `s.slots`, and what `answers` costs among its counts; or why there is no room, in `s.error`.
  void sizes(const graph::SizeContext&, Room, graph::Sizes& s) const;
  void put(const graph::CpuContext&, Room, std::uint32_t step) const;  // of the shutter's step whose turns the looks have

  std::vector<graph::PassTemplate> begin(const graph::NodeShape&) const;  // one or two
  graph::PassTemplate groups() const;
  graph::PassTemplate answers(const graph::NodeShape&) const;
  void record_begin(graph::RecordContext&, std::uint32_t which) const;  // which of `begin`
  /// `across`: how many of the asker's own groups are in a row.
  void record_groups(graph::RecordContext&, Room, std::uint32_t turn, std::uint32_t across) const;
  void record_answers(graph::RecordContext&, Room, std::uint32_t turn) const;
  /// Where in Groups the three words lie of the dispatch that goes over all that asked, 64 to a group.
  std::uint64_t over_all(const void* frame, Room, const graph::Sizes&) const;
  /// A shader that takes more than the device gives a dispatch is refused in words of use to its author.
  bool fits(const graph::FitContext&, Room) const;

 private:
  std::shared_ptr<const package::Package> package_;
  gpu::DeviceClass cls_;
  std::uint32_t first_, textures_, handles_ = 0, groups_ = 0;
  std::vector<std::int64_t> pipeline_;  // by the shader's place in the package, or -1
};

}  // namespace palladion::render::materials
