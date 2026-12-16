#pragma once
namespace palladion::render::view3d {
enum class Placement { Centre, Lane, Raw, Post, SolvedLane, Adaptive, Separate, Sparse };
// The trial builds, submits and drains one graph before selecting the next.
inline Placement placement = Placement::Centre;
inline bool lane_replay() { return placement == Placement::Lane || placement == Placement::SolvedLane; }
}
