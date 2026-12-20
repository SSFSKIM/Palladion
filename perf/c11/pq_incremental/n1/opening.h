// Serial private CPU control. Full 64-wide program, selective 8x4 replay.
#pragma once
#include "retained.h"
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace palladion::pq::opening {
using Record=std::array<uint16_t,8>;
using Page=std::array<Record,32>;
struct Work {
  bool seed=false;
  size_t bytes=0, pages=0, ranks=0, postings=0, candidates=0, changed=0;
  bool guarded=false, compiled=false;
  size_t original=0, live=0, suffix=0;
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
  Record record(unsigned x,unsigned y) const;
  uint32_t pick(unsigned x,unsigned y) const; // opening only
  // k>0 vs current opening; hot k=0 vs previous retained opening.
  std::span<const uint8_t> changed() const { return different; }
  // Successful non-seeds only. Original header * 8 + horizontal group;
  // consume before the next call (the same page list drives resolve).
  std::span<const uint32_t> candidate_pages() const { return selected; }

 private:
  struct Anchor;
  render::tier0::ThreadPool& pool;
  retained::Producer producer;
  const size_t limit;
  std::unique_ptr<Anchor> anchor;
  std::optional<retained::View> ordinary;
  bool paired=false;
  Work work;
  std::vector<uint32_t> selected;
  std::vector<uint8_t> different;
  std::vector<uint32_t> delta_base;
  std::vector<Page> delta;
};
}  // namespace palladion::pq::opening
