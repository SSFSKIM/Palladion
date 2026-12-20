// Private test utilities, single translation unit. The input to either
// consumer is candidate membership, not the oracle's changed bitmap.
#pragma once
#include "opening.h"
#include "no_view_fold.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <stdexcept>
#include <vector>

namespace palladion::pq::split {
using namespace render::tier0;
namespace fold = no_view_fold::detail;
using U = std::uint32_t;
using Raw = opening::Record;
using Page = opening::Page;
using RGB = no_view_fold::RGB;
using Truth = std::array<Page,8>;
using Batch = std::array<Page,4>;
using State = fold::Compact;
constexpr U missing=UINT32_MAX, early=0x0e, late=0xf0, high=1u<<31;
constexpr U bit(U i) { return 1u<<i; }
inline uint16_t pack(float x) { return std::bit_cast<uint16_t>(_Float16(x)); }
inline void require(bool ok,const char* message) {
  if (!ok) throw std::runtime_error(message);
}

struct Job { U id, role; Page base; };
struct Input {
  std::vector<Job> jobs;
  std::vector<U> index=std::vector<U>(64800,missing);
  std::array<std::vector<Paint>,8> paints;
  void open(const retained::View& v, const opening::Probe& a) {
    for (U t=0;t<v.columns.size();++t) for (U b=0;b<8;++b) {
      if (!(v.columns[t]&bit(b))) continue;
      const U id=8*t+b;
      index.at(id)=U(jobs.size());
      Job job{id,0,{}};
      for (U l=0;l<32;++l) job.base[l]=a.record(t%30*64+b*8+l%8,t/30*4+l/8);
      jobs.push_back(job);
    }
  }
  void add(U k,std::span<const Paint> colors,std::span<const U> pages) {
    paints.at(k).assign(colors.begin(),colors.end());
    for (U id:pages) {
      auto& role=jobs.at(index.at(id)).role;
      require(!(role&bit(k)),"duplicate candidate");
      role|=bit(k);
    }
  }
};

// Each posting applies to its entire 4x4 cell. Preserve the wide tile's
// classification, paint order, original data offset and point sampling.
struct Post { U rank_op, offset; };
struct Program {
  std::vector<U> starts;
  std::vector<Post> posts;
  U sample_bits=0;
  void project(const retained::View& v) {
    require(v.wide_w==64 && v.tiles.size()==8100*4 && starts.empty(),"program layout");
    sample_bits=v.sample_bits;
    starts.reserve(129601);
    posts.reserve(79140);
    for (U t=0;t<8100;++t) {
      const auto* h=v.tiles.data()+4*t;
      Post cells[16][16];
      U counts[16]{};
      for (size_t j=h[0];j<size_t(h[0])+h[1];++j) {
        const U w=v.commands.at(2*j), op=w&15, lo=(w>>4)&63, hi=(w>>10)&63;
        require(lo%4==0 && hi%4==3 && hi>=lo && op>=kOpFill && op<=kOpAlpha,"bad span");
        const U stride=op==kOpMask ? 8 : op==kOpAlpha ? 2 : 0;
        for (U i=lo/4;i<=hi/4;++i) {
          const size_t base=stride ? size_t(h[2])+v.commands.at(2*j+1)+(4*i-lo)*stride : 0;
          require(counts[i]<16 && base+4*stride<=v.data.size() && base<=UINT32_MAX,"cell bound");
          cells[i][counts[i]++]={(w&0xffff0000u)|op,U(base)};
        }
      }
      for (U i=0;i<16;++i) {
        starts.push_back(U(posts.size())|((h[3]&bit(i))?high:0));
        posts.insert(posts.end(),cells[i],cells[i]+counts[i]);
      }
    }
    starts.push_back(U(posts.size()));
    require(posts.size()<=79140,"draw-row posting bound");
  }
};

struct Work {
  size_t cells=0, complex=0, stages=0, words=0, paints=0, sites=0;
  U max_posts=0, max_words=0;
  bool operator==(const Work&) const = default;
};

namespace mirror {
#include "pq-split-state.inc"
struct Local {
  U commands[32], data[512];
  Paint palette[4][16];
};
struct Tile { const U *commands,*data; const Paint* paints; };

inline Raw pixel(Tile fb, U count, bool simple, int lx, int ly, const int* sb) {
  const U first=0, dbase=0;
  Pixel s;
#include "pq-split-pixel.inc"
  Raw raw;
  for (U i=0;i<4;++i) {
    raw[i]=pack(acc[i]);
    raw[i+4]=pack(1.f-s.t[i]);
  }
  return raw;
}
} // namespace mirror

// All arms share this traversal, not resolved results. The batch scratch
// dies in the callback; only the selected cut representation escapes.
struct Raster {
  const Input& in;
  const Program& program;
  const std::vector<U>& data;
  Work work{};

