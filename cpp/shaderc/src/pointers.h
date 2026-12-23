// What a pointer of a module may point to, as the scan finds it (spirv.cpp).
#pragma once
#include <cstdint>
#include <set>
#include <vector>

#include "palladion/shaderc/spirv.h"

namespace palladion::shaderc {

struct Pointer {
  std::uint32_t variable = 0;
  std::uint32_t leaf = 0;
  auto operator<=>(const Pointer&) const = default;
};
/// By id, the first leaves it may point to; none for what is no pointer, or where the module does what scan() refuses.
std::vector<std::set<Pointer>> pointers(const Module& module, const Given& given);

}  // namespace palladion::shaderc
