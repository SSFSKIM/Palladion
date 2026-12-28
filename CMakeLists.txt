# Palladion — top-level build. Owned by K0 (C1 FD2): children never edit this
# file; each owns the CMakeLists.txt of its own directories below.
cmake_minimum_required(VERSION 3.28)
project(Palladion LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

include(cmake/Palladion.cmake)

# tools/shaders first: the shader toolchain's functions must be defined before
# any shaders/ directory uses them.
set(PALLADION_DIRECTORIES
  tools/shaders                                     # K2
  cpp/names                                         # names on things in space (C3)
  cpp/ir cpp/eval                                   # K1
  cpp/pywire                                        # the SDK's compiled wire writer (edit-preview)
  cpp/pyexpr                                        # its expression nodes (edit-preview)
  cpp/pysolve                                       # its timing solve (edit-preview)
  cpp/scene                                         # N1 (C12)
  cpp/rhi                                           # K2
  cpp/gpu                                           # N2
  cpp/graph                                         # N3 (C12)
  cpp/shaderc                                       # N6 (C12)
  cpp/render/regions                                # N4 motion (C12)
  cpp/curve cpp/render/tier0                        # K5
  cpp/render/tier1 cpp/render/frame                 # K6
  cpp/render/view3d                                 # N4 3D producer (C12)
  cpp/render/rays                                   # C5 the scene for rays
  cpp/render/cells                                  # many small things summed up in cells (C5)
  cpp/render/glow                                   # what gives off light lights the scene (C5)
  cpp/render/shadows                                # C5 shadows
  cpp/render/sky                                    # C5 light from all round
  cpp/render/kept                                   # light from key instants (C12)
  cpp/render/traced                                 # C12 all the light, by paths
  cpp/render/light                                  # C5 lamps
  cpp/render/cuts                                   # C5 solids cut open: the faces that are left
  cpp/render/overlay2d                              # N4 2D nodes (C12)
  cpp/render/coverage2d                             # N5 2D function (C12)
  cpp/render/world2d                                # layers in the world (C4)
  cpp/render/loop                                   # N4 frame loop (C12)
  cpp/render/source                                 # N4 job source (C12)
  cpp/render/expr                                   # K8
  cpp/render/exprnodes                              # N4 expression nodes (C12)
  cpp/render/rows                                   # the values of tables of rows (C5)
  cpp/render/shapes                                 # meshes whose points are data over time (C5)
  cpp/sim                                           # solvers and their runs (P3)
  cpp/render/pictures                               # a package's pictures as textures (C12 N6)
  cpp/render/package                                # a package's shaders as nodes (C12 N6)
  cpp/render/materials                              # the materials its shaders give surfaces
  cpp/render/delegate                               # K9
  cpp/media                                         # K7
  cpp/daemon/core cpp/daemon/ipc                    # K3
  cpp/daemon/jobs cpp/daemon/lint cpp/daemon/cli    # K9
  rust/palladion_typeset                            # K3
  rust/palladion_vector                             # C2
  shaders/common                                    # K2
  shaders/gpu                                       # N2
  shaders/graph                                     # N3 (C12)
  shaders/tier0                                     # K5
  shaders/tier1 shaders/frame                       # K6
  shaders/regions                                   # N4 motion (C12)
  shaders/media                                     # K7
  shaders/view3d                                    # N4 3D producer (C12)
  shaders/rays                                      # C5
  shaders/cells                                     # C5
  shaders/glow                                      # C5
  shaders/shadows                                   # C5 shadows
  shaders/sky                                       # C5 light from all round
  shaders/kept                                      # light from key instants (C12)
  shaders/light                                     # C5 lamps
  shaders/overlay2d                                 # N4 2D nodes (C12)
  shaders/formula                                   # a formula's arithmetic, for kernels and the processor (N1)
  shaders/coverage2d                                # N5 2D function (C12)
  shaders/world2d                                   # layers in the world (C4)
  shaders/loop                                      # N4 frame loop (C12)
  shaders/pictures                                  # what a frame's graph makes, as textures with their copies (C7)
  shaders/expr                                      # K8
  shaders/exprnodes                                 # N4 expression nodes (C12)
  shaders/fields                                    # what the engine does to a field that a shader makes (C5)
  shaders/rows                                      # the values of tables of rows (C5)
  shaders/shapes                                    # meshes whose points are data over time (C5)
  shaders/sim                                       # solvers (P3)
  tests/reference                                   # K4
  tests/deps tests/gpu tests/sanitize              # K0
  tests/fuzz                                        # C9
  perf/tools/pdl                                    # K5
  perf/tools/w3d                                    # K6
  perf/tools/motionblur                             # the motion blur study (C12)
  perf/tools/softeffects                            # C2 study: blurs kept on a coarse grid (on demand)
  perf                                              # K9
)
foreach(dir IN LISTS PALLADION_DIRECTORIES)
  add_subdirectory(${dir})
endforeach()
