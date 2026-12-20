// Standalone eight-step N1 control. Opening batches use the private
// resolver; later views borrow one program and rank-addressed edits.
#pragma once
#include <opening.h>
#include <stdexcept>

namespace palladion::pq::opening {
class Gather {
 public:
  using Masks=std::array<uint32_t,7>; // indexed by compact opening page, then k-1
  struct Cost {
    size_t fetches=0, builds=0;
    size_t program_bytes=0, anchor_bytes=0, retained_bytes=0;
    size_t palette_bytes=0, mask_bytes=0, staged_bytes=0;
    size_t temporary_bytes=0, setup_bytes=0;
    size_t nominations=0, nominated_union=0, opening_sites=0;
    // Additional capacity (palette_bytes) excludes the program's slots;
    // staged_bytes includes logical payload even when written there.
    size_t edits=0, index_bytes=0, recycled_bytes=0, spill_bytes=0;
    bool dense=false;
  };
  Gather(render::tier0::ThreadPool&,render::tier0::PathResource);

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
  std::span<const Masks> masks() const { return lanes; }
  const Cost& cost() const { return work; }
  // After a gap always scatter the full opening, even on a producer hit.
  bool seed() const { return full; }
  std::span<const uint8_t> changed() const;

 private:
  bool bind(const scene::FrameDescription&,bool external,unsigned first);
  bool advance(const scene::FrameDescription&,unsigned first);
  bool tail=false;
  void stage(const scene::FrameDescription&,retained::View);
  Probe probe;
  std::optional<retained::View> last_pose;
  std::vector<retained::View::Block> directory;
  std::vector<render::tier0::Paint> staged; // overflow beyond recycled Producer slots
  std::vector<Masks> lanes;
  Cost work;
  bool full=true;
};
}  // namespace palladion::pq::opening
