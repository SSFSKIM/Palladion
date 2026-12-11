// The steps of evaluation that vary over a span (variance.cpp).
#pragma once
#include <cstdint>
#include <utility>
#include <vector>

#include "scene_impl.h"

namespace fv {

using namespace palladion::eval;
namespace S = palladion::schema;
using Impl = palladion::eval::SceneEvaluator::Impl;

struct Variance {
  explicit Variance(const Impl& e);
  struct Track {
    std::vector<std::int64_t> bounds;
    std::vector<std::pair<std::int64_t, std::int64_t>> moving;
  };
  std::vector<Track> tracks;
  /// Positions in Impl::order of the steps that may vary at some time (ascending).
  std::vector<std::uint32_t> maybe;
  /// The steps whose values differ between t0 and t1 (t0 < t1), of `maybe` (ascending).
  std::vector<std::uint32_t> between(std::int64_t t0, std::int64_t t1) const;

 private:
  const Impl& e_;
};

}  // namespace fv
