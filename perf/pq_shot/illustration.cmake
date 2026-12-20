# Private target on the motion producer tree; no C11 source edits.
include_guard(GLOBAL)
set(art "${CMAKE_SOURCE_DIR}/perf/c11/library/illustration/scene.py")
set(compose "${CMAKE_SOURCE_DIR}/cpp/render/regions/src/composite.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${art}" "${compose}")
file(SHA256 "${art}" art_sha)
file(SHA256 "${compose}" compose_sha)
if(NOT art_sha STREQUAL "629979eacb15f94907436908cf945f162c5805d4727d661991133f04396b7dff"
   OR NOT compose_sha STREQUAL "a5d496cc0546f1ac391e61670f51c9f7e64ef3a476ede2c4a04ea83f9d7d0874")
  message(FATAL_ERROR "Review authored timing, geometry and uploaded background")
endif()
add_executable(pq-illustration-test EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/illustration_test.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/illustration_band.cpp")
pq_motion_producer(pq-illustration-test)
target_compile_definitions(pq-illustration-test PRIVATE PLD_MOTION_1080=1)
target_include_directories(pq-illustration-test PRIVATE "${CMAKE_SOURCE_DIR}")
target_link_libraries(pq-illustration-test PRIVATE pld_render_tier0_overlay pld_scene GTest::gtest_main)
set_target_properties(pq-illustration-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
