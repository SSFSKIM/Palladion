// The FlatBuffers verifier's limits for the IR's own large buffers, a ScenePackage and a
// FrameSnapshot: every verifier of either takes its options from here, so they cannot drift.
#pragma once
#include <flatbuffers/verifier.h>

namespace palladion::ir {

/// FlatBuffers' defaults admit 1,000,000 tables and a depth of 64. A package or a frame at
/// production sizes holds more tables than that (a filled overlay draw is three per shutter
/// step, a stroked one four), so these limits are set where no real buffer reaches them: a
/// table takes at least 4 bytes, and a FlatBuffer is under 2 GiB, so none that shares no table
/// holds 2^30 tables. The verifier counts visits, so a buffer that shares offsets can reach
/// the count in far fewer bytes; the limit then bounds the verifier's work on it.
inline constexpr flatbuffers::uoffset_t kVerifierMaxTables = 1u << 30;
inline constexpr flatbuffers::uoffset_t kVerifierMaxDepth = 128;

inline flatbuffers::Verifier::Options verifier_options() {
  flatbuffers::Verifier::Options options;
  options.max_tables = kVerifierMaxTables;
  options.max_depth = kVerifierMaxDepth;
  return options;
}

}  // namespace palladion::ir
