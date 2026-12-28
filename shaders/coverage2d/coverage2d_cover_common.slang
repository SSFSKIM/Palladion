// What the passes share that take the coverage of a path in a tile (coverage2d_cover.slang, coverage2d_pixels.slang).
#pragma once
#include "coverage2d_groups_common.slang"
#include "coverage2d_meeting.slang"

#define KEPT 24u   // segments of a draw that need no lists

int4 segment(uint base, uint j, int2 origin) {
  const uint b = at(R_SEGT,G2_SEG_WORDS,base+j,0u);
  return int4(int(gWork[b]),int(gWork[b+1u]),int(gWork[b+2u]),int(gWork[b+3u])) - origin.xyxy;
}

void put_pixel(uint at_, Sampled v) {
  const uint to = cover_at(V_PIXELS)+3u*at_;
  g.cover[to] = v.area;
  g.cover[to+1u] = v.mask.x;
  g.cover[to+2u] = v.mask.y;
}
