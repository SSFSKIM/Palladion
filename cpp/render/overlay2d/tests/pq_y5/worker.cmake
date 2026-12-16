# Test-only access to the stock preparation and per-row methods. No patching
# the library, compiler visibility tricks, or second raster implementation.
set(t0 "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${t0}/strips.cpp")
file(SHA256 "${t0}/strips.cpp" digest)
if(NOT digest STREQUAL "96f91d62aaef09d822225f6aaa4cc7501b826b44427d6023db89ad5df8cdf878")
  message(FATAL_ERROR "Private row survey requires the pinned Tier 0 source")
endif()
file(READ "${t0}/strips.cpp" src)
string(FIND "${src}" "namespace {" start)
string(FIND "${src}" "  void build(const DisplayList&" end)
math(EXPR len "${end} - ${start}")
string(SUBSTRING "${src}" ${start} ${len} slice)
string(REPLACE "struct StripBuilder::Impl" "struct LocalRows::Impl" slice "${slice}")
string(REPLACE "double now_ms()" "[[maybe_unused]] double now_ms()" slice "${slice}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-rows.inc" CONTENT "${slice}\n};\n" @ONLY)

add_library(pq-local-rows STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/rows.cpp")
target_include_directories(pq-local-rows PRIVATE "${CMAKE_BINARY_DIR}" "${t0}")
target_compile_options(pq-local-rows PRIVATE -Wall -Wextra -ffp-contract=off)
target_link_libraries(pq-local-rows PUBLIC pld_render_tier0_overlay)

# Private delivery probes can link this interface without either replay driver.
add_library(pq-worker INTERFACE)
target_link_libraries(pq-worker INTERFACE pq-local-rows pld_scene)
target_include_directories(pq-worker INTERFACE "${CMAKE_CURRENT_LIST_DIR}")
target_compile_options(pq-worker INTERFACE -ffp-contract=off)
