// The words that a surface's shader and a Matter are pushed where one place alone is asked for, and one of several passes, before their
// numbers (wrapper.h).
#pragma once
#include <cstdint>

namespace palladion::shaderc {

/// Where parts begin among a point's words; then a word with a 1 where the kernel is to store what the shader reads, and one that is
/// always 1, which only code that can give an opacity looks at; and one more, for code that gives light of its own.
enum PointWord : std::uint32_t { kPointFront = 33, kPointUv = 34, kPointUv2 = 40, kPointColor = 46, kPointValue = 58, kPointTangent = 61, kPointBase = 65, kPointFrame = 68, kPointCut = 69, kPointInsideGiven = 70, kPointAsks = 71, kPointOne = 72, kPointLit = 73, kPointWords = 74 };

/// What a Matter is told: a place, how wide what is asked for is, the time, the depth; then what holds for the whole body where the type
/// doesn't say it, its way, its light and its colour; one word that is always 1, which only code that can say a way looks at; and one with
/// a 1 where the kernel is to store what the type says there (asked.h) and not what is held against it; and one that is always 1, which only code
/// that can say a light looks at.
enum InsideWord : std::uint32_t { kInPlace = 0, kInWidth = 3, kInSeconds, kInDepth, kInWay, kInLight = 9, kInColor = 12, kInOne = 15, kInAsks, kInLit, kInsideWords = 18 };  // even: a handle may follow

/// What a shader of several passes is told in each: its region, then two extents to a word.
enum RepeatWord : std::uint32_t { kOwnExtent = 4, kResultExtent, kRepeatSeed, kBeforeExtent, kPassIndex, kPassCount, kRepeatWords };

}  // namespace palladion::shaderc
