// A narration for a hand-built scene, its words timed as a lock entry times them.
#pragma once
#include <array>
#include <memory>
#include <utility>

#include "scene_build.h"

namespace palladion::daemon::lint::test {

namespace et = palladion::eval::test;
namespace S = palladion::schema;

/// 3 s of audio from `leaf`'s start: "Half, then a quarter.", "Half" from 0.5 s and "quarter" from 2 s
/// to 2.5 s.
inline void narrate(et::Package& p, std::uint32_t leaf, bool measured) {
  constexpr std::int64_t s = palladion::eval::kFlicksPerSecond;
  auto blob = std::make_unique<S::BlobT>();
  const std::array<std::uint8_t, 32> digest{0x11};
  blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(digest));
  blob->size = 10;
  blob->role = "narration";
  p.pkg->blobs.push_back(std::move(blob));
  auto clip = std::make_unique<S::NarrationClipT>();
  clip->interval = leaf;
  clip->duration = 3 * s;
  clip->text = "Half, then a quarter.";
  clip->words = {{0, 4, s / 2, s}, {6, 10, s, s * 5 / 4}, {11, 12, s * 3 / 2, s * 7 / 4}, {13, 20, 2 * s, s * 5 / 2}};
  clip->cue_grade = measured;
  p.pkg->composition->narrations.push_back(std::move(clip));
}

}  // namespace palladion::daemon::lint::test
