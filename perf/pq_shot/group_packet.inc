// Inside group::scalar, next to DirectLanes and the same stock Pixel.
// One posting bit per intersecting command. Increasing set-bit order
// preserves paint order, even across disjoint spans of the same rank.
template<class V>
concept OffsetView=requires(const V& v) { v.offsets; };

struct Temporal : DirectLanes {
  static constexpr U limit=32;
  static constexpr bool supports_offsets=OffsetView<retained::View>;
  using Views=std::array<retained::View,7>;
  struct Post {
    U word, offset;
    const Paint* pose[7];
  };
  Views poses;
  Post posts[limit];
  explicit Temporal(const Views& v) : poses(v) {}
  explicit Temporal(const opening::Gather& g)
      : poses{g.view(1),g.view(2),g.view(3),g.view(4),g.view(5),g.view(6),g.view(7)} {}

  // The pressure limit is on applied spans, not the header's raw count.
  // Finish admission before consuming a single pixel. On overflow all
  // work so far is charged; replay the whole group through DirectLanes.
  template<class Emit>
  bool render(U id,const opening::Gather::Masks& steps,U any,Counts& r,Emit emit) {
    if (!any) return true;
    auto& cost=r.packet;
    ++cost.attempts;
    ++r.tile_reads;
    const auto& fb=poses[0];
    const U* h=fb.tiles.data()+kTileWords*(id/8);
    const U start=h[0], n=h[1], dbase=h[2], complex4=h[3];
    const U left=(id%8)*8;
    U columns[8]{};
    U used=0;
    for (U ci=start;ci<start+n;++ci) {
      ++r.commands;
      const U w=fb.commands[2*ci], off=fb.commands[2*ci+1];
      const U lo=std::max(left,(w>>4)&63), hi=std::min(left+7,(w>>10)&63);
      if (lo>hi) continue;
      const U span=((255u<<(lo-left))&(255u>>(left+7-hi)))*0x01010101u;
      if (!(span&any)) continue;
      if (used==limit) {
        ++cost.fallback;
        return false;
      }
      auto& post=posts[used];
      post.word=w;
      post.offset=off;
      for (U x=lo;x<=hi;++x) columns[x-left]|=1u<<used;
      cost.column_updates+=hi-lo+1;
      for (U t=0;t<7;++t) if (steps[t]&span) {
        post.pose[t]=&poses[t].paint(w>>16);
        ++r.paints;
        ++cost.binds;
      }
      ++used;
      ++cost.posts;
      cost.max_posts=std::max(cost.max_posts,size_t(used));
    }

    int sb[4];
    for (U i=0;i<4;++i) sb[i]=int((fb.sample_bits>>(8*i))&255);
    for (auto m:steps) {
      r.calls+=m!=0;
      r.nominations+=std::popcount(m);
    }
    for (U m=any;m;m&=m-1) {
      const U i=std::countr_zero(m);
      const U lx=left+i%8, ly=i/8;
      const bool simple=!((complex4>>(lx/4))&1);
      ++cost.decode_lanes;
      Pixel states[7];
      U active=0;
      for (U t=0;t<7;++t) if (steps[t]&(1u<<i)) {
        active|=1u<<t;
        states[t].reset(simple ? 1 : kFragments);
        ++r.scalar_calls;
        r.simple_calls+=simple;
      }
      for (U hits=columns[i%8];hits;hits&=hits-1) {
        const auto& post=posts[std::countr_zero(hits)];
        const U op=post.word&15, col=lx-((post.word>>4)&63), off=post.offset;
        ++cost.visits;
        r.coverage_pairs+=(op==kOpAlpha || op==kOpMask);
        cost.mask_pairs+=op==kOpMask;
        // Keep the original two MASK words local across apply_mask
        // calls. A live point with zero analytic area still participates.
        U pair[2];
#include "pq-group-coverage.inc"
        for (U bits_left=active;bits_left;bits_left&=bits_left-1) {
          const U t=std::countr_zero(bits_left);
          Pixel& s=states[t];
          const Paint& p=*post.pose[t];
          ++cost.uses;
          cost.mask_uses+=op==kOpMask && !simple;
          r.paint_color_flags+=simple ? 20 : 24;
          const float* c=p.color;
          const bool opaque=(p.flags&kPaintOpaque)!=0;
#include "pq-group-blend.inc"
        }
      }
      for (U t=0;t<7;++t) {
        if (!(active&(1u<<t))) {
          ++cost.holes;
          emit(i,t+1,nullptr,0);
          continue;
        }
        const Pixel& s=states[t];
#include "pq-group-finish.inc"
        r.overflows+=s.overflows;
        Raw raw;
        for (U c=0;c<4;++c) {
          raw[c]=std::bit_cast<uint16_t>(_Float16(acc[c]));
          raw[c+4]=std::bit_cast<uint16_t>(_Float16(1.f-s.t[c]));
        }
        emit(i,t+1,&raw,s.entity);
      }
    }
    return true;
  }
};
