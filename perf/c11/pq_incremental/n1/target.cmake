# A pin can include this directly and still inherit the deferred preset hook.
include_guard(GLOBAL)

# Test-only access. Never compile the private methods into the linked stock oracle.
set(tier "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tier}/strips.cpp" "${tier}/overlay.cpp")
file(SHA256 "${tier}/strips.cpp" raster)
file(SHA256 "${tier}/overlay.cpp" overlay)
if(NOT raster STREQUAL "96f91d62aaef09d822225f6aaa4cc7501b826b44427d6023db89ad5df8cdf878" OR
   NOT overlay STREQUAL "60fe232773bcd6bcc51b88d333c1be3b9285254f5e4b4ebb8bdc385c6e33995d")
  message(FATAL_ERROR "Review coverage, rank relocation and paint construction against the new producer")
endif()

file(READ "${tier}/strips.cpp" strips)
function(resource_part out first after)
  string(FIND "${strips}" "${first}" a)
  string(FIND "${strips}" "${after}" b)
  if(a LESS 0 OR b LESS_EQUAL a)
    message(FATAL_ERROR "Missing producer seam: ${first}")
  endif()
  math(EXPR n "${b}-${a}")
  string(SUBSTRING "${strips}" ${a} ${n} result)
  set(${out} "${result}" PARENT_SCOPE)
endfunction()
resource_part(engine "namespace {" "  void build(const DisplayList&")
string(REPLACE "struct StripBuilder::Impl" "struct RowEngine::Impl" engine "${engine}")
string(REPLACE "double now_ms()" "[[maybe_unused]] double now_ms()" engine "${engine}")
# k is the occurrence index in this strip, not a global paint or unique-shape rank.
string(REPLACE "emit_spans(s, it.paint);" "emit_spans(s, uint32_t(k));" engine "${engine}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/resource-engine.inc" CONTENT "@engine@\n};\n" @ONLY)

resource_part(pack "    // assemble" "    for (size_t i = 0; i < n_items; ++i) st.segments")
string(REPLACE "std::copy(r.cmds.begin(), r.cmds.end(), o.commands.begin() + r.cmd_base);"
               "relocate(r, ranks[size_t(R)], o);" pack "${pack}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/resource-pack.inc" CONTENT "@pack@" @ONLY)

add_executable(pq-resource EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/resource_test.cpp")
target_include_directories(pq-resource PRIVATE "${CMAKE_BINARY_DIR}" "${tier}")
target_link_libraries(pq-resource PRIVATE pld_render_tier0_overlay pld_scene GTest::gtest)
target_compile_options(pq-resource PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
set_target_properties(pq-resource PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# An immutable program and borrowed CPU resolver. The source generated here
# is compiled in exactly one private TU, not in the grid or stock library.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tier}/resolve.cpp")
file(SHA256 "${tier}/resolve.cpp" mirror)
if(NOT mirror STREQUAL "5b4644483f2641dbb663fd6c10450364619aafb4bc6854c9ccd0ebc2e52dc3c0")
  message(FATAL_ERROR "Review the strip view against the new resolve body")
endif()
file(READ "${tier}/resolve.cpp" pixels)
string(REPLACE "namespace palladion::render::tier0" "namespace palladion::pq::retained" pixels "${pixels}")
string(REPLACE "void resolve(const StripBuffer& fb" "void resolve(const View& fb" pixels "${pixels}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-retained-resolve.inc" CONTENT "@pixels@" @ONLY)

add_library(pq-retained STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/retained.cpp")
target_include_directories(pq-retained PUBLIC "${CMAKE_CURRENT_LIST_DIR}" PRIVATE "${CMAKE_BINARY_DIR}")
target_link_libraries(pq-retained PUBLIC pld_render_tier0_overlay pld_scene)
target_compile_options(pq-retained PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
add_executable(pq-retained-test EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/retained_test.cpp")
target_link_libraries(pq-retained-test PRIVATE pq-retained GTest::gtest)
target_compile_options(pq-retained-test PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
set_target_properties(pq-retained-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
