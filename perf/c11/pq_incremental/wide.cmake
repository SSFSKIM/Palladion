# M4-only experiment: no production target sees this generated include.
find_package(blake3 CONFIG REQUIRED)
file(READ "${scene}/../include/palladion/scene/encoder.h" original)
string(REPLACE "Encoder" "OriginalEncoder" renamed "${original}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/stock-encoder.h" CONTENT "@renamed@" @ONLY)
string(REPLACE "Leaf4Hasher local;\n  (ctx_.leaves ? *ctx_.leaves : local).hash(n, at, encode, made.data());"
  [=[if (pq::lazy && ctx_.leaves) ctx_.leaves->hash(n, at, encode, made.data());
  else {
    Leaf4Hasher local;
    (ctx_.leaves ? *ctx_.leaves : local).hash(n, at, encode, made.data());
  }]=] wide "${writer}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-wide.inc" CONTENT "@wide@" @ONLY)
string(FIND "${original}" "    if (used_ + n" a)
string(FIND "${original}" "    ir::Hash out;" b)
string(SUBSTRING "${original}" 0 ${a} prefix)
string(SUBSTRING "${original}" ${b} -1 suffix)
string(REPLACE "  std::vector<std::uint8_t> big_;" "" suffix "${suffix}")
set(stream [=[    if (n > sizeof small_ - used_) flush();
    if (n > sizeof small_) {
      blake3_hasher_update(&h_, b, n);
    } else {
      std::memcpy(small_ + used_, b, n);
      used_ += n;
    }
    return *this;
  }
  void flush() {
    if (used_) blake3_hasher_update(&h_, small_, used_);
    used_ = 0;
  }
  ir::Hash done() {
    flush();
]=])
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/pq-shadow/palladion/scene/encoder.h"
     CONTENT "@prefix@@stream@@suffix@" @ONLY)

add_executable(pq-wide EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/wide.cpp")
foreach(unit hashes description bridge varies open worker verify scene_cache math_identity leaf4 compose compare view_forms readers carry)
  target_sources(pq-wide PRIVATE "${scene}/${unit}.cpp")
endforeach()
target_include_directories(pq-wide BEFORE PRIVATE "${CMAKE_BINARY_DIR}/pq-shadow" "${scene}/../include"
  "${scene}" "${evaluator}" "${CMAKE_BINARY_DIR}")
target_compile_options(pq-wide PRIVATE -ffp-contract=off -Wall -Wextra)
target_link_libraries(pq-wide PRIVATE pld_ir pld_eval BLAKE3::blake3 ${CMAKE_DL_LIBS})
target_link_options(pq-wide PRIVATE -Wl,--wrap=_Znwm)
set_target_properties(pq-wide PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
