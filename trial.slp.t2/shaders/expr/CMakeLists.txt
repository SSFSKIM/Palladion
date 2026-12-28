# shaders/expr/ — owner K8 (C1 FD2, FD11): the expression pre-pass's hand-written
# shaders, the tape interpreter and the fix-up pass. Their ParameterBlock is the
# pre-pass ABI (cpp/render/expr/include/palladion/render/expr/abi.h), whose layout
# the emitted kernels share.
pld_shader_library(pld_shaders_expr NAMESPACE palladion::render::expr::shaders SOURCES expr_interp.slang expr_seam.slang)
