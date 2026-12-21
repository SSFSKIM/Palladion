# Opt-in single-TU CPU experiment. The ordinary bridge, opening and
# independent linked stock library remain available and unmodified.
if(NOT TARGET pq-stroke24)
  return()
endif()

function(pq_stroke_replay)
  set(source "${CMAKE_SOURCE_DIR}/cpp/curve/src/stroke.cpp")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
  file(SHA256 "${source}" sha)
  if(NOT sha STREQUAL "2038384e1d07bff051a0fe056120538e471a5c3f51fbb6192ada8290c78aae8e")
    message(FATAL_ERROR "Review exact cubic replay predicates against stroke.cpp")
  endif()
  file(READ "${source}" stroke)
  string(FIND "${stroke}" "struct V2 {" a)
  string(FIND "${stroke}" "class CurveFlattener {" b)
  string(FIND "${stroke}" "}  // namespace\n\nbool manim_points_equal_2d" c)
  string(FIND "${stroke}" "Path stroke_draw(" d)
  string(FIND "${stroke}" "}  // namespace palladion::curve" e)
  if(a LESS 0 OR b LESS_EQUAL a OR c LESS_EQUAL b OR d LESS_EQUAL c OR e LESS_EQUAL d)
    message(FATAL_ERROR "Missing exact stroke replay slice")
  endif()
  math(EXPR len "${b}-${a}")
  string(SUBSTRING "${stroke}" ${a} ${len} types)
  math(EXPR len "${c}-${b}")
  string(SUBSTRING "${stroke}" ${b} ${len} body)
  math(EXPR len "${e}-${d}")
  string(SUBSTRING "${stroke}" ${d} ${len} draw)
  # Keep the stock parameter expressions. Record actual sample calls
  # and maximum recursion depth on misses. No global recorder.
  string(REPLACE "CurveFlattener(double r, double tol) : tol_(tol)"
    "Tape& tape_;
  CurveFlattener(Tape& tape, double r, double tol) : tape_(tape), tol_(tol)" body "${body}")
  string(REPLACE "    V2 q[4];\n    for (int k = 0; k < n; ++k) q[k] = v2(cp[k]);"
    "    if (tape_.replay(cp,n,out)) return;
    original(cp,n,out);
    tape_.learn(out);
  }
  void original(const Point* cp,int n,std::vector<Sample>& out) const {
    V2 q[4];
    for (int k = 0; k < n; ++k) q[k] = v2(cp[k]);" body "${body}")
  string(REPLACE "int nc = cusps(q, n, at);" "int nc = cusps(q, n, at); tape_.roots(nc);" body "${body}")
  string(REPLACE "double k = steps(q, n);" "tape_.node(depth); double k = steps(q, n);" body "${body}")
  string(REPLACE "static Sample sample(const V2* q, int n, double t) {"
    "Sample sample(const V2* q, int n, double t) const { tape_.mark(t);" body "${body}")
  # Reuse linked stroker_closures. Keep stock snap, cap, join, crossing
  # and absolute-coordinate arithmetic in the generated candidate.
  string(REPLACE "Path stroke_draw(" "Path candidate(Tape& tape, " draw "${draw}")
  string(REPLACE "Path stroke(" "Path expanded(Tape& tape, " draw "${draw}")
  string(REPLACE "return stroke(" "return expanded(tape, " draw "${draw}")
  string(REPLACE "CurveFlattener(0.5" "CurveFlattener(tape, 0.5" draw "${draw}")
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/stroke-types.inc" CONTENT "@types@" @ONLY)
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/stroke-body.inc" CONTENT "@body@\n@draw@" @ONLY)

  file(READ "${CMAKE_BINARY_DIR}/progress-decode.inc" bridge)
  string(FIND "${bridge}" "curve::stroke_draw(*local," found)
  if(found LESS 0)
    message(FATAL_ERROR "Missing progress outline seam")
  endif()
  string(REPLACE "curve::stroke_draw(*local," "::palladion::pq::cubic::audited(tape,*local,"
         bridge "${bridge}")
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/stroke-decode.inc" CONTENT "@bridge@" @ONLY)
endfunction()
pq_stroke_replay()
