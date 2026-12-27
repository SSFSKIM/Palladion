// Which of a scene's lines are strands (Lines::strand): who draws the one draws none of the other.
#pragma once
#include <algorithm>

#include "palladion/scene/description.h"

namespace palladion::scene {

inline bool has_threads(const Scene3& s) { return std::ranges::any_of(s.lines, [](const Lines& l) { return l.strand == 0; }); }
inline bool has_strands(const Scene3& s) { return std::ranges::any_of(s.lines, [](const Lines& l) { return l.strand != 0; }); }

}  // namespace palladion::scene
