// CPU transport of one moving analytic Y10 edge under an authored Y5.
// The dense path iterates every position; the candidate holds at most
// one 4x4 overlay program plus one open correlated accumulation.
namespace {
namespace edge {
using namespace shutter;
// Same illumination phase in every exposure, two exactly half-storable
// radiances. A single constant S/W would hide per-pose tone mapping.
constexpr Background lamps[2]={{3.5f,.0625f,.015625f},{.125f,.5f,1.5f}};
constexpr Word hit_id=0x40000001u;
constexpr Word one=0x3c00;

struct Stats {
  size_t intervals=0, area=0, extra_cells=0, extra_sites=0;
  size_t overlay_cells=0, tiles=0, compact=0, writes=0, pick_only=0, tests=0, guarded=0;
  size_t shades=0, closures=0, tone=0, mixed=0, fallback=0, samples=0, packed=0;
  size_t stale=0, stale_pick=0, bad_flat=0, bad_flat_pick=0, bad_average=0, bad_linear=0;
};

// Independent dense control: stock positions in floating-point pixel
// space, explicit sample loop and maximal raw runs. A miss supplies
// display-linear O only, a hit unit weight and premultiplied S only.
// The edge-free path reads the identical sample directly, as Y10 does.
Sample dense(const Samples& src,Word p,const Background& sky,int edge8,Word& opening,
             bool unweighted=false) {
  const auto taps=standard_4x();
  const auto unpack=[](uint16_t v) { return float(std::bit_cast<_Float16>(v)); };
  Background picture{};
  Word splits=0;
  for (Word start=0;start<steps;) {
    Word end=start+1;
    while (end<steps && src[end]==src[start]) ++end;
    if (start) splits|=1u<<start;
    const auto& ov=src[start];
    float sum[7]{}; // O.rgb, W, S.rgb
    for (Word k=start;k<end;++k) {
      bool inside[4];
      float weight[4],total=0;
      for (Word j=0;j<4;++j) {
        const float x=float(p%width)+taps[j].x,y=float(p/width)+taps[j].y;
        inside[j]=8*x+y < float(edge8+5*int(k));
        weight[j]=1.f-unpack(ov[4+j]);
        total+=weight[j];
      }
      if (!k) opening=inside[0] ? hit_id : 0;
      const bool split=inside[0]!=inside[1] || inside[0]!=inside[2] || inside[0]!=inside[3];
      float instant[7]{};
      for (Word j=0;j<(split ? 4u : 1u);++j) {
        const float q=!split ? 1.f : unweighted || total==0 ? .25f : weight[j]/total;
        if (inside[j]) {
          instant[3]+=q;
          for (Word c=0;c<3;++c) instant[4+c]+=q*lamps[k>=4][c];
        } else {
          for (Word c=0;c<3;++c) instant[c]+=q*sky[c];
        }
      }
      for (Word c=0;c<7;++c) sum[c]+=instant[c];
    }
    const float n=float(end-start),alpha=unpack(ov[3]);
    for (Word c=0;c<3;++c) {
      float light=sum[c]/n;
      if (sum[3]>0.f) {
        const float v=sum[4+c]/sum[3];
        const float reinhard=std::clamp(v*(1.f+v/16.f)/(1.f+v),0.f,1.f);
        light+=(sum[3]/n)*reinhard;
      }
      if (alpha==1) light=fold::decode(unpack(ov[c]));
      else if (alpha!=0) light=fold::decode(unpack(ov[c])+(1-alpha)*fold::encode(light));
      picture[c]+=(n/8.f)*light;
    }
    start=end;
  }
  no_view_fold::Traffic ignored;
  return fold::picture(picture,splits,ignored,p);
}

// The candidate classifies at exact eighth-pixel positions. A whole
// cell can share a final fold when both overlay and backdrop agree.
Word mask(Word p,int e,Word k) {
  const int d=8*(e+5*int(k))-64*int(p%width)-8*int(p/width);
  return (25<d) | ((59<d)<<1) | ((13<d)<<2) | ((47<d)<<3);
}
bool flat(Word id,int e) {
  return mask(index(id,15),e,0)==15 || mask(index(id,0),e,7)==0;
}

struct Accum {
  Background o{},s{},closed{};
  float w=0;
  Word begin=0,splits=0;
  void add(const Raw& a,Word bits,const Background& sky,const Background& bright,Stats& cost) {
    if (a[3]==one) return;
    if (!bits) {
      for (Word c=0;c<3;++c) o[c]+=sky[c];
    } else if (bits==15) {
      w+=1;
      for (Word c=0;c<3;++c) s[c]+=bright[c];
    } else {
      ++cost.mixed;
      float q[4];
      float total=0;
      for (Word j=0;j<4;++j) {
        q[j]=1-fold::half(a[4+j]);
        total+=q[j];
      }
      cost.fallback+=total==0;
      // Keep the association between each view sample and its own
      // packed overlay point. Only zero total transmittance falls back.
      for (float& v:q) v=total>0 ? v/total : .25f;
      float weight=0;
      Background origin{},radiance{};
      for (Word j=0;j<4;++j) {
        ++cost.samples;
        if (bits&(1u<<j)) {
          weight+=q[j];
          for (Word c=0;c<3;++c) radiance[c]+=q[j]*bright[c];
        } else {
          for (Word c=0;c<3;++c) origin[c]+=q[j]*sky[c];
        }
      }
      w+=weight;
      for (Word c=0;c<3;++c) { o[c]+=origin[c]; s[c]+=radiance[c]; }
    }
  }
  void close(const Raw& a,Word end,Stats& cost) {
    ++cost.closures;
    const float n=float(end-begin);
    const float alpha=fold::half(a[3]);
    cost.tone+=alpha!=1 && w>0;
    for (Word c=0;c<3;++c) {
      float v;
      if (alpha==1) v=fold::decode(fold::half(a[c]));
      else {
        v=o[c]/n;
        if (w>0) {
          const float x=s[c]/w;
          v+=(w/n)*std::clamp(x*(1+x/16)/(1+x),0.f,1.f);
        }
        if (alpha!=0) v=fold::decode(fold::half(a[c])+(1-alpha)*fold::encode(v));
      }
      closed[c]+=(n/8)*v;
    }
    if (end<steps) splits|=1u<<end;
    begin=end;
    o=s={};
    w=0;
  }
};

struct Tile {
  Raw data[steps][16];
  Word owners[16];
  Word broadcast;
  const Raw& get(Word k,Word i) const { return data[k][(broadcast&(1u<<k)) ? 0 : i]; }
  Sample shade(Word i,Word p,const Background& sky,int e,Stats& cost) const {
    ++cost.shades;
    Accum state;
    for (Word k=0;k<steps;++k) {
      const auto& raw=get(k,i);
      if (k && raw!=get(k-1,i)) state.close(get(k-1,i),k,cost);
      state.add(raw,mask(p,e,k),sky,lamps[k/4],cost);
    }
    state.close(get(7,i),steps,cost);
    no_view_fold::Traffic ignored;
    return fold::picture(state.closed,state.splits,ignored,p);
  }
};

TEST(Correlation, PointWeightsAndRuns) {
  const Background sky{.0625f,.25f,.5f};
  Tile tile;
  tile.broadcast=255;
  Samples raw{};
  for (Word k=0;k<steps;++k) {
    raw[k]={0x3400,0x3400,0,0x3800,one,0,one,0};
    if (k>=2 && k<5) raw[k][5]=raw[k][7]=one;
    tile.data[k][0]=raw[k];
  }
  Word view=0;
  const auto ref=dense(raw,0,sky,4,view);
  EXPECT_EQ(view,hit_id);
  EXPECT_EQ(ref.splits,0x24u);
  EXPECT_NE(ref.linear,dense(raw,0,sky,4,view,true).linear);
  Stats cost;
  auto actual=tile.shade(0,0,sky,4,cost);
  EXPECT_EQ(actual.linear,ref.linear);
  EXPECT_EQ(actual.splits,ref.splits);
  EXPECT_EQ(actual.rgba,ref.rgba);
  // At k=2 a mixed view meets four saturated point alphas.
  actual=tile.shade(0,0,sky,-6,cost);
  EXPECT_EQ(actual.linear,dense(raw,0,sky,-6,view).linear);
  EXPECT_GT(cost.fallback,0u);
  // A fully lit pixel: changing ONLY point state forces two tone
  // evaluations even though every one of the four taps is a hit.
  raw={};
  const auto whole=dense(raw,0,sky,100,view);
  for (Word k=0;k<steps;++k) {
    if (k>=4) raw[k][6]=one;
    tile.data[k][0]=raw[k];
  }
  const auto separate=dense(raw,0,sky,100,view);
  EXPECT_NE(whole.rgba,separate.rgba);
  EXPECT_EQ(separate.splits,16u);
  EXPECT_EQ(tile.shade(0,0,sky,100,cost).linear,separate.linear);
}

// Make the false cached-picture alternatives observable without giving
// the scheduler access to the dense plane. The stored view ID is sample
// zero even when an overlay label currently hides it: a future label
// can become zero without a change to any draw or view sample.
struct FrameState {
  using Span=std::pair<Word,Word>;
  Span changed[4];
  Tile tile;
  Stats stats;
  Backdrop& film;
  const Truth& truth;
  std::span<const Word> labels;
  const Background& sky;
  int edge8;

