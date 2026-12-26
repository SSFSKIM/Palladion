#pragma once
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {
// Generated before the form is placed. Only the field and its pixel map travel to the pixel readers.
void wide_field(const scene::FormUse& f, const scene::Affine2d& back, const std::array<double,4>& box,
                const CpuResources& resources, SoftStore& store, std::vector<uint32_t>& words);
}  // namespace palladion::render::coverage2d
