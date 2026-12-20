// Standalone eight-step N1 control. Opening batches use the private
// resolver; later views borrow one program and rank-addressed edits.
#pragma once
#include <opening.h>
#include <ranges>
#include <stdexcept>

namespace palladion::pq::opening {
class Gather {
 public:
  enum class Lookup { Blocks, Direct16 };
  enum class Refresh { Batch, Inline };
  using Masks=std::array<uint32_t,7>; // indexed by compact opening page, then k-1
  struct Cost {
    size_t fetches=0, builds=0;
    size_t program_bytes=0, anchor_bytes=0, retained_bytes=0;
    size_t palette_bytes=0, mask_bytes=0, staged_bytes=0;
    size_t temporary_bytes=0, setup_bytes=0;
    size_t nominations=0, nominated_union=0, opening_sites=0;
    size_t opening_pages=0, opening_calls=0, opening_clear=0, opening_planes=0;
    size_t opening_read=0, opening_resets=0, opening_paint_writes=0;
    // Additional capacity (palette_bytes) excludes the program's slots;
    // staged_bytes includes logical payload even when written there.
    size_t edits=0, index_bytes=0, recycled_bytes=0, spill_bytes=0;
    size_t rows=0, local_bytes=0, stage_peak_bytes=0;
    size_t mask_rows=0, mask_updates=0, mask_expand_bytes=0;
    // Logical operands, not bus traffic. Lookup cost is per actual
    // paint() call; base cost is per pose view, not per paint.
    size_t schedule_bytes=0, nomination_bytes=0, lookup_bytes=0, base_bytes=0;
    bool dense=false;
  };
  Gather(render::tier0::ThreadPool&,render::tier0::PathResource,Lookup=Lookup::Direct16,
         Refresh=Refresh::Inline);

  // A false return requires ordinary production for the entire exposure.
  // Consume synchronously before another build, even one that fails.
  bool build(const scene::FrameDescription&,bool external=false);
  // Colour-only fallback for a different k0. Use a separate ordinary
  // k0 view at replay; the anchor and owner tags now describe k1.
  bool build_tail(const scene::FrameDescription& f) { return bind(f,false,1); }
  bool tail_only() const { return tail; }
  // Only after a refused build. Share the same one-program cache
  // with the ordinary eight-step producer; do not retain two donors.
  Probe& fallback() {
    if (last_pose) throw std::logic_error("accepted exposure");
    return probe;
  }
  std::span<const uint32_t> edits() const { return probe.opening_changes(); }
  const Surface& opening() const;
  retained::View view(unsigned k) const; // read paint(rank), not the base span
  // Yield an independent array. In particular const auto& steps=masks[j]
  // extends the returned value's lifetime; no shared expansion scratch.
  auto masks() const {
    return std::views::iota(size_t{0},last_pose ? opening().raw.size() : size_t{0})
        | std::views::transform([this](size_t j) -> Masks {
            if (!lanes.empty()) return lanes[j];
            Masks result{};
            for (size_t row=0;row<work.mask_rows;++row) {
              const auto mask=packed[j*work.mask_rows+row];
              for (auto steps=members[row];steps;steps&=steps-1)
                result[std::countr_zero(steps)]=mask;
            }
            return result;
          });
  }
  const Cost& cost() const { return work; }
  // After a gap always scatter the full opening, even on a producer hit.
  bool seed() const { return full; }
  std::span<const uint8_t> changed() const;

 private:
  bool bind(const scene::FrameDescription&,bool external,unsigned first_step);
  bool advance(const scene::FrameDescription&,unsigned first_step);
  bool tail=false;
  void stage(const scene::FrameDescription&,retained::View);
  Probe probe;
  Lookup lookup;
  Refresh refresh_mode;
  std::optional<retained::View> last_pose;
  std::vector<retained::View::Block> directory;
  std::vector<uint16_t> offsets;
  std::array<uint32_t,7> first{};
  std::array<uint8_t,7> paint_row{}, members{};
  std::vector<uint32_t> packed;
  std::vector<render::tier0::Paint> staged; // overflow beyond recycled Producer slots
  std::vector<Masks> lanes;
  Cost work;
  bool full=true;
};
}  // namespace palladion::pq::opening
