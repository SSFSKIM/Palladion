// The bits of what a draw's entries begin with (ImageHead of abi.h and corner_values.slang), for both languages: stated
// here alone, since a bit that moves in one of them alone draws a wrong picture without a word.
#pragma once
#ifdef __cplusplus
#include <cstdint>
#define PLD_SHARED inline constexpr std::uint32_t
namespace palladion::render::view3d::abi {
#else
#define PLD_SHARED static const uint
#endif
PLD_SHARED kHeadLines = 1u;         // SurfaceLines come after the images
PLD_SHARED kHeadSky = 2u;           // its image is a sky's (scene::shows_sky), read by the direction from the middle of what shows it
PLD_SHARED kHeadCuts = 2u;          // from this bit on, in three, how many cutters take part of the draw away: their shapes and as many places come last
PLD_SHARED kHeadScale = 32u;        // a scale gives its colour
PLD_SHARED kHeadSheet = 128u;       // a SurfaceSheet comes after the layers
PLD_SHARED kHeadMarks = 64u;        // and last a MarkList, then for each mark a CutterPlace, a MarkLook, a MarkShape and its image, and a MarkTree of many
PLD_SHARED kHeadStride = 8u;        // from this bit on how many words the numbers are apart
PLD_SHARED kHeadLater = 16u;        // from this one on, 1 for the first kind of image after Cut, those of its images whose kind a look's flags have no room for
PLD_SHARED kHeadLayers = 1u << 31;  // SurfaceLayers come after the lines
#undef PLD_SHARED
#ifdef __cplusplus
}  // namespace palladion::render::view3d::abi
#endif
