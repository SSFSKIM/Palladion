// Rebuilds the production FrameSnapshot of a frame from the program's resident tables and
// the frame's records alone (records hold resident path hashes, values, and generated
// geometry from the shared store), so that byte equality with SceneEvaluator::snapshot
// proves the frame description complete and its values production's.
#include "program.h"

namespace fv {

std::vector<std::uint8_t> reconstruct(const Program&, const FrameBody& f) {
  S::FrameSnapshotT s;
  s.view = std::make_unique<S::ViewSectionT>(*f.s3d->view);
  s.tier1 = std::make_unique<S::Tier1SectionT>(*f.s3d->tier1);
  s.overlay = std::make_unique<S::OverlaySectionT>();
  for (std::size_t k = 0; k < f.overlay_steps; ++k) {
    auto step = std::make_unique<S::OverlayStepT>();
    for (const DrawRec* r : f.steps[k]) step->draws.push_back(to_draw2d(*r));
    s.overlay->steps.push_back(std::move(step));
  }
  flatbuffers::FlatBufferBuilder fbb(4096);
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &s));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

}  // namespace fv
