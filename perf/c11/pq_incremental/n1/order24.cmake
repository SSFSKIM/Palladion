# Include after progress.cmake inside the Linux slice. Generate only for
# the requested arm; even the cubic derivative gets private outputs so independent
# targets can be built concurrently without competing custom commands.
if(NOT CMAKE_SCRIPT_MODE_FILE)
  function(pq_order24 arm)
    set(target "pq-${arm}")
    set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    set(out "${CMAKE_BINARY_DIR}/${target}-src")
    set(tier "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
    set(shot "${CMAKE_SOURCE_DIR}/perf/pq_shot")
    set(generator "${src}/order24.cmake")
    add_custom_command(
      OUTPUT "${out}/order24.cpp" "${out}/order24-sweep.inc"
             "${out}/stroke-body.inc" "${out}/stroke-types.inc" "${out}/stroke-decode.inc"
      BYPRODUCTS "${out}/progress-decode.inc"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${out}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_BINARY_DIR}/progress-decode.inc" "${out}/progress-decode.inc"
      COMMAND "${CMAKE_COMMAND}" -E chdir "${out}" "${CMAKE_COMMAND}" "-Droot=${CMAKE_SOURCE_DIR}"
              "-Darm=${arm}" -P "${generator}"
      DEPENDS "${generator}" "${src}/progress.cpp" "${tier}/strips.cpp"
              "${CMAKE_BINARY_DIR}/progress-decode.inc" "${shot}/stroke_replay.cmake"
              "${CMAKE_SOURCE_DIR}/cpp/curve/src/stroke.cpp"
      VERBATIM)
    add_executable(${target} EXCLUDE_FROM_ALL "${out}/order24.cpp" $<TARGET_OBJECTS:pq-holdout-slice>)
    target_include_directories(${target} PRIVATE "${out}" "${src}" "${CMAKE_SOURCE_DIR}"
      "${CMAKE_BINARY_DIR}" "${tier}" "${shot}")
    target_compile_options(${target} PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
    target_compile_definitions(${target} PRIVATE PQ_DIRECT24=1 PQ_STROKE_REPLAY=1)
    if(arm STREQUAL "order24-compact")
      target_compile_definitions(${target} PRIVATE PQ_ORDER_COMPACT=1)
    endif()
    target_link_libraries(${target} PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve pld_render_tier0)
    set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  endfunction()
  pq_order24(order24)
  pq_order24(order24-compact)
  return()
endif()

cmake_minimum_required(VERSION 3.20)
set(source "${root}/cpp/render/tier0/src/strips.cpp")
set(driver "${CMAKE_CURRENT_LIST_DIR}/progress.cpp")
file(SHA256 "${source}" sha)
file(SHA256 "${driver}" base)
if(NOT sha STREQUAL "96f91d62aaef09d822225f6aaa4cc7501b826b44427d6023db89ad5df8cdf878" OR
   NOT base STREQUAL "4b77730a18e1444f0ed8bb8595f0a969beda42925efed298416470af68baa5d1")
  message(FATAL_ERROR "Review order24 item, topology and direct24 driver seams")
endif()
include("${root}/perf/pq_shot/stroke_replay.cmake")

# Pinned textual cuts: keep all arithmetic in the stock source, including
# make_pieces, winding, analytic classification and final concatenation.
function(change name before after)
  string(FIND "${${name}}" "${before}" pos)
  if(pos LESS 0)
    message(FATAL_ERROR "Missing order24 seam: ${before}")
  endif()
  string(REPLACE "${before}" "${after}" result "${${name}}")
  set(${name} "${result}" PARENT_SCOPE)
endfunction()
function(slice name start stop)
  string(FIND "${sweep}" "${start}" begin)
  string(FIND "${sweep}" "${stop}" end)
  if(begin LESS 0 OR end LESS_EQUAL begin)
    message(FATAL_ERROR "Missing order24 range: ${start} to ${stop}")
  endif()
  math(EXPR length "${end}-${begin}")
  string(SUBSTRING "${sweep}" ${begin} ${length} result)
  set(${name} "${result}" PARENT_SCOPE)
endfunction()

file(READ "${source}" sweep)
slice(sweep "namespace {" "StripBuilder::StripBuilder(")
change(sweep "struct StripBuilder::Impl {" "struct OrderEngine {
  mutable pqorder::Bill bill;")
change(sweep "explicit Impl(" "explicit OrderEngine(")
change(sweep "struct Item {" "struct Item {
  pqorder::Plan plan;")
change(sweep "      it.bucket_off.clear();" "      if (it.plan.bucket(it, HA, bill)) return;
      it.bucket_off.clear();")
change(sweep "std::vector<std::pair<int, int>> pt;" "pqorder::View pt;")
change(sweep "  std::vector<int> tiles;" "")
slice(touched "  void touched_tiles(" "  // Whether analytic area")
change(sweep "${touched}" "")
slice(contact "      touched_tiles(b," "    }\n    // pass 2: sweep")
change(sweep "${contact}" "      items[size_t(i)].plan.row(R).bind(s.pieces, b, int(s.pieces.size()), WA, s.counts, bill);
")
slice(sort "    s.deltas.clear();" "    Winding<P> Wm")
change(sweep "${sort}" "    (void)pe;
    s.spans.clear();
    it.plan.row(y0 / 4).emit(s, pb);
")
change(sweep "      emit_spans(s, it.paint);" "      s.pt = {};
      emit_spans(s, it.paint);")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/order24-sweep.inc" CONTENT "@sweep@" @ONLY)

# Do not divert opening, controls or fresh dense audit to this path.
file(READ "${driver}" run)
change(run "#include \"direct24_replay.h\"" "#include \"direct24_replay.h\"
#include \"order24.h\"")
change(run "target=\"stroke24\"" "target=\"${arm}\"")
change(run "    t::StripBuilder builder{pool};" "    t::StripBuilder builder{pool};
    std::optional<t::ordertrial::Run> order;")
change(run "    Stream stream(src.scene.bg);" "    Stream stream(src.scene.bg);
    src.order.emplace(src.pool);")
change(run "            builder.build(list,{},fb);" "            if(stream) order.value().build(list,fb,builder,stockPage);
            else builder.build(list,{},fb);")
change(run "    stream.replay.report(frame,\"direct24\");" "    src.order->report(frame,stream.builds);
    src.order.reset();
    stream.replay.report(frame,\"direct24\");")
change(run "    pq::holdout::openingControls();" "    t::ordertrial::controls();
    pq::holdout::openingControls();")
change(run "pairBytes+lightBudget+128*MiB" "pairBytes+lightBudget+(128+192+32)*MiB")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/order24.cpp" CONTENT "@run@" @ONLY)
