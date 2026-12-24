#pragma once
#include <memory>

#include "palladion/shaderc/wire/shaderc_generated.h"

namespace palladion::shaderc {

/// Part 3 of the checker, and the reach of part 5: the shader run on numbers. At every moment of the scene it is given, and
/// over what its fields' [Range] allows, at places all over the frame or texture and on colours a frame may hold: it ends,
/// it reads nothing outside its arrays, it returns numbers, an alpha of 0 to 1, and a filter reads no further than it says.
std::unique_ptr<wire::CheckedT> check(const wire::CheckT& request);

}  // namespace palladion::shaderc
