// The keys the daemon gives a source (cpp/daemon/jobs/src/chunks.cpp), for the programs here.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/render/source/package.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::source {

// What each frame shows, as the daemon keys frames.
inline std::vector<ir::Hash> digests(SceneWorkers& workers, std::int64_t first, std::uint32_t count,
                                     const eval::Shutter& shutter) {
  std::vector<ir::Hash> out(count);
  for (std::uint32_t k = 0; k < count; ++k) {
    if (k && workers.scene->holds_between(first + k - 1, first + k, shutter)) {
      out[k] = out[k - 1];
      continue;
    }
    ir::Diagnostics diag;
    const auto shown = workers.describe(first + k, {shutter}, diag);
    if (!shown) throw std::runtime_error("frame " + std::to_string(first + k) + " has no description");
    out[k] = scene::sections_digest(*shown);
  }
  return out;
}

}  // namespace palladion::render::source
