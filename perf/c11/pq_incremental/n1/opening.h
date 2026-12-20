// Serial private CPU control. Full 64-wide program, selective 8x4 replay.
#pragma once
#include "retained.h"
#include <array>
#include <bit>
#include <optional>
#include <span>
#include <vector>

namespace palladion::pq::opening {
using Record=std::array<uint16_t,8>;
using Page=std::array<Record,32>;
struct Work {
  bool seed=false;
  size_t bytes=0, pages=0, ranks=0, postings=0, candidates=0, changed=0;
  size_t resolved=0, compared=0; // individual records, not allocated page slots
};

// Same ordering as the tight grid. Only the opening owns labels; a
// missing page in a patch inherits that opening, never a previous patch.
struct Surface {
  std::vector<uint32_t> address; // (first compact page << 8) | columns
  // Opening is directly indexed. For later poses the page ordinal
  // instead indexes one descriptor and only changed lanes exist.
  std::vector<Page> raw;
  struct Block { uint32_t first, lanes; };
  std::vector<Block> blocks;
  std::vector<Record> changes;
  const Record* override_at(uint32_t pixel) const {
    const auto [first,lanes]=blocks.at(pixel/32);
    const auto bit=1u<<(pixel%32);
    if (!(lanes&bit)) return nullptr;
    return &changes.at(first+std::popcount(lanes&(bit-1)));
  }
  std::vector<uint32_t> owners;
  std::vector<render::tier0::Paint> paints;
  uint32_t pick(size_t pixel) const {
    const auto rank=owners.at(pixel);
    return rank ? paints.at(rank-1).entity : 0;
  }
};

class Probe {
 public:
  // Additional retained index and anchor bytes, separate from the program.
  static constexpr size_t default_limit=5u<<20;
  Probe(render::tier0::ThreadPool&,render::tier0::PathResource,size_t bound=default_limit);
  ~Probe();

  // First demand of each exposure must be its opening (step zero). If the
  // opening product is already served elsewhere, call skip_opening instead.
  // False requires ordinary production. Consume a true result before the
  // next call; no part of the dense reference enters this API.
  bool build(const scene::FrameDescription&,size_t step);
  const retained::View& fallback() const { return ordinary.value(); }
  void skip_opening() { paired=false; }
  const Work& last() const { return work; }
  const retained::Cost& program_cost() const { return producer.last(); }
  // Pin a successful result across later poses (including replacement).
  // Serial consumer: release before asking for another opening.
  std::shared_ptr<const Surface> pin() const;
  Record record(unsigned x,unsigned y) const;
  uint32_t pick(unsigned x,unsigned y) const; // opening only
  // k>0 vs current opening; hot k=0 vs previous retained opening.
  std::span<const uint8_t> changed() const { return different; }
  // Hot opening only, indexed like raw. Empty means no usable predecessor.
  std::span<const uint32_t> opening_changes() const { return edits; }
  // Successful non-seeds only. Original header * 8 + horizontal group;
  // consume before the next call (the same page list drives resolve).
  std::span<const uint32_t> candidate_pages() const { return selected; }

 private:
  struct Anchor;
  render::tier0::ThreadPool& pool;
  retained::Producer producer;
  const size_t limit;
  std::shared_ptr<Anchor> anchor;
  std::optional<retained::View> ordinary;
  bool paired=false;
  Work work;
  std::vector<uint32_t> selected, edits;
  std::vector<uint8_t> different;
  std::shared_ptr<Surface> patch;
};
}  // namespace palladion::pq::opening
