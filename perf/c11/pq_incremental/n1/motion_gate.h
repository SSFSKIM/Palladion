// One-shot, validated authored exposure; not a path validator.
// FrameSnapshot storage and resource byte spans may expire after open.
#pragma once
#include "motion_band.h"
#include "palladion/curve/stroke.h"
#include "palladion/render/tier0/overlay.h"

namespace palladion::pq::motion {
// Original local path, actual path-to-pixel transform and device style.
// -2: ineligible, -1: whole draw outside the Hybrid64 viewport,
// else first possible row. Not a per-segment visibility predicate.
int stroke_row(const curve::Path&,const curve::Affine&,const curve::StrokeStyle&);

struct GateCost {
  size_t strokes=0,eligible=0,culled=0,expanded=0,points=0,controls=0;
  size_t side_culled=0; // additional horizontal exclusions after Y test
  size_t retained_bytes=0,temporary_bytes=0,rescheduled=0,fetches=0;
  size_t recipes=0,reads=0,device_points=0;
  // High-water item slots summed over poses. Their backing is
  // included in the rolling producer, not in Gate retention.
  size_t item_slots=0,item_bytes=0,slot_io=0;
};
std::ostream& operator<<(std::ostream&,const GateCost&);

class Gate {
  friend struct GatePass;
  struct Recipe {
    curve::Affine scene;
    curve::StrokeStyle style;
    int row;
  };
  std::vector<Recipe> pens;
  std::array<std::vector<int>,steps> slot; // -2 eager, -1 culled, otherwise index into pens
  render::tier0::OverlayLists lists;
  Frame frame;
  std::vector<uint32_t> opening;
  GateCost work;
  bool used=false,ready=false;
  void decode(const schema::FrameSnapshot&,int,int,const render::tier0::PathResource&,
              float,render::tier0::OverlayLists&);
  bool defer(size_t,size_t,const curve::Path&,const curve::Affine&,const curve::Affine&,
             const curve::StrokeStyle&);
  curve::Path outline(size_t,size_t);
 public:
  bool open(const schema::FrameSnapshot&,const render::tier0::PathResource&);
  BandCost roll(render::tier0::ThreadPool&,const std::function<void(const Band&)>&,
                BandProof=BandProof::Wide);
  const GateCost& cost() const { return work; }
  std::span<const uint32_t> labels() const { return opening; }
  // Draws expose original slot order and labels. Deferred strokes point
  // to local centrelines: not suitable for standalone strip building.
  std::span<const render::tier0::Draw> draws(size_t k) const { return frame.at(k).draws; }
  int first_row(size_t k,size_t i) const;
  bool eligible(size_t k,size_t i) const { return first_row(k,i)!=-2; }
};
} // namespace palladion::pq::motion
