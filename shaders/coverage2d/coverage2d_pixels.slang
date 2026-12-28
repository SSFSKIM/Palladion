// The pixels that coverage2d_cover.slang left, a lane each: its words say which, and are taken by what it covers.
#include "coverage2d_cover_common.slang"

[shader("compute")]
[numthreads(64,1,1)]
void coverPixels(uint3 id : SV_DispatchThreadID) {
  const uint at_ = 64u*PIXEL_GROUPS*id.y+id.x;
  if (elsewhere(at_/64u) || at_ >= g.report[found(B_PIXELS)] || failed()) return;
  const uint from = cover_at(V_PIXELS)+3u*at_, which = g.cover[from], how = g.cover[from+1u], pp = which>>24;
  const uint c = at(R_COVERS,G2_COVER_WORDS,which&0xffffffu,0u), what = gWork[c], pt = at(R_PT,G2_PT_WORDS,gWork[c+1u],0u), base = gWork[pt+3u];
  const int2 origin = int2(pixelOf(what&0xffffu,0u))*kG, corner = int2(int(pp&15u),int(pp>>4))*kG;
  Meeting m;
  m.start(int(how)>>24);
  for (uint met=how&0xffffffu; met!=0u; met&=met-1u) m.add(segment(base,firstbitlow(met),origin),corner);
  put_pixel(at_,m.done((what>>30)&1u,corner));
}