  void operator()(U j, U start, U end, Batch& out) {
    const auto& job=in.jobs[j];
    int sb[4];
    for (U i=0;i<4;++i) sb[i]=int((program.sample_bits>>(8*i))&255);
    for (U side=0;side<2;++side) {
      const U cell=2*job.id+side;
      const U entry=program.starts.at(cell), first=entry&~high;
      const U count=(program.starts.at(cell+1)&~high)-first;
      const bool simple=!(entry&high);
      ++work.cells;
      work.complex+=!simple;
      work.stages+=count;
      work.max_posts=std::max(work.max_posts,count);
      mirror::Local tmp;
      U n=0;
      for (U i=0;i<count;++i) {
        const auto [w,off]=program.posts[first+i];
        const U op=w&15, words=op==kOpMask ? 32 : op==kOpAlpha ? 8 : 0;
        tmp.commands[2*i]=(i<<16)|(3u<<10)|op;
        tmp.commands[2*i+1]=n;
        if (words) std::copy_n(data.data()+off,words,tmp.data+n);
        n+=words;
        for (U k=start;k<end;++k) if (job.role&bit(k)) {
          tmp.palette[k-start][i]=in.paints[k].at(w>>16);
          ++work.paints;
        }
      }
      work.words+=n;
      work.max_words=std::max(work.max_words,n);
      for (U k=start;k<end;++k) if (job.role&bit(k)) {
        const mirror::Tile tile{tmp.commands,tmp.data,tmp.palette[k-start]};
        for (int y=0;y<4;++y) for (int x=0;x<4;++x)
          out[k-start][8*y+4*side+x]=mirror::pixel(tile,count,simple,x,y,sb);
        work.sites+=16;
      }
    }
  }
};

// Independent run scan on dense stock records. The tested paths below
// instead append one raw record at a time across a real storage cut.
inline no_view_fold::Sample reference(const Truth& t,U lane,const RGB& bg) {
  RGB closed{};
  U splits=0;
  for (U begin=0;begin<8;) {
    const Raw& raw=t[begin][lane];
    U end=begin+1;
    RGB sum=bg;
    while (end<8 && raw==t[end][lane]) {
      for (U c=0;c<3;++c) sum[c]+=bg[c];
      ++end;
    }
    const float n=float(end-begin);
    for (U c=0;c<3;++c) closed[c]+=(n/8.f)*fold::light(raw,c,sum[c],n);
    if (end<8) splits|=bit(end);
    begin=end;
  }
  no_view_fold::Traffic discard;
  return fold::picture(closed,splits,discard,0);
}

inline void append(State& s,const Raw& raw,U k,U& splits,const RGB& bg) {
  if (s.raw==raw) ++s.length;
  else {
    splits|=bit(k);
    fold::emit(s.closed,s.raw,s.length,bg);
    s.raw=raw;
    s.length=1;
  }
}

struct Cost {
  size_t base=0, masks=0, raws=0, states=0, output=0, capacity=0;
  size_t bytes() const { return 16*base+2*(4*masks+16*raws+32*states); }
  size_t peak() const { return 4*masks+16*raws+32*states; }
  friend std::ostream& operator<<(std::ostream& out, const Cost& t) {
    return out<<"{opening="<<t.base<<" masks="<<t.masks<<" raw="<<t.raws<<" state="<<t.states
              <<" cut_B="<<t.peak()<<" cap_B="<<t.capacity<<" IO_B="<<t.bytes()<<'}';
  }
};

// Sequential bitmaps in job order, values in lane order. Serial CPU
// control: no GPU rank/prefix construction or random access is assumed.
template<class T> struct Stream {
  std::vector<T> payload;
  size_t cursor=0;
  void push(const T& x) { payload.push_back(x); }
  const T& pull() { return payload.at(cursor++); }
  size_t size() const {
    require(cursor==payload.size(),"unconsumed cut");
    return cursor;
  }
};

struct Tape {
  Stream<U> masks;
  Stream<Raw> raw;
  Stream<State> states;
  void charge(Cost& c) const {
    c.masks+=masks.size();
    c.raws+=raw.size();
    c.states+=states.size();
    c.capacity+=4*masks.payload.capacity()+16*raw.payload.capacity()+32*states.payload.capacity();
  }
};

enum class Mode { Overrides, EarlyOnly, FullState, Hybrid };

struct Report {
  size_t q=0,d=0,i=0,holes=0,one=0,many=0,held=0,partial=0;
  Work w{};
  Cost all,early_only,full,hybrid;
  friend std::ostream& operator<<(std::ostream& o,const Report& r) {
    const auto& w=r.w;
    return o<<"Q="<<r.q<<" D="<<r.d<<" I="<<r.i<<" R="<<r.holes
            <<" partial_pages="<<r.partial<<" early_lanes_0_1_2plus="<<r.held<<','<<r.one<<','<<r.many
            <<" cells="<<w.cells<<" complex="<<w.complex<<" posts="<<w.stages
            <<" coverage_words="<<w.words<<" staged_paints="<<w.paints
            <<" max_posts="<<w.max_posts<<" max_words="<<w.max_words
            <<" overrides"<<r.all<<" early_only"<<r.early_only
            <<" full_state"<<r.full<<" hybrid"<<r.hybrid;
  }
};

// One control stores exact lane overrides for both batches before the
// final gather. The others finish a page as soon as its last batch is
// known. No simultaneous later planes; Truth is read by checks only.
template<class Render>
Cost run(Mode mode, const Input& in, const std::vector<Truth>& truth, const RGB& bg,
         Render& render, Report& report) {
  const bool all = mode==Mode::Overrides;
  Tape cut[2];
  Cost cost;
  const auto check_raw=[](const Raw& a,const Raw& b,U p,U k) {
    if (a!=b) fold::fail("split raw",p,k);
  };
  // Each packet has one mask per candidate step. A 1 bit denotes an
  // exact raw difference, including point alpha. Noncandidates use opening.
  auto store=[&](Tape& tape,const Job& job,const Batch& batch,U lo,U hi) {
    const Page anchor=job.base;
    cost.base+=32; // one opening read per lane, shared across comparisons
    for (U k=lo;k<hi;++k) if (job.role&bit(k)) {
      U mask=0;
      for (U l=0;l<32;++l) {
        const auto& value=batch[k-lo][l];
        if (value!=anchor[l]) {
          mask|=bit(l);
          tape.raw.push(value);
        }
      }
      if (all && mask) ++report.d;
      tape.masks.push(mask);
    }
  };
  auto load=[&](Tape& tape,const Job& job,Batch& batch,U* present,U lo,U hi) {
    for (U k=lo;k<hi;++k) if (job.role&bit(k)) {
      const U mask=present[k]=tape.masks.pull();
      for (U l=0;l<32;++l) if (mask&bit(l)) batch[k-lo][l]=tape.raw.pull();
    }
  };

  for (U pass=0;pass<(all ? 3u : 2u);++pass) {
    for (U j=0;j<in.jobs.size();++j) {
      const Job& job=in.jobs[j];
      const bool a=job.role&early, b=job.role&late;
      const bool crosses=a && b;
      const bool first=pass==0;
      if (first && !a) continue;
      if (pass==1 && (all ? !b : (a && !b))) continue;
      const U lo=first ? 1 : 4, hi=first ? 4 : 8;
      Batch left{},right{};
      if (pass<2 && (first || b)) {
        auto& tmp=first ? left : right;
        render(j,lo,hi,tmp);
        for (U k=lo;k<hi;++k) if (job.role&bit(k))
          for (U l=0;l<32;++l)
            check_raw(tmp[k-lo][l],truth[j][k][l],32*job.id+l,k);
        if (all || (first && crosses && mode==Mode::EarlyOnly)) {
          store(cut[pass],job,tmp,lo,hi);
          continue;
        }
      }
      const bool resume=!all && !first && crosses;
      const bool restore=resume && mode!=Mode::EarlyOnly;
      const bool save=!all && first && crosses;
      U present[8];
      std::fill_n(present,8,~0u);
      if (all || (resume && mode==Mode::EarlyOnly)) {
        // Reconstruct missing lanes from the single final opening load.
        load(cut[0],job,left,present,1,4);
      }
      if (all) {
        load(cut[1],job,right,present,4,8);
      }
      // For hybrid only: 000 = opening, one set bit = that step's
      // standalone raw record, >=2 bits = compact state. Separate packed
      // streams avoid alignment holes; no early split bits are needed.
      U diff[3]{};
      if (restore && mode==Mode::Hybrid)
        for (U k=1;k<4;++k) if (job.role&bit(k)) diff[k-1]=cut[0].masks.pull();
      for (U l=0;l<32;++l) {
        const U p=job.id*32+l;
        const Truth& ref=truth[j];
        const U flags=U(bool(diff[0]&bit(l))) | (U(bool(diff[1]&bit(l)))<<1) |
                      (U(bool(diff[2]&bit(l)))<<2);
        const bool carried=restore && (mode==Mode::FullState || std::popcount(flags)>=2);
        const bool need_base=!carried || (job.role&late)!=late;
        Raw base{};
        if (need_base) {
          base=job.base[l];
          ++cost.base;
          check_raw(base,ref[0][l],p,0);
        }
        State state{base,{},1};
        U splits=0;
        if (carried) {
          state=cut[0].states.pull();
          check_raw(state.raw,ref[3][l],p,3);
        } else {
          // Classify before closing any run: a zero/single override
          // reconstructs entirely in the second batch, not both.
          if (save && mode==Mode::Hybrid) {
            U differences=0;
            Raw lone{};
            for (U k=1;k<4;++k) if ((job.role&bit(k)) && left[k-1][l]!=base) {
              ++differences;
              diff[k-1]|=bit(l);
              lone=left[k-1][l];
            }
            report.held+=differences==0;
            report.one+=differences==1;
            report.many+=differences>=2;
            if (differences==1) cut[0].raw.push(lone);
            if (differences<2) continue;
          }
          for (U k=1;k<4;++k) {
            Raw value=base;
            if (restore) {
              if (flags&bit(k-1)) value=cut[0].raw.pull();
            } else if ((job.role&bit(k)) && (present[k]&bit(l))) value=left[k-1][l];
            check_raw(value,ref[k][l],p,k);
            append(state,value,k,splits,bg);
          }
          if (save) {
            U expected=0;
            for (U k=1;k<4;++k) if (ref[k][l]!=ref[k-1][l]) expected|=bit(k);
            if (splits!=expected) fold::fail("prefix splits",p,3);
            cut[0].states.push(state);
            continue;
          }
        }
        for (U k=4;k<8;++k) {
          const Raw& value=((job.role&bit(k)) && (present[k]&bit(l))) ? right[k-4][l] : base;
          check_raw(value,ref[k][l],p,k);
          append(state,value,k,splits,bg);
        }
        fold::emit(state.closed,state.raw,state.length,bg);
        no_view_fold::Traffic count;
        const auto got=fold::picture(state.closed,splits,count,p);
        const auto want=reference(ref,l,bg);
        if (splits!=(want.splits & (carried ? late : 0xffu))) fold::fail("split boundary",p,7);
        fold::check_color("split",p,got,want);
        ++cost.output;
      }
      if (save && mode==Mode::Hybrid)
        for (U k=1;k<4;++k) if (job.role&bit(k)) cut[0].masks.push(diff[k-1]);
    }
  }
  for (const Tape& t:cut) t.charge(cost);
  require(cost.output==32*in.jobs.size(),"output cardinality");
  return cost;
}

template<class Render>
Report exercise(const Input& in,const std::vector<Truth>& truth,const RGB& bg,Render render) {
  require(in.jobs.size()==truth.size(),"oracle shape");
  Report r;
  size_t early_q=0, batch_pages=0;
  for (const auto& job:in.jobs) {
    const bool a=job.role&early,b=job.role&late;
    if (a && b) early_q+=std::popcount(job.role&early);
    r.q+=std::popcount(job.role);
    r.partial+=job.role && job.role!=(early|late);
    r.i+=a && b;
    r.holes+=a && b && (job.role&late)!=late;
    batch_pages+=unsigned(a)+unsigned(b);
  }
  auto arm=[&](Mode mode) {
    if constexpr (requires { render.work; }) render.work={};
    auto cost=run(mode,in,truth,bg,render,r);
    if constexpr (requires { render.work; }) {
      if (mode==Mode::Overrides) r.w=render.work;
      require(render.work==r.w && r.w.sites==32*r.q,"different cell work");
    }
    return cost;
  };
  r.all=arm(Mode::Overrides);
  r.early_only=arm(Mode::EarlyOnly);
  r.full=arm(Mode::FullState);
  r.hybrid=arm(Mode::Hybrid);
  const size_t sites=32*in.jobs.size();
  require(r.all.masks==r.q && r.all.base==sites+32*batch_pages &&
          r.early_only.masks==early_q && r.early_only.base==sites+32*r.i &&
          r.full.states==32*r.i && r.full.base==sites+32*r.holes &&
          r.held+r.one+r.many==32*r.i && r.hybrid.masks==early_q &&
          r.hybrid.states==r.many && r.hybrid.raws==r.one &&
          r.hybrid.bytes()<=r.early_only.bytes(),"boundary counts");
  return r;
}

inline Report compare(const Input& in,const Program& program,const std::vector<U>& data,
                      const std::vector<Truth>& truth,const RGB& bg) {
  auto r=exercise(in,truth,bg,Raster{in,program,data});
  if (!r.holes) require(r.hybrid.base==r.full.base+32*r.i-r.many,"opening replay counts");
  std::cout<<"program_posts="<<program.posts.size()
           <<" projected_B="<<program.posts.capacity()*sizeof(Post)+program.starts.capacity()*sizeof(U)
           <<" sites="<<r.w.sites<<'\n';
  return r;
}
} // namespace palladion::pq::split
