set(tier "${CMAKE_SOURCE_DIR}/cpp/render/tier0/src")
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
string(REPLACE "fb.paints[w0 >> 16]" "fb.paint(w0 >> 16)" pixels "${pixels}")
# The extra indirection affects addresses only. Read classification,
# spans and coverage in the original wide coordinates, but store in
# compact coordinates. The source hash above guards these two splices.
string(REPLACE "const uint32_t* tw = &fb.tiles[size_t(kTileWords) * tile];"
               "const size_t page = fb.pages.empty() ? 8*tile : fb.pages[tile];
      const uint32_t* tw = &fb.tiles[size_t(kTileWords) * (page/8)];"
               pixels "${pixels}")
string(REPLACE "for (int lx = 0; lx < ww; ++lx) {
          int px = tx * ww + lx,"
               "for (int dx = 0; dx < ww; ++dx) {
          if (!fb.lanes.empty() && !(fb.lanes[tile] & (1u << (ly*8+dx)))) continue;
          const int lx = dx + int(page%8)*8;
          int px = tx * ww + dx,"
               pixels "${pixels}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-retained-resolve.inc" CONTENT "@pixels@" @ONLY)

add_library(pq-retained STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/retained.cpp")
target_include_directories(pq-retained PUBLIC "${CMAKE_CURRENT_LIST_DIR}" PRIVATE "${CMAKE_BINARY_DIR}")
target_link_libraries(pq-retained PUBLIC pld_render_tier0_overlay pld_scene)
target_compile_options(pq-retained PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
add_executable(pq-retained-test EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/retained_test.cpp")
target_link_libraries(pq-retained-test PRIVATE pq-retained GTest::gtest)
target_compile_options(pq-retained-test PRIVATE -Wall -Wextra -fno-fast-math -ffp-contract=off)
set_target_properties(pq-retained-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
