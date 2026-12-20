// Standalone eight-step N1 control. Opening batches use the private
// resolver; later views borrow one program and independent palettes.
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
  };
  Gather(render::tier0::ThreadPool&,render::tier0::PathResource);

  // A false return requires ordinary production for the entire exposure.
  // Consume synchronously before another build, even one that fails.
  bool build(const scene::FrameDescription&,bool external=false);
  // Only after a refused build. Share the same one-program cache
  // with the ordinary eight-step producer; do not retain two donors.
  Probe& fallback() {
    if (last_pose) throw std::logic_error("accepted exposure");
    return probe;
  }
  std::span<const uint32_t> edits() const { return probe.opening_changes(); }
  const Surface& opening() const;
  retained::View view(unsigned k) const;
  std::span<const Masks> masks() const { return lanes; }
  const Cost& cost() const { return work; }
  // After a gap always scatter the full opening, even on a producer hit.
  bool seed() const { return full; }
  std::span<const uint8_t> changed() const;

 private:
  bool advance(const scene::FrameDescription&);
  Probe probe;
  std::optional<retained::View> last_pose;
  std::vector<render::tier0::Paint> staged; // k1..6; k7 uses Producer's live binding
  std::vector<Masks> lanes;
  Cost work;
  bool full=true;
};
}  // namespace palladion::pq::opening
