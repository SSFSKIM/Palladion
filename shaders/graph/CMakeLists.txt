# shaders/graph/ — owner N3 (C12; the plan docs/doperpowers/plans/2026-12-11-p1-c12-n3-frame-graph.md, request 6):
#   palladion/graph/forms.slang    the forms' rounding functions, shared by every fused kernel (N4's, N5's)
#   palladion/graph/package.slang  NX6's package-kernel signatures per extension point
# and N3's test kernels (graph-check, cpp/graph/check/). Built through tools/shaders' pld_gpu_shader_library; the
# helper modules (testops.slang, pkgtypes.slang and the two above) are imported, not listed.
#
# A kernel here imports palladion.graph.<name> relative to this directory: shaders/graph is not on the tool's include
# path, so a fused kernel elsewhere cannot import forms.slang yet (a request to N2 for an include option).

# Every kernel with contraction pinned off (the noContract mark the registry asks of fused forms and the members they
# replace).
pld_gpu_shader_library(pld_graph_shaders NAMESPACE palladion::graph::shaders NO_CONTRACT
  SOURCES ops.slang fused.slang kinds.slang pkg_texel.slang pkg_effect.slang pkg_filter.slang effect_encode.slang
          cost.slang)

# The fusion control: the same fused kernels built WITHOUT the pin, test-only (the kinds g.ctl.F1 to F4, which the
# registry takes as plain implementations and never as a fused form). It must differ from the unfused chain on at least
# one input on each GPU. Safe on a GPU: an unmutated device, derived synchronisation, straight-line kernels with no loop
# and no index taken from data (fused.slang).
pld_gpu_shader_library(pld_graph_control_shaders NAMESPACE palladion::graph::control SOURCES fused.slang)

# The recorded hardware-rounding cases (graph-check's HardwareRoundingRecorded, graph-cost's pair): the fused kernels and
# a pointwise pair with the targets' own pack and unpack in place of the forms' rounding, pinned like the rest. A
# library of their own, outside the required set: the required cases keep roundUnorm8 and roundHalf.
pld_gpu_shader_library(pld_graph_hw_shaders NAMESPACE palladion::graph::hw NO_CONTRACT
  SOURCES fused_hw8.slang fused_hw16.slang cost_hw.slang)
