// N5 G.2, a step with groups or paints: lays the clips over the coverage of a tile's draws, and writes the tile's record
// as record.h has it (bin_layout.h, "Groups").
#include "coverage2d_groups_common.slang"
#include "coverage2d_area.slang"

groupshared uint sOnce[64], sTwice[64];  // eight parts of the layers, by two rows each
groupshared uint sComplex[8];
groupshared uint sWords, sHead, sChunk;

// Two rows of an edged step: the pixels its sources all cover, those one source touches, and those more do.
struct Rows {
  uint full, one, many;
  uint touched() { return one|many; }
};
struct Layers {
  uint layers, clips;  // where their words are
  uint raw(uint cover) { return cover_at(V_RAW)+G2_RAW_WORDS*cover; }
  Rows rows(uint layer, uint p) {
    uint there = ~0u, any_ = 0u, more = 0u;
    uint clip = gWork[layers+2u*layer+1u];
    for (uint of = gWork[layers+2u*layer]; ; ) {
      if (of != G2_NONE) {
        const uint a = g.cover[raw(of)+2u*p], b = g.cover[raw(of)+2u*p+1u];
        const uint in_ = (a&0xffffu)|(b<<16), t = (a>>16)|(b&0xffff0000u);
        there &= in_|t;
        more |= any_&t;
        any_ |= t;
      }
      if (clip == G2_NONE) break;
      of = gWork[clips+2u*clip];
      clip = gWork[clips+2u*clip+1u];
    }
    Rows r;
    r.full = there&~any_;
    r.one = there&any_&~more;
    r.many = there&more;
    return r;
  }
  // The pixel of bit q there: the one area, or the common samples.
  Sampled pixel(uint layer, uint p, uint q) {
    Sampled r;
    r.area = 0u;
    r.mask = uint2(~0u);
    uint clip = gWork[layers+2u*layer+1u];
    for (uint of = gWork[layers+2u*layer]; ; ) {
      if (of != G2_NONE) {
        const uint t = (g.cover[raw(of)+2u*p]>>16)|(g.cover[raw(of)+2u*p+1u]&0xffff0000u);
        if (((t>>q)&1u) != 0u) {
          const uint from = cover_at(V_PIXELS)+3u*(g.cover[raw(of)+16u+p]+countbits(t&((1u<<q)-1u)));
          r.area = g.cover[from];
          r.mask &= uint2(g.cover[from+1u],g.cover[from+2u]);
        }
      }
      if (clip == G2_NONE) break;
      of = gWork[clips+2u*clip];
      clip = gWork[clips+2u*clip+1u];
    }
    return r;
  }
};

// Has the dear paints of a tile made before it is laid: its record then names them by their numbers.
void make_paints(uint tile, uint n, uint steps, uint* entries) {
  const uint room = cU(C_MADE), jobs = cover_at(V_JOBS);
  [loop] for (uint i=0u; i<n; ++i) {
    const uint entry = gWork[steps+i];
    if ((entry>>30) == 3u) continue;
    const uint row = entry&0x3fffffffu, what = gDraws[PAINT_WORDS*row+PAINT_WHAT], of = MADE_BY(what);
    if (!PAINT_DEAR(what)) continue;
    uint number, slot;
    InterlockedAdd(g.cover[V_MADE_COUNT],1u,number);
    InterlockedAdd(g.cover[3u*(V_MAKE+of)],1u,slot);
    g.cover[jobs+2u*number] = tile;
    g.cover[jobs+2u*number+1u] = row;
    g.cover[jobs+(2u+of)*room+slot] = number;
    entries[i] = (entry&0xc0000000u)|MADE_ENTRY|number;
  }
}

