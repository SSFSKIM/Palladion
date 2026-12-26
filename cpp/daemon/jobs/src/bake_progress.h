// The simulations of a scene, as a job's reply has them.
#pragma once
#include <span>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"

namespace palladion::daemon::jobs::detail {

inline flatbuffers::Offset<flatbuffers::Vector<flatbuffers::Offset<wire::BakeProgress>>> progress_of(flatbuffers::FlatBufferBuilder& fbb, std::span<const BakeState> bakes) {
  std::vector<flatbuffers::Offset<wire::BakeProgress>> v;
  for (const BakeState& b : bakes) v.push_back(wire::CreateBakeProgressDirect(fbb, b.node, b.called.c_str(), b.done, b.of, b.begin, b.step, b.before, b.own_time));
  return fbb.CreateVector(v);
}

}  // namespace palladion::daemon::jobs::detail
