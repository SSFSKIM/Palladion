// C12 N5, X1. The scalar definition. DisplayList is the oracle's test
// input only; the production executors read the frame description.
//
// One display-linear shutter contribution starts with one encoded Y5:
//  * Work in paint order. A draw of alpha zero keeps its index, and its
//    path is never read, so a missing one is no error; empty paths are
//    skipped. A point's place in px is its draw's last map (last_map.h),
//    binary32. Flush denormal input positions and maps to signed zero; for choosing
//    the flattening direction only compare magnitudes below 2^-100 as zero.
//    Flatten in device space, clip distant segments by midpoint subdivision
//    and snap endpoints to 2^-10 px (nearest even). No contraction.
//  * Bin at 16x16. The corner winding is a row prefix; reproduce winding
//    in a tile from it, the directed segments and the left-edge correction.
//    A crossing uses [top,bottom), strictly left of the test point. Cut
//    below the last opaque solid tile, never below an edged entry.
//  * Two post-cut entries whose edges meet the closed pixel make it
//    complex. One touched draw is analytic only for one monotone (x OR y)
//    open chain of <=8 pieces without foldback. Apply the fill rule to
//    the winding integral (2^-16 per pixel, each edge rounded alone).
//    Otherwise use all 64 snapped points, even for a single draw. The
//    four point tests are independent of the analytic area.
//  * Premultiplied sRGB source-over, channels in units of 2^-24, half
//    up. A simple mask contributes its population/64. A complex pixel
//    retains six disjoint fragments, with the first free slot on split;
//    on overflow mix by population with the nearest fragment for opaque
//    paint (lowest slot on ties), or within the split slot for translucent
//    paint. Take the population mean before the Y5 half round. Point
//    alphas = 1 - ordered product of (1 - paint alpha) at each point.
//    The last draw covering any of the four supplies the current entity,
//    even if zero: a line thinner than a pixel does not cover each. Never
//    recover these point results from area colour.
//  * A gradient has one colour a pixel, and a blend its own sum (paint.h).
//    A step that lies on a base starts from it, with point alphas of one.
//  * Groups, clips and masks: groups.h.
// See record.h for X2. Background, shutter fold and output encoding
// follow this boundary, even when a kernel elides the physical store.
#pragma once
#include "palladion/render/coverage2d/groups.h"
#include "palladion/render/coverage2d/last_map.h"
#include "palladion/render/coverage2d/record.h"
#include "palladion/render/tier0/display_list.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::coverage2d {
namespace t0 = palladion::render::tier0;

struct Output : Overlay {
  int width = 0, height = 0;
  std::vector<Index> index;
  std::vector<uint32_t> words;
  std::vector<Masks> masks;
  Coverage view() const & { return {width, height, index, words}; }
  Coverage view() const && = delete;
};

// Pre-cut, paint order. The sorted multiset preserves both direction and
// multiplicity; an empty one is a solid. For checking the front passes
// independently of the fine kernel.
struct OracleEntry {
  uint32_t draw;
  int32_t corner;
  bool even_odd, opaque;
  std::vector<std::array<int32_t, 4>> segments;
  bool operator==(const OracleEntry&) const = default;
};
using OracleBins = std::vector<std::vector<OracleEntry>>;

// Off: every isolated group stays a level, for checking that folding changes no
// picture. Not a picture's own option.
enum class Folding { On, Off };

class Model {
 public:
  explicit Model(t0::ThreadPool& pool) : pool_(pool) {}
  // Demand: empty or a byte per tile, nonzero requests its complete sidecar.
  // Maps: empty (each draw's transform as it is) or one per draw, which
  // then takes the transform's place. Paints: a display list knows solid
  // colours alone; where given, these are the draws' paints, and the list's
  // alpha says only which draws are there.
  void render(const t0::DisplayList&, Output&, std::span<const uint8_t> demand = {}, float tolerance = kCurveTolerance,
              std::span<const LastMap> maps = {}, const Paints* paints = nullptr, Folding folding = Folding::On);

  OracleBins bins(const t0::DisplayList&, std::span<const LastMap> maps = {}, float tolerance = kCurveTolerance);

 private:
  void run(const t0::DisplayList&, Output&, std::span<const uint8_t>, float, std::span<const LastMap>, const Paints*, Folding,
           OracleBins*);
  t0::ThreadPool& pool_;
};

}  // namespace palladion::render::coverage2d
