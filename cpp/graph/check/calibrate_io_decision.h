// Private to the artifact reader and its exhaustive decision test. These are parsed facts, not
// permissions. A later matching chain extends overcharge-only coverage to Both before the decision.
#pragma once
#include <tuple>

#include "palladion/graph/check/calibrate_io.h"

namespace palladion::graph::check::verdict {

enum class Version { V1, V2, V3, Count };
enum class Seal { Malformed, Prefix, Sealed, Count };
enum class Sweep { Absent, Pass, Fail, LegacyPending, Count };
enum class Coverage { None, Overcharge, Both, Count };
enum class Chain { Absent, Pass, Fail, Mismatch, Count };
enum class Fit { Publishable, Other, Count };
enum class Digests { Match, SweepMismatch, RowMismatch, Count };
enum class Guard { NoRefusal, Refused, Count };
enum class SweepClear { Missing, Present, Count };
enum class ChainClear { Missing, Present, Count };
using Key = std::tuple<Version, Seal, Sweep, Coverage, Chain, Fit, Digests, Guard, SweepClear, ChainClear>;

struct Reasons {
  std::string syntax, guard, sweep, chain, fit;
};

CalibrationStatus decide(const Key& key, const Reasons& reasons);

}  // namespace palladion::graph::check::verdict