  void row(Word y) {
    for (Word r=0;r<4;++r) {
      auto& span=changed[r];
      span=damage::range(film.previous,edge8,4*y+r);
      stats.area+=span.second-span.first;
      ++stats.intervals;
    }
  }
  bool intersects(Word id) const {
    const Word left=4*(id%cols);
    for (auto [a,b]:changed) if (left<b && left+4>a) return true;
    return false;
  }

  void emit(Word id,bool held) {
    ++stats.tiles;
    const bool uniform=tile.broadcast==255;
    const bool share=uniform && flat(id,edge8);
    stats.compact+=share;
    bool ready=false;
    Sample common{};
    for (Word i=0;i<16;++i) {
      const Word p=index(id,i);
      const Word tag=tile.owners[(tile.broadcast&1) ? 0 : i];
      if (tag!=truth.owner[p]) mismatch("view owner",p,0);
      for (Word k=0;k<steps;++k)
        if (tile.get(k,i)!=truth.raw[p][k]) mismatch("view raw",p,k);
      const Word label=tag ? labels[tag-1] : 0;
      bool colour=true,pick=true;
      if (held) {
        const auto [lo,hi]=changed[i/4];
        if (p%width<lo || p%width>=hi) continue;
        ++stats.tests;
        const auto& a=tile.get(0,i);
        colour=damage::colour(film.previous,edge8,p,a);
        pick=damage::pick(film.previous,edge8,p,0);
        // Even zero-weight changes can switch between four rounded
        // terms and one direct sample (not a bit-exact identity).
        if (!colour && a[3]!=one) {
          auto mixed=[](Word v) { return v && v!=15; };
          for (Word k=0;k<steps;++k) {
            if (mixed(mask(p,edge8,k))==mixed(mask(p,film.previous,k))) continue;
            colour=true;
            ++stats.guarded;
            break;
          }
        }
        if (!colour && !pick) continue;
        stats.pick_only+=!colour;
      }
      auto& dest=film.receiver[p];
      if (colour) {
        if (!share || !ready) {
          common=tile.shade(i,p,sky,edge8,stats);
          ready=true;
        }
        stats.stale+=held && common.rgba!=dest.colour.rgba;
        dest.colour=common;
      }
      if (pick) {
        const Word view=(mask(p,edge8,0)&1) ? hit_id : 0;
        stats.stale_pick+=held && !label && view!=dest.view;
        dest.view=view;
      }
      dest.owner=tag;
      ++stats.writes;
    }
    if (uniform && !share) {
      // Counterfeit: replicate lane zero's final colour and view ID.
      const auto& zero=film.receiver[index(id,0)];
      for (Word i=1;i<16;++i) {
        const auto& out=film.receiver[index(id,i)];
        stats.bad_flat+=out.colour.rgba!=zero.colour.rgba;
        stats.bad_flat_pick+=(!out.owner || !labels[out.owner-1]) && out.view!=zero.view;
      }
    }
  }