[shader("compute")]
[numthreads(64,1,1)]
void layTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (elsewhere(group.x) || refused(lid,B_CHUNK_WORDS)) return;
  const uint h = at(R_HELD,G2_HELD_WORDS,group.x,0u), tile = gWork[h], what = gWork[h+2u], n = what&0xffffu, layers = gWork[h+3u]&0xffffu;
  const uint steps = regOff(R_STEPS)+gWork[h+1u];
  if ((what&(H_LIT|H_BRUSH)) != 0u) {
    if (lid == 0u) {
      // No edge payload, clips, levels or complex pixels. The list shares space with one this tile
      // cannot be in, so their ends cannot cross, even when every tile needs one or the other.
      const bool brush = (what&H_BRUSH) != 0u;
      const uint nt = cU(C_TX)*cU(C_TY), list = V_DRAWN+(brush ? V_KINDS : 0u);
      uint slot;
      InterlockedAdd(g.cover[3u*(brush ? V_BRUSH : V_LIT)],1u,slot);
      const uint w = cover_at(V_LISTS)+2u*((list+1u)*nt-1u-slot);
      g.cover[w] = tile;
      g.cover[w+1u] = gWork[steps];
    }
    return;
  }
  const bool sampled = (what&H_SAMPLED) != 0u, block = layers >= (sampled ? 1u : 2u);
  Layers of;
  of.layers = steps+n;
  of.clips = of.layers+2u*layers;
  // The pixels that one draw touches, and those that two do.
  uint once = 0u, twice = 0u;
  for (uint j=lid>>3; j<layers; j+=8u) {
    const uint t = of.rows(j,lid&7u).touched();
    twice |= once&t;
    once |= t;
  }
  sOnce[lid] = once;
  sTwice[lid] = twice;
  if (lid == 0u) sWords = 0u;
  GroupMemoryBarrierWithGroupSync();
  if (lid < 8u) {
    once = twice = 0u;
    for (uint k=lid; k<64u; k+=8u) {
      twice |= sTwice[k]|(once&sOnce[k]);
      once |= sOnce[k];
    }
    sComplex[lid] = sampled ? once : twice;
  }
  GroupMemoryBarrierWithGroupSync();
  uint mine = 0u, at_ = 0u;
  for (uint i=lid; i<8u*layers; i+=64u) {
    const Rows r = of.rows(i>>3,i&7u);
    const uint t = r.touched();
    if ((r.full|t) != 0u) mine += 2u+countbits(t)+countbits(t&sComplex[i&7u]);
  }
  if (mine != 0u) InterlockedAdd(sWords,mine,at_);
  GroupMemoryBarrierWithGroupSync();
  const uint start = block ? 10u : 2u, table = start+n;
  if (lid == 0u) {
    uint head, chunk;
    const bool fits = take(B_HEADS,table+8u*layers,head) && take(B_CHUNK_WORDS,sWords,chunk);
    sHead = fits ? cover_at(V_HEADS)+head : G2_NONE;
    sChunk = cover_at(V_CHUNKS)+chunk;
  }
  GroupMemoryBarrierWithGroupSync();
  if (sHead == G2_NONE) return;
  uint* record = g.cover+sHead;
  for (uint i=lid; i<n; i+=64u) record[start+i] = gWork[steps+i];
  if (lid == 0u) {
    record[0] = n;
    record[1] = (block ? 1u : 0u)|(sampled ? 2u : 0u);
  }
  if (block && lid < 8u) record[2u+lid] = sComplex[lid];
  uint to = sChunk+at_;
  for (uint i=lid; i<8u*layers; i+=64u) {
    const uint layer = i>>3, p = i&7u, complex = sComplex[p];
    const Rows r = of.rows(layer,p);
    const uint t = r.touched();
    record[table+i] = (r.full|t) != 0u ? to-sHead : 0u;
    if ((r.full|t) == 0u) continue;
    g.cover[to++] = (r.full&0xffffu)|(t<<16);
    g.cover[to++] = (r.full>>16)|(t&0xffff0000u);
    for (uint left=t; left!=0u; left&=left-1u) {
      const uint q = firstbitlow(left);
      const Sampled v = of.pixel(layer,p,q);
      if (((complex>>q)&1u) != 0u) {
        g.cover[to++] = v.mask.x;
        g.cover[to++] = v.mask.y;
      } else {
        g.cover[to++] = ((r.one>>q)&1u) != 0u ? v.area : bitsOf(v.mask)*1024u|(pointsOf(v.mask)<<17);
      }
    }
  }
  AllMemoryBarrierWithGroupSync();
  if (lid != 0u) return;
  uint pixels = 0u;
  [ForceUnroll] for (uint k=0u; k<8u; ++k) pixels += countbits(sComplex[k]);
  const uint nt = cU(C_TX)*cU(C_TY), made = (what&H_MADE) != 0u && gCtr[found(B_MADE)] <= cU(C_MADE);
  const uint kind = made ? V_MADE : H_KIND(what);
  if (made) make_paints(tile,n,steps,record+start);
  if ((what&H_VALUE) != 0u) {
    uint slot;
    InterlockedAdd(g.cover[3u*(V_VALUES+1u)],1u,slot);
    const uint w = cover_at(V_LISTS)+2u*(V_VALUES*nt+slot);
    g.cover[w] = tile;
    g.cover[w+1u] = sHead;
    InterlockedMax(g.cover[3u*V_VALUES],slot/256u+1u);
    InterlockedAdd(g.cover[V_FIRST-1u],1u);
    return;
  }
  const bool creased = (what&H_CREASED) != 0u;  // from the far end of lists that it can't be in, as whole forms above
  [unroll] for (uint k=0u; k<2u; ++k) {
    if (k == 1u && pixels == 0u) break;
    const uint list = (creased ? V_MANY : kind)+k*V_KINDS, args = 3u*(creased ? V_CREASED+k : list);
    uint slot;
    InterlockedAdd(g.cover[args],1u,slot);
    if (k == 1u) InterlockedMax(g.cover[args+2u],(pixels+31u)/32u);  // a group for each 32 of its complex pixels
    const uint w = cover_at(V_LISTS)+2u*(creased ? (list+1u)*nt-1u-slot : list*nt+slot);
    g.cover[w] = tile;
    g.cover[w+1u] = sHead;
  }
}
