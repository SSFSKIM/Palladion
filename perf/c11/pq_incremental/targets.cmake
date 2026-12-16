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

add_executable(pq-corpus EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/corpus.cpp")
target_compile_options(pq-corpus PRIVATE -Wall -Wextra -ffp-contract=off)
target_link_libraries(pq-corpus PRIVATE pld_eval pq-local-rows)
set_target_properties(pq-corpus PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_executable(pq-description EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/description.cpp")
target_compile_options(pq-description PRIVATE -Wall -Wextra)
target_link_libraries(pq-description PRIVATE pq-worker)
set_target_properties(pq-description PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_executable(pq-novel EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/novel.cpp")
target_compile_options(pq-novel PRIVATE -Wall -Wextra)
target_link_libraries(pq-novel PRIVATE pq-worker)
set_target_properties(pq-novel PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Only this executable supplies expr_path.cpp to the static link. Replace
# the one points evaluation, not scene scheduling, memo keys or narrowing.
set(xp "${CMAKE_SOURCE_DIR}/cpp/eval/src/expr_path.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${xp}")
file(SHA256 "${xp}" xd)
if(NOT xd STREQUAL "fa06da6c9e296e86f9ac7641088ad9067b8c4e815f31bcfe1320c383cec51082")
  message(FATAL_ERROR "Recheck ExprPath hook")
endif()
file(READ "${xp}" adapter)
string(REPLACE "prep.program->evaluate(" "pq::points(prep, " adapter "${adapter}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-expr.inc" CONTENT "@adapter@" @ONLY)
add_executable(pq-driver EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/driver.cpp")
target_compile_options(pq-driver PRIVATE -Wall -Wextra)
target_include_directories(pq-driver PRIVATE "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/cpp/scene/src" "${CMAKE_SOURCE_DIR}/cpp/eval/src")
target_link_libraries(pq-driver PRIVATE pq-worker)
set_target_properties(pq-driver PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