  void verify(const Exposure* projected) {
    for (Word id=0;id<cells;++id) {
      const bool held=projected && !projected->cold && !projected->current[id] && !projected->previous[id];
      for (Word i=0;i<16;++i) {
        const Word p=index(id,i);
        const auto& raw=truth.raw[p];
        if (held) for (Word k=0;k<steps;++k)
          if (raw[k]!=film.last[p]) mismatch("view skipped overlay",p,k);
        film.last[p]=raw[0];
        Word view=0;
        const Sample ref=dense(raw,p,sky,edge8,view);
        const auto& dest=film.receiver[p];
        if (dest.colour.linear!=ref.linear || dest.colour.rgba!=ref.rgba ||
            dest.colour.splits!=ref.splits) mismatch("correlated fold",p,7);
        if (dest.owner!=truth.owner[p] || dest.view!=view) mismatch("view opening",p,0);
        const auto pick=dest.owner ? labels[dest.owner-1] : 0;
        if ((pick ? pick : dest.view)!=(truth.pick[p] ? truth.pick[p] : view))
          mismatch("view pick",p,0);
        // Only mixed pixels can distinguish the unweighted control.
        if (!flat(id,edge8)) {
          const auto wrong=dense(raw,p,sky,edge8,view,true);
          stats.bad_average+=wrong.rgba!=ref.rgba;
          stats.bad_linear+=wrong.linear!=ref.linear;
        }
      }
    }
  }
};

void projected(const Exposure& e,FrameState& s,Cost& w) {
  Batch<8,true> batch;
  w.scratch_bytes=sizeof(batch)+sizeof(Cell)+sizeof(Paint)+4*sizeof(int)+2*sizeof(Word);
  std::vector<Received> unused;
  Observer oracle{s.truth,unused,false};
  for (Word id=0;id<cells;++id) {
    if (!e.cold && !(id%cols)) s.row(id/cols);
    const Word roles=e.current[id];
    const bool static_only=!e.cold && !roles && !e.previous[id];
    if (static_only && !s.intersects(id)) { ++w.skipped; continue; }
    ++w.emitted;
    const Word absent=255u^roles, gap=absent&-absent, schedule=roles|gap;
    const auto before=w.sites;
    const Word shared=batch.draw(e,id,0,schedule,w,oracle);
    if (static_only) {
      ++s.stats.extra_cells;
      s.stats.extra_sites+=w.sites-before;
    } else ++s.stats.overlay_cells;
    auto& tile=s.tile;
    tile.broadcast=0;
    for (Word k=0;k<steps;++k) {
      const Word bit=1u<<k;
      const bool fresh=schedule&bit;
      const bool single=shared&(fresh ? bit : gap);
      if (single) tile.broadcast|=bit;
      for (Word i=0;i<(single ? 1u : 16u);++i) {
        tile.data[k][i]=fresh ? batch.pack(k,i,w) : tile.get(std::countr_zero(gap),i);
        ++s.stats.packed;
        w.held_reads+=!fresh;
        if (!k) tile.owners[i]=batch.states[0][i].entity;
      }
    }
    s.emit(id,static_only);
  }
  check(w.emitted+w.skipped==cells,"view coverage");
}
} // namespace edge
} // namespace

