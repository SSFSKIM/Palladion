set(scene "${CMAKE_SOURCE_DIR}/cpp/scene/src")
set(evaluator "${CMAKE_SOURCE_DIR}/cpp/eval/src")
file(SHA256 "${scene}/writer.cpp" w)
file(SHA256 "${evaluator}/frame_snapshot.cpp" e)
file(SHA256 "${CMAKE_SOURCE_DIR}/cpp/scene/include/palladion/scene/encoder.h" enc)
if(NOT w STREQUAL "e91fb09232cba80be5823a5689aed0d2ba2fa757a78bbb53fcc3e9d49019c97f"
   OR NOT e STREQUAL "207592b790ee041eca69be6af455c08086a3127e2d1c0909e55c9476eea2642c"
   OR NOT enc STREQUAL "9428ec8992ffc307fa686091c5978609f6d97c87102794be55a5af96ae1e6323")
  message(FATAL_ERROR "Recheck N1 cost seams")
endif()
file(READ "${scene}/writer.cpp" writer)
string(REPLACE "return generated(eval::narrowed_path(path));" "return pq::probe(path);" writer "${writer}")
string(REPLACE "std::optional<GeometryRef> out = make();" [=[
  pq::inside=true;
  std::optional<GeometryRef> out = make();
  pq::inside=false;
  if (pq::job) pq::job->miss(out,clipped);]=] writer "${writer}")
string(REPLACE "return encode_draw2(*list[r], out);" "return pq::charge(encode_draw2(*list[r], out));" writer "${writer}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-price.inc" CONTENT "@writer@" @ONLY)
add_executable(pq-price EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/narrow.cpp")
target_include_directories(pq-price PRIVATE "${scene}" "${evaluator}" "${CMAKE_BINARY_DIR}")
target_compile_options(pq-price PRIVATE -ffp-contract=off -Wall -Wextra)
target_link_libraries(pq-price PRIVATE pld_scene)
target_link_options(pq-price PRIVATE -Wl,--wrap=_Znwm)
set_target_properties(pq-price PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/sites.h")
  add_executable(pq-sites EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/narrow.cpp")
  target_include_directories(pq-sites PRIVATE "${scene}" "${evaluator}" "${CMAKE_BINARY_DIR}")
  target_compile_definitions(pq-sites PRIVATE PQ_SITES=1)
  target_compile_options(pq-sites PRIVATE -ffp-contract=off -Wall -Wextra -gline-tables-only -gdwarf-4)
  target_link_libraries(pq-sites PRIVATE pld_scene)
  target_link_options(pq-sites PRIVATE -Wl,--wrap=_Znwm,--wrap=_ZdlPv,--wrap=_ZdlPvm)
  set_target_properties(pq-sites PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/wide.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/wide.cmake")
endif()
