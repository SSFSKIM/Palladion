# Private derivative of motion.cmake's SHA-guarded overlay bridge.
# Visit only adjacent-run representatives. On a proven miss there is
# no future request, so omit the draw rather than storing a placeholder.
function(pq_progress_gate)
  file(READ "${CMAKE_BINARY_DIR}/motion-decode.inc" bridge)
  set(placeholder "draw.path=local;
          draw.transform=to_px;")
  foreach(seam "si < ov->steps()->size()" "ov->steps()->Get(si)"
               "${placeholder}" "draw.rule = d->fill_rule()" "work.points+=draw.path->points().size();")
    string(FIND "${bridge}" "${seam}" found)
    if(found LESS 0)
      message(FATAL_ERROR "Review progress gate seam: ${seam}")
    endif()
  endforeach()
  string(REPLACE "si < ov->steps()->size()" "si < runs" bridge "${bridge}")
  string(REPLACE "ov->steps()->Get(si)" "ov->steps()->Get(index(si))" bridge "${bridge}")
  string(REPLACE "${placeholder}" "continue;" bridge "${bridge}")
  string(REPLACE "draw.rule = d->fill_rule()" "if (drop_fill(*local,to_px)) continue;
        draw.rule = d->fill_rule()" bridge "${bridge}")
  string(REPLACE "work.points+=draw.path->points().size();" "charge(*draw.path);" bridge "${bridge}")
  file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/progress-decode.inc" CONTENT "@bridge@" @ONLY)
endfunction()
pq_progress_gate()
