// N5 G.2: the overlay's record of every tile, a lane each (motion.overlay.v2).
// Where P4 found one value for the tile, that value: zeros, or its solids
// composited here. So too where an opaque solid hides all its edges: P6 has
// that tile in its list, but the record is what the group's other member
// writes. Else the place of the pixels P6 stores.
#include "coverage2d_fine_common.slang"

struct Flat {
  uint4 y5;
  uint entity;
};
// All entries are solids that cover, and at most G2_MAX_FLAT. They lie in the
// order of P5's scatter; paint order is that of their draws.
Flat flatOf(uint tile) {
  const uint at0 = gWork[at(R_TOFF,1u,tile,0u)], n = gWork[at(R_TCNT,1u,tile,0u)]&0xffffu, ents = at(R_ENT,G2_ENT_WORDS,0u,0u);
  const bool ordered = entriesOf(tile).ordered;
  uint4 colour = baseColor();
  float keep = baseKeep();
  Flat r;
  r.entity = 0u;
  if (n != 0u) {
    uint draws[G2_MAX_FLAT];
    [ForceUnroll] for (uint i=0u; i<G2_MAX_FLAT; ++i) {
      draws[i] = ordered ? i : gWork[ents+G2_ENT_WORDS*(at0+min(i,n-1u))];
      if (i >= n) draws[i] = ~0u;
    }
    uint next = 0u;
    for (uint k=0u; k<n; ++k) {
      uint d = ~0u;
      [ForceUnroll] for (uint i=0u; i<G2_MAX_FLAT; ++i) if (draws[i] >= next) d = min(d,draws[i]);
      next = d+1u;
      if (ordered) d = gWork[ents+G2_ENT_WORDS*(at0+d)];
      const uint db = d*G2_DRAW_WORDS;
      const Drawn one = solidOf(fixedColor(db),1.0f-asfloat(gDraws[db+14u]),whatOf(db));
      colour = blend<true>(one.mode,colour,one.color);
      keep = lets(one.mode,keep,one.keep.x);
      r.entity = gDraws[db+15u];
    }
  }
  r.y5 = recordOf(colour,float4(keep));
  return r;
}
// The same of a tile in P6's list that shows no edge: all its edges lie
// below an opaque solid, or it has none but more than G2_MAX_FLAT solids.
// Of any other, `y5` is where its pixels are.
bool covered(uint tile, out uint4 y5) {
  y5 = uint4(OVERLAY_STORED,placeOf(tile),0u,0u);
  const Entries of = entriesOf(tile);
  const uint n = of.n, ents = at(R_ENT,G2_ENT_WORDS,of.first,0u);
  uint solid = 0u, edge = 0u;  // the last opaque one's place in paint order, plus one
  for (uint i=0u; i<n; ++i) {
    const uint d = gWork[ents+G2_ENT_WORDS*i], pt = gWork[ents+G2_ENT_WORDS*i+1u], rank = of.ordered ? i : d;
    if (gWork[at(R_PT,G2_PT_WORDS,pt,0u)] != 0u) edge = max(edge,rank+1u);
    else if ((gDraws[d*G2_DRAW_WORDS+10u]&2u) != 0u) solid = max(solid,rank+1u);
  }
  if (FOLDS != 0 && cU(C_UNNAMED) == 0u && (solid != 0u || cU(C_BASE+3) != 0u)) y5.x = OVERLAY_OPAQUE;
  if (edge > solid) return false;
  uint4 colour = baseColor();
  float keep = baseKeep();
  // From that opaque one on, or from the first; each the least not yet done.
  for (uint from = solid == 0u ? 0u : solid-1u;;) {
    uint next = ~0u;
    for (uint i=0u; i<n; ++i) {
      const uint d = of.ordered ? i : gWork[ents+G2_ENT_WORDS*i];
      if (d >= from) next = min(next,d);
    }
    if (next == ~0u) break;
    const uint db = (of.ordered ? gWork[ents+G2_ENT_WORDS*next] : next)*G2_DRAW_WORDS;
    const Drawn one = solidOf(fixedColor(db),1.0f-asfloat(gDraws[db+14u]),whatOf(db));
    colour = blend<true>(one.mode,colour,one.color);
    keep = lets(one.mode,keep,one.keep.x);
    from = next+1u;
  }
  y5 = recordOf(colour,float4(keep));
  return true;
}
bool isFlat(uint tile) { return (gWork[at(R_TCNT,1u,tile,0u)]&G2_FLAT) != 0u; }

[shader("compute")]
[numthreads(64,1,1)]
void tileRecords(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint tile = 64u*placed(group.x)+lid;
  if (tile >= cU(C_TX)*cU(C_TY) || failed()) return;
  if (g.fault == 3u && tile == 0u) {
    g.tiles[0] = uint4(0xbadcafeu);  // a value; one left unwritten could name pixels past the last
    return;
  }
  uint4 y5;
#if FOLDS
  const uint w = gWork[at(R_TCNT,1u,tile,0u)];
  if ((w&G2_HELD) != 0u) {
    // Of a step that may have too little room (B_ROUGH), one that the levels' kernel then never comes to: it has to be a
    // record all the same, for the frame's later passes read it before anyone knows.
    if ((w&G2_VALUE) != 0u && g.report[K_PAIRS+2u*B_ROUGH] != 0u) g.tiles[tile] = uint4(0u);
    if ((w&G2_VALUE) == 0u) g.tiles[tile] = uint4((w&G2_OPAQUE) != 0u ? OVERLAY_OPAQUE : OVERLAY_STORED,placeOf(tile),0u,0u);
    return;
  }
#endif
  if (isFlat(tile)) y5 = flatOf(tile).y5;
  else covered(tile,y5);
  g.tiles[tile] = y5;
}

// The ids of the same tiles, where ids are asked for.
[shader("compute")]
[numthreads(256,1,1)]
void flatIds(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint tile = placed(group.x);
  if (tile >= cU(C_TX)*cU(C_TY) || failed() || !isFlat(tile)) return;
  writeId(pixelOf(tile,lid),flatOf(tile).entity);
}
