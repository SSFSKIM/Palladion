# shaders/graph/ — owner N3 (C12; the plan docs/doperpowers/plans/2026-12-11-p1-c12-n3-frame-graph.md, request 6):
#   palladion/graph/forms.slang    the forms' rounding functions, shared by every fused kernel (N4's, N5's)
#   palladion/graph/package.slang  NX6's package-kernel signatures per extension point
#   palladion/graph/rounding.slang the rounding round an author's shader (cpp/shaderc, whose own it is)
# and N3's test kernels (graph-check, cpp/graph/check/). Built through tools/shaders' pld_gpu_shader_library; the
# helper modules (testops.slang, pkgtypes.slang, encodeover.slang and the two above) are imported, not listed.
#
# A kernel here imports palladion.graph.<name> relative to this directory: shaders/graph is not on the tool's include
# path, so a fused kernel elsewhere cannot import forms.slang yet (a request to N2 for an include option).

# Every kernel with contraction pinned off (the noContract mark the registry asks of fused forms and the members they
# replace).
pld_gpu_shader_library(pld_graph_shaders NAMESPACE palladion::graph::shaders NO_CONTRACT INCLUDES ../package ../common
  SOURCES ops.slang fused.slang kinds.slang pkg_texel.slang pkg_texel_h16.slang pkg_effect.slang pkg_grain.slang
          pkg_filter.slang effect_encode.slang grain_encode.slang cost.slang unorm8_check.slang shutter.slang
          run_ops.slang)

# graph-check's recycle, defined, table, absent and holds arms (cpp/graph/check/kinds.cpp's register_recycle and
# register_lifetime): a library of their own, outside the warmed class graph-cost salts, like the extensions they are registered beside.
pld_gpu_shader_library(pld_graph_recycle_shaders NAMESPACE palladion::graph::rshaders NO_CONTRACT
  SOURCES recycle.slang defined.slang table.slang absent.slang holds.slang)
# The same of its other-frames arm (cpp/graph/check/reuse_kinds.cpp's register_reuse).
pld_gpu_shader_library(pld_graph_reuse_shaders NAMESPACE palladion::graph::reuse_shaders NO_CONTRACT SOURCES reuse.slang)

# The unpinned build of the same fused kernels, test-only and in no graph: graph-cost's pin pair (what the pin costs) and
# the build-time reading's own control (pld_graph_pin_test: the reading sees the marks missing and Metal contracting).
# The fusion arm's control is not this build: it is the pinned fused form on an operand one ulp off (cpp/graph/check/
# exact.h), which differs by construction where a driver's contraction would differ only by its choice.
pld_gpu_shader_library(pld_graph_control_shaders NAMESPACE palladion::graph::control SOURCES fused.slang)

# The recorded hardware-rounding cases (graph-check's HardwareRoundingRecorded, graph-cost's pair): the fused kernels and
# a pointwise pair with the targets' own pack and unpack in place of the forms' rounding, pinned like the rest. A
# library of their own, outside the required set: the required cases keep roundUnorm8 and roundHalf.
pld_gpu_shader_library(pld_graph_hw_shaders NAMESPACE palladion::graph::hw NO_CONTRACT INCLUDES ../package ../common
  SOURCES fused_hw8.slang fused_hw16.slang cost_hw.slang)

# The evidence probes (graph-check's PinEvidenceRecorded, recorded and failing nothing), in no graph and no required
# set: probe.slang, the one N3 module that calls fma, built pinned (whether a*b+c is the twice-rounded word, and what
# the explicit fma gives) and unpinned (whether the driver contracts the unmarked a*b+c); store_probe.slang, the
# direction of the device's stores to binary16 and 8-bit textures and whether it keeps the cast pair.
pld_gpu_shader_library(pld_graph_probe_shaders NAMESPACE palladion::graph::probe NO_CONTRACT
  SOURCES probe.slang store_probe.slang)
pld_gpu_shader_library(pld_graph_probe_free_shaders NAMESPACE palladion::graph::probe_free SOURCES probe.slang)

# graph-cost's salted copy of the warmed class (the twelve modules graph-check's registry declares pipelines from), in
# no graph and in nothing graph-check runs: cost_salt.py copies this directory into the build and rewrites the copy's
# compute entries to pass their thread position through costSalted, whose sentinel the cost case replaces at load
# with each arm's salt (cpp/graph/check/salt.h), so every arm compiles code no cache has held. The shipped modules
# above are built from the unchanged sources.
set(_pld_graph_salted kinds ops fused fused_hw8 fused_hw16 pkg_texel pkg_texel_h16 pkg_effect pkg_grain pkg_filter
    effect_encode grain_encode)
set(_pld_graph_salt_dir "${CMAKE_CURRENT_BINARY_DIR}/cost_salt")
file(GLOB_RECURSE _pld_graph_slang CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.slang")
set(_pld_graph_salt_outputs "${_pld_graph_salt_dir}/cost_salt.slang")
foreach(f IN LISTS _pld_graph_slang)
  file(RELATIVE_PATH rel "${CMAKE_CURRENT_SOURCE_DIR}" "${f}")
  list(APPEND _pld_graph_salt_outputs "${_pld_graph_salt_dir}/${rel}")
endforeach()
add_custom_command(OUTPUT ${_pld_graph_salt_outputs}
  COMMAND "${PLD_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/cost_salt.py" --src "${CMAKE_CURRENT_SOURCE_DIR}"
          --out "${_pld_graph_salt_dir}" ${_pld_graph_salted}
  DEPENDS ${_pld_graph_slang} "${CMAKE_CURRENT_SOURCE_DIR}/cost_salt.py"
  COMMENT "cost_salt.py: graph-cost's salted copy of the warmed class"
  VERBATIM)
list(TRANSFORM _pld_graph_salted PREPEND "${_pld_graph_salt_dir}/" OUTPUT_VARIABLE _pld_graph_salted_sources)
list(TRANSFORM _pld_graph_salted_sources APPEND ".slang")
pld_gpu_shader_library(pld_graph_cost_salt_shaders NAMESPACE palladion::graph::cost_salt NO_CONTRACT INCLUDES ../package ../common
  SOURCES ${_pld_graph_salted_sources})

# Shared calibration support; no dependency on graph-check's registry or a particular lane's shaders.
pld_gpu_shader_library(pld_graph_awake_shaders NAMESPACE palladion::graph::awake_shaders SOURCES keep_awake.slang)
