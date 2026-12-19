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

# Compare a certified subset of the stock stroker against the independent
# linked implementation. Avoid multiple definitions of the closure policy.
set(sc "${CMAKE_SOURCE_DIR}/cpp/curve/src/stroke.cpp")
set(ov "${t0}/overlay.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sc}" "${ov}")
file(SHA256 "${sc}" sd)
file(SHA256 "${ov}" od)
if(NOT sd STREQUAL "2038384e1d07bff051a0fe056120538e471a5c3f51fbb6192ada8290c78aae8e" OR
   NOT od STREQUAL "60fe232773bcd6bcc51b88d333c1be3b9285254f5e4b4ebb8bdc385c6e33995d")
  message(FATAL_ERROR "Recheck single-step stroker comparison")
endif()
file(READ "${sc}" stroke)
string(FIND "${stroke}" "bool manim_points_equal_2d(" stop)
string(FIND "${stroke}" "Path stroke_draw(" next)
string(SUBSTRING "${stroke}" 0 ${stop} internals)
string(SUBSTRING "${stroke}" ${next} -1 public)
string(REPLACE "namespace palladion::curve {" "namespace palladion::curve::single {" internals "${internals}")
string(REPLACE "if (n > 2) {" "if (n > 2 && !skip(cp,n)) {" internals "${internals}")
string(REPLACE "stroke(" "reduced(" public "${public}")
string(REPLACE "Path stroke_draw(" "Path candidate(" public "${public}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-piece.inc" CONTENT "@internals@\n@public@" @ONLY)
file(READ "${ov}" overlay)
string(REPLACE "curve::stroke_draw(" "curve::single::checked(" overlay "${overlay}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-overlay.inc" CONTENT "@overlay@" @ONLY)
add_executable(pq-piece EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/novel.cpp")
target_compile_definitions(pq-piece PRIVATE PQ_PIECE=1)
target_include_directories(pq-piece PRIVATE "${CMAKE_BINARY_DIR}")
target_compile_options(pq-piece PRIVATE -Wall -Wextra)
target_link_libraries(pq-piece PRIVATE pq-worker)
set_target_properties(pq-piece PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Separate cut: keep the full stock curve solver, change only the
# Outline destination, including the single retract-and-replace call.
string(REPLACE "if (n > 2 && !skip(cp,n)) {" "if (n > 2) {" base "${internals}")
string(FIND "${base}" "  void emit(V2 q)" start)
string(FIND "${base}" "  V2 offset(" end)
string(SUBSTRING "${base}" 0 ${start} prefix)
string(SUBSTRING "${base}" ${end} -1 suffix)
set(drain "${prefix}#include \"emit.inc\"\n${suffix}\n${public}")
string(REPLACE "std::vector<V2> pts_;" "" drain "${drain}")
string(REPLACE "pts_.pop_back();\n        return emit(" "return replace(" drain "${drain}")
string(REPLACE "Path& out" "Result& out" drain "${drain}")
string(REPLACE "void subpath(const Poly& poly, Result& out) {" "void subpath(const Poly& poly, Result& out) { output_=&out;" drain "${drain}")
string(REPLACE "Path candidate(" "Result candidate(" drain "${drain}")
string(REPLACE "Path reduced(" "Result reduced(" drain "${drain}")
string(REPLACE "Path out;" "Result out;" drain "${drain}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-drain.inc" CONTENT "@drain@" @ONLY)
add_executable(pq-drain EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/novel.cpp")
target_compile_definitions(pq-drain PRIVATE PQ_DRAIN=1)
target_include_directories(pq-drain PRIVATE "${CMAKE_BINARY_DIR}")
target_compile_options(pq-drain PRIVATE -Wall -Wextra)
target_link_libraries(pq-drain PRIVATE pq-worker)
set_target_properties(pq-drain PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
include("${CMAKE_CURRENT_LIST_DIR}/address.cmake")

# Same row engine as pq-local-rows, but preserve stock whole-buffer assembly.
part(packet_assembly src "    // assemble" "    double t3 = now_ms();")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-packet-assembly.inc" CONTENT "@packet_assembly@" @ONLY)
add_executable(pq-packets EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/packets.cpp")
target_include_directories(pq-packets PRIVATE "${CMAKE_BINARY_DIR}" "${t0}")
target_compile_options(pq-packets PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
target_link_libraries(pq-packets PRIVATE pld_render_tier0_overlay pld_scene pld_perf_pdl)
set_target_properties(pq-packets PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Private stock pass-one control and injected complexity field.
part(hidden src "namespace {" "StripBuilder::StripBuilder(")
string(REPLACE "struct StripBuilder::Impl {" "struct Shadow {
  unsigned erased=0;
  const Field* hidden=nullptr;
  mutable N prefix_pieces=0, prefix_tiles=0, prefix_rows=0; // serial test pool
" hidden "${hidden}")
string(REPLACE "explicit Impl(" "explicit Shadow(" hidden "${hidden}")
string(REPLACE "    }\n    // pass 2: sweep and emit, in paint order" [=[
      if (unsigned(i)<erased) {
        ++prefix_rows;
        prefix_pieces+=s.pieces.size()-size_t(b);
        prefix_tiles+=s.tiles.size();
      }
    }
    if (hidden)
      for (int j=0;j<nt4;++j) {
        auto& v=s.counts[size_t(j)];
        v=uint8_t(std::min(255u,unsigned(v)+(*hidden)[R*nt4+j]));
      }
    // pass 2: sweep and emit, in paint order]=] hidden "${hidden}")
string(REPLACE "      const Item& it = items[size_t(list[k])];"
  "      if (unsigned(list[k])<erased) continue;\n      const Item& it = items[size_t(list[k])];" hidden "${hidden}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-hidden.inc" CONTENT "@hidden@" @ONLY)
add_executable(pq-hidden EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/hidden.cpp")
target_compile_options(pq-hidden PRIVATE -Wall -Wextra -ffp-contract=off)
target_include_directories(pq-hidden PRIVATE "${CMAKE_BINARY_DIR}" "${t0}")
target_link_libraries(pq-hidden PRIVATE pld_render_tier0)
set_target_properties(pq-hidden PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_executable(pq-pan EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/pan.cpp")
target_compile_options(pq-pan PRIVATE -Wall -Wextra -ffp-contract=off)
target_link_libraries(pq-pan PRIVATE pq-local-rows)
set_target_properties(pq-pan PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