void Backdrop::compare(const Frame& frame,render::tier0::ThreadPool& pool,
                       const shutter::Background& bg,const Exposure* e,Gate* gate,
                       int position,int edge8) {
  using namespace shutter;
  check(bool(e)!=bool(gate),"one cross-layer producer required");
  const bool cold=!e || e->cold;
  check(cold || (receiver.size()==pixels && last.size()==pixels),"missing view receiver");
  receiver.resize(pixels);
  last.resize(pixels);
  Truth truth;
  Result stock;
  truth.build(frame,pool,stock,bg,steps);
  const auto labels=e ? e->labels : gate->labels();
  check(labels.size()==frame[0].draws.size(),"view opening domain");
  for (Word i=0;i<labels.size();++i) check(labels[i]==frame[0].draws[i].entity,"view opening labels");
  edge::FrameState state{{},{},{},*this,truth,labels,bg,edge8};
  auto& a=state.stats;
  Cost work;
  if (e) {
    edge::projected(*e,state,work);
  } else {
    Word next=0;
    const auto producer=gate->roll(pool,[&](const Band& band) {
      check(band.y==next && next<rows,"view row order");
      for (const auto& m:band.needed) check(m.size()==cols/16,"view carry mask");
      auto feed=[&](Word id,Word k,bool uniform,const auto& runs,const auto& owners) {
        auto& tile=state.tile;
        if (!k) tile.broadcast=0;
        if (uniform) tile.broadcast|=1u<<k;
        for (Word i=0;i<(uniform ? 1u : 16u);++i) {
          tile.data[k][i]=runs[i].raw;
          if (!k) tile.owners[i]=owners[i];
          ++a.packed;
        }
        if (k==7) state.emit(id,false);
      };
      consume<Replay::Wide,true>(band,frame,truth,bg,work,labels,feed);
      ++next;
    },BandProof::Wide);
    check(producer.accepted && next==rows && a.tiles==cells,"incomplete view roll");
    std::cout<<"correlated wide_proof_B="<<producer.proof_bytes()
             <<" producer_peak_B="<<producer.peak_bytes<<std::endl;
  }
  state.verify(e);
  const auto scratch=work.scratch_bytes+sizeof(edge::Tile)+sizeof(edge::Accum)+sizeof(state.changed);
  std::cout<<"correlated frame="<<position<<" edge8="<<edge8<<" cold="<<cold
           <<" sites="<<work.sites<<" overlay_cells="<<a.overlay_cells
           <<" extra_cells="<<a.extra_cells<<" extra_sites="<<a.extra_sites
           <<" rows="<<a.intervals<<" span_pixels="<<a.area<<" damage_tests="<<a.tests
           <<" guarded="<<a.guarded<<" view_only="<<a.pick_only
           <<" input_B="<<(e ? work.source_bytes() : work.input_bytes()+work.index_bytes())
           <<" local_raw_B="<<a.packed*sizeof(Raw)<<" scratch_B="<<scratch
           <<" resident_B="<<capacity(receiver)+labels.size_bytes()
           <<" oracle_B="<<stock.oracle_bytes+capacity(last)
           <<" writes="<<a.writes<<" folds="<<a.shades<<" shared_cells="<<a.compact
           <<" closures="<<a.closures<<" tone_maps="<<a.tone<<" mixed="<<a.mixed
           <<" four_taps="<<a.samples<<" fallback="<<a.fallback
           <<" stale_rgba="<<a.stale<<" stale_pick="<<a.stale_pick
           <<" broadcast_rgba="<<a.bad_flat<<" broadcast_pick="<<a.bad_flat_pick
           <<" unweighted_linear="<<a.bad_linear<<" unweighted_rgba="<<a.bad_average<<std::endl;
  EXPECT_EQ(a.samples,4*a.mixed);
  EXPECT_GT(a.mixed,0u);
  EXPECT_GT(a.compact,0u);
  EXPECT_GT(a.bad_flat,0u);
  if (cold) {
    EXPECT_EQ(a.writes,pixels);
  } else {
    EXPECT_GT(a.stale,0u);
    EXPECT_GT(a.stale_pick,0u);
    EXPECT_LT(a.writes,pixels);
    EXPECT_LT(a.extra_sites,pixels);
  }
  previous=edge8;
}
