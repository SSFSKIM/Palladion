# Standalone private CPU target; include after perf/pq_shot/group.cmake.
include_guard(GLOBAL)
function(pq_motion_producer target)
  set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  target_sources(${target} PRIVATE "${src}/motion.cpp")
  target_include_directories(${target} PRIVATE "${src}" "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src"
    "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/perf/pq_shot")
  target_compile_options(${target} PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(${target} PRIVATE pld_render_tier0)
endfunction()

function(pq_motion_target)
  set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(tier "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tier}/strips.cpp")
  file(SHA256 "${tier}/strips.cpp" sha)
  if(NOT sha STREQUAL "96f91d62aaef09d822225f6aaa4cc7501b826b44427d6023db89ad5df8cdf878")
    message(FATAL_ERROR "Review the pre-cull edge counts and row address seam")
  endif()
  file(READ "${tier}/strips.cpp" source)
  string(FIND "${source}" "namespace {" a)
  string(FIND "${source}" "  void build(const DisplayList&" b)
  math(EXPR size "${b}-${a}")
  string(SUBSTRING "${source}" ${a} ${size} sweep)
  string(REPLACE "double now_ms()" "[[maybe_unused]] double now_ms()" sweep "${sweep}")
  string(REPLACE "struct StripBuilder::Impl {" "struct MotionEngine {
    std::span<uint8_t> contact;
    std::span<uint16_t> owner;
    std::span<const uint8_t> base;" sweep "${sweep}")
  string(REPLACE "explicit Impl(" "explicit MotionEngine(" sweep "${sweep}")
  # Owner is read only when the participation count is exactly one.
  set(bump "if (s.counts[size_t(x)] < 255) ++s.counts[size_t(x)];")
  string(REPLACE "${bump}" "{
    if (!owner.empty()) owner[size_t(R)*s.counts.size()+x]=uint16_t(items[size_t(i)].paint);
    ${bump}
  }" sweep "${sweep}")
  # Save local participation before any winding culls. Condition the
  # dynamic sweep on the static draws, never on their emitted commands.
  string(REPLACE "// pass 2: sweep and emit, in paint order"
    "if (!contact.empty()) {
      for (size_t x=0; x<s.counts.size(); ++x) {
        contact[x]=std::min<uint8_t>(2,s.counts[x]);
        if (!base.empty()) s.counts[x]=uint8_t(std::min(2,int(contact[x])+base[x]));
      }
    }" sweep "${sweep}")
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/motion-sweep.inc" CONTENT "@sweep@\n};\n" @ONLY)
  add_executable(pq-motion-test EXCLUDE_FROM_ALL "${src}/motion_test.cpp")
  pq_motion_producer(pq-motion-test)
  target_link_libraries(pq-motion-test PRIVATE GTest::gtest_main)
  set_target_properties(pq-motion-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  include("${CMAKE_SOURCE_DIR}/perf/pq_shot/motion_fold.cmake")
  if(TARGET pq-illustration-test)
    # In gated mode validate & populate the palette as usual but
    # allocate Item records only for draws entering the live window.
    string(REPLACE "struct MotionEngine {" "struct MotionEngine {
      ::palladion::pq::motion::cut::Collector* cuts=nullptr;
      bool palette_only=false;" live "${sweep}")
    # Preserve the sorted stock piece links before any per-pixel area,
    # winding mask or span decisions, including fully culled slivers.
    set(ordered "std::sort(s.pt.begin(), s.pt.end());")
    string(FIND "${live}" "${ordered}" hook)
    if(hook LESS 0)
      message(FATAL_ERROR "Missing pre-coverage piece order")
    endif()
    string(REPLACE "${ordered}" "${ordered}
    if (cuts) cuts->observe(it,pb,pe,y0,s);" live "${live}")
    string(REPLACE "if (n_items >= items.size()) items.emplace_back();"
      "if (palette_only) { o.paints.push_back(p); ++n_items; continue; }
       if (n_items >= items.size()) items.emplace_back();" live "${live}")
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/motion-live.inc" CONTENT "@live@\n};\n" @ONLY)
    # Rolling band: bucket just-entered items with exactly stock's
    # segment -> row membership, including horizontal boundary pieces.
    string(FIND "${source}" "      it.bucket_off.clear();" start)
    string(FIND "${source}" "    });\n    row_items.resize" finish)
    if(start LESS 0 OR finish LESS_EQUAL start)
      message(FATAL_ERROR "Missing single-item bucket seam")
    endif()
    math(EXPR length "${finish}-${start}")
    string(SUBSTRING "${source}" ${start} ${length} bucket)
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/motion-bucket.inc" CONTENT "@bucket@" @ONLY)
    # Keep stock path decoding, view composition, colour, and the exact
    # fallback. Only the lifetime of eligible stroke outlines changes.
    set(stroker "${CMAKE_SOURCE_DIR}/cpp/curve/src/stroke.cpp")
    set(segments "${CMAKE_SOURCE_DIR}/cpp/curve/src/flatten.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${segments}" "${tier}/coverage.h")
    file(SHA256 "${segments}" segment_sha)
    file(SHA256 "${tier}/coverage.h" winding_sha)
    if(NOT segment_sha STREQUAL "77b631c652579f056c265414d4ba99b8f4989c4c3955daea8a6cfcc4b76501c3"
       OR NOT winding_sha STREQUAL "9573a2859dd9c503f5f878de9256c8704ed77633be5bf94f21153beb14deedee")
      message(FATAL_ERROR "Review outline closure and integer gap winding before X rejection")
    endif()
    set(bridge "${tier}/overlay.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${stroker}" "${bridge}")
    file(SHA256 "${stroker}" stroke_sha)
    file(SHA256 "${bridge}" overlay_sha)
    if(NOT stroke_sha STREQUAL "2038384e1d07bff051a0fe056120538e471a5c3f51fbb6192ada8290c78aae8e"
       OR NOT overlay_sha STREQUAL "60fe232773bcd6bcc51b88d333c1be3b9285254f5e4b4ebb8bdc385c6e33995d")
      message(FATAL_ERROR "Review round stroke reach and the deferred bridge")
    endif()
    file(READ "${bridge}" source)
    string(FIND "${source}" "namespace {" start)
    string(FIND "${source}" "}  // namespace palladion::render::tier0" finish)
    math(EXPR length "${finish}-${start}")
    string(SUBSTRING "${source}" ${start} ${length} decode)
    string(REPLACE "void overlay_lists(" "void Gate::decode(" decode "${decode}")
    # Cold panel jobs need no placeholder at a rejected rank. Preserve
    # the order of all surviving draws and the bridge's validation.
    string(REPLACE "        try {" "        if (miss(*local,to_px,&style)) {
          ++work.skip_stroke;
          continue;
        }
        try {" cold "${decode}")
    string(REPLACE "        draw.path = &out.paths.back();" "        draw.path = &out.paths.back();
        ++work.expanded;
        work.device_points+=local->points().size();
        work.points+=draw.path->points().size();" cold "${cold}")
    string(REPLACE "      list.draws.push_back(draw);" "      if (!d->stroke() && miss(*local,to_px,nullptr)) {
        ++work.skip_fill;
        continue;
      }
      emit(list,draw);" cold "${cold}")
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/cold-decode.inc" CONTENT "@cold@" @ONLY)

    string(REPLACE "        try {" "        if (defer(si,di,*local,to_px,curve::scene_map(*d),style)) {
          draw.path=local;
          draw.transform=to_px;
        } else {
        try {" decode "${decode}")
    string(REPLACE "        draw.path = &out.paths.back();" "        draw.path = &out.paths.back();
        ++work.expanded;
        work.device_points+=local->points().size();
        work.points+=draw.path->points().size();
        }" decode "${decode}")
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/motion-decode.inc" CONTENT "@decode@" @ONLY)
    target_sources(pq-illustration-test PRIVATE
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/motion_cut_wire_test.cpp"
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/motion_damage_test.cpp"
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/motion_gate.cpp"
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/motion_project_test.cpp"
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/motion_band.cpp")
  endif()
endfunction()
pq_motion_target()

# Private, full-frame clock experiment. Keep the copy of the evaluator
# TU off the raster driver's FP flags and out of all other executables.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_library(pq-holdout-slice OBJECT EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/holdout_slice.cpp")
  target_include_directories(pq-holdout-slice PRIVATE "${CMAKE_SOURCE_DIR}")
  target_compile_options(pq-holdout-slice PRIVATE -Wall -Wextra)
  target_link_libraries(pq-holdout-slice PRIVATE pld_eval)
  foreach(target IN ITEMS pq-holdout pq-cadence)
    add_executable(${target} EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/holdout.cpp"
      $<TARGET_OBJECTS:pq-holdout-slice>)
    target_compile_options(${target} PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
    target_link_libraries(${target} PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve pld_render_tier0)
    set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  endforeach()
  target_compile_definitions(pq-cadence PRIVATE PQ_CADENCE=1)

  # Same isolated evaluator object; scalar includes generated by
  # group.cmake. The dense holdout target and harness stay independent.
  add_executable(pq-skip EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/skip.cpp"
    $<TARGET_OBJECTS:pq-holdout-slice>)
  target_include_directories(pq-skip PRIVATE "${CMAKE_BINARY_DIR}")
  target_compile_options(pq-skip PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
  target_link_libraries(pq-skip PRIVATE pld_render_tier0_overlay pld_eval pld_ir pld_curve pld_render_tier0)
  set_target_properties(pq-skip PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
  include("${CMAKE_CURRENT_LIST_DIR}/events.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/shape.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/refine.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/progress.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/order24.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/anchors.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/lift24.cmake")
endif()
