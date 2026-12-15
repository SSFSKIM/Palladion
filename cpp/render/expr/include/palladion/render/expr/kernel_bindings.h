// The RHI-facing half of the compiled expression kernels (emit.h): the bindings of
// their one entry point, as the RHI declares a shader's resource uses. The only header
// of cpp/render/expr's CPU half that includes cpp/rhi, so the lowering, the tape and
// the emitters (pld_render_expr_core) link no RHI.
#pragma once
#include <span>

#include "palladion/rhi/rhi.h"

namespace palladion::render::expr {

/// The bindings every kernel's entry point uses (ShaderEntryPoint::bindings), from the
/// same table the emitters declare them from.
std::span<const rhi::ShaderBindingUse> kernel_bindings();

}  // namespace palladion::render::expr
