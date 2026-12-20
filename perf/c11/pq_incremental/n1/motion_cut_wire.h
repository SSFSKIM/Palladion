// Private strip transport of supplementary geometry, never a substitute
// for stock Y5. The ordered input can expire at encode() return. The
// returned bytes are borrowed until the next encode on that instance.
#pragma once
#include "motion_cut.h"
#include <algorithm>
#include <bit>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace palladion::pq::motion::cut::wire {
static_assert(width==1920 && height==1080 && render::tier0::kMaxPaints==65536);
using BytesView=std::span<const uint8_t>;

struct Counts {
  size_t rows=0,edges=0,bytes=0,largest=0;
  size_t tests=0,groups=0,runs=0,vertical=0,longest=0;
  size_t repeated=0,chained=0,lines=0,paints=0,alphas=0;
  size_t moved=0,peak=0,empty=0;
};

namespace packet {
using U=uint32_t;
// LE16 strip and expanded count, then one descriptor per address
// group. Low 13 bits = x and local row. A preceding Run word stores
// (count-2):11 and stride:2. Mode 6 is reserved. No previous strip.
enum Mode : U { Repeat, Forward, Backward, Line, Opaque, Literal, Run=7 };
inline constexpr int dx[4]={1,-1,0,1},dy[4]={0,1,1,1};
inline U bits(float f) { return std::bit_cast<U>(f); }
inline bool point(float x,float y,float u,float v) {
  return bits(x)==bits(u) && bits(y)==bits(v);
}
inline bool paint(const Edge& a,const Edge& b) {
  return a.ordinal==b.ordinal && bits(a.opacity)==bits(b.opacity);
}
inline bool same(const Edge& a,const Edge& b) {
  return paint(a,b) && point(a.x0,a.y0,b.x0,b.y0) && point(a.x1,a.y1,b.x1,b.y1);
}

struct Group {
  const Edge* head;
  U size=1,stride=0;
  bool append(const Edge& e) {
    const int x=e.x-head->x,y=e.y-head->y;
    if (size==1) {
      if (!y && x==1) stride=0;
      else if (y==1 && x>=-1 && x<=1) stride=U(2+x);
      else return false;
    } else if (x!=dx[stride]*int(size) || y!=dy[stride]*int(size)) return false;
    if (!same(*head,e)) return false;
    ++size;
    return true;
  }
};

struct Reader {
  BytesView bytes;
  Edge e{};
  U word() {
    if (bytes.size()<2) throw std::runtime_error("short cut packet");
    const U value=bytes[0]|(U(bytes[1])<<8);
    bytes=bytes.subspan(2);
    return value;
  }
  float scalar() {
    const U lo=word();
    return std::bit_cast<float>(lo|(word()<<16));
  }
  void key(U mode,bool first) {
    if (mode>Literal || (first && mode<Opaque)) throw std::runtime_error("bad cut prediction");
    if (mode==Repeat) return;
    if (mode>=Opaque) {
      e.ordinal=word();
      e.opacity=mode==Opaque ? 1.f : scalar();
    }
    if (mode==Forward) {
      e.x0=e.x1; e.y0=e.y1;
    } else {
      if (mode==Backward) { e.x1=e.x0; e.y1=e.y0; }
      e.x0=scalar(); e.y0=scalar();
    }
    if (mode!=Backward) { e.x1=scalar(); e.y1=scalar(); }
  }
};
} // namespace packet

// Delivers the original emitter order, including signed zeros. The
// callback borrows one Edge at a time. Discard the whole strip on error.
inline uint32_t decode(BytesView bytes,auto&& emit) {
  using namespace packet;
  Reader in{bytes};
  const U strip=in.word(),count=in.word();
  if (strip>=rows || count>4*width) throw std::runtime_error("bad cut header");
  for (U left=count;left;) {
    U word=in.word(),n=1,s=0;
    if ((word>>13)==Run) {
      n=2+((word&8191)>>2);
      s=word&3;
      word=in.word();
    }
    const int x=word&2047,r=(word>>11)&3;
    const int last=x+dx[s]*int(n-1);
    if (n>left || x>=int(width) || last<0 || last>=int(width) || r+dy[s]*int(n-1)>=4)
      throw std::runtime_error("bad cut run");
    in.key(word>>13,left==count);
    for (int i=0;i<int(n);++i) {
      in.e.x=uint16_t(x+i*dx[s]);
      in.e.y=uint16_t(4*strip+r+i*dy[s]);
      emit(static_cast<const Edge&>(in.e));
    }
    left-=n;
  }
  if (!in.bytes.empty()) throw std::runtime_error("trailing cut data");
  return strip;
}

class Encoder {
  Counts w;
  std::vector<uint8_t> out;
  void room(size_t n) {
    if (out.size()+n<=out.capacity()) return;
    const size_t previous=out.capacity();
    w.moved+=out.size();
    out.reserve(std::max(2*previous,out.size()+n));
    w.peak=std::max(w.peak,previous+out.capacity());
  }
  void word(uint32_t v) {
    out.push_back(uint8_t(v));
    out.push_back(uint8_t(v>>8));
  }
  void scalar(float v) {
    const auto b=packet::bits(v);
    word(b); word(b>>16);
  }
  void send(const packet::Group& g,const Edge* prev) {
    using namespace packet;
    const auto& e=*g.head;
    Mode mode;
    if (!prev || !paint(*prev,e)) mode=bits(e.opacity)==bits(1.f) ? Opaque : Literal;
    else if (same(*prev,e)) mode=Repeat;
    else if (point(prev->x1,prev->y1,e.x0,e.y0)) mode=Forward;
    else if (point(prev->x0,prev->y0,e.x1,e.y1)) mode=Backward;
    else mode=Line;

    ++w.groups;
    w.longest=std::max(w.longest,size_t(g.size));
    room((g.size>1 ? 4 : 2)+(mode>=Opaque ? 2 : 0)+(mode==Literal ? 4 : 0)+
         (mode==Repeat ? 0 : mode==Forward || mode==Backward ? 8 : 16));
    if (g.size>1) {
      ++w.runs;
      w.vertical+=g.stride!=0;
      word((Run<<13)|((g.size-2)<<2)|g.stride);
    }
    word((mode<<13)|((e.y%4)<<11)|e.x);
    if (mode==Repeat) { ++w.repeated; return; }
    if (mode>=Opaque) {
      ++w.paints;
      word(e.ordinal);
      if (mode==Literal) { scalar(e.opacity); ++w.alphas; }
    }
    if (mode==Forward || mode==Backward) ++w.chained;
    else ++w.lines;
    if (mode!=Forward) { scalar(e.x0); scalar(e.y0); }
    if (mode!=Backward) { scalar(e.x1); scalar(e.y1); }
  }
 public:
  const Counts& cost() const { return w; }
  BytesView encode(uint32_t y,std::span<const Edge> src) {
    if (y>=rows || src.size()>4*width) throw std::runtime_error("invalid cut strip");
    out.clear();
    room(4);
    word(y); word(uint32_t(src.size()));
    const Edge* prev=nullptr;
    packet::Group g{nullptr};
    for (const auto& e:src) {
      if (e.x>=width || e.y/4!=y || e.ordinal>=render::tier0::kMaxPaints)
        throw std::runtime_error("invalid cut address or ordinal");
      if (g.head) {
        ++w.tests;
        if (g.append(e)) continue;
        send(g,prev);
        prev=g.head;
      }
      g={&e};
    }
    if (g.head) send(g,prev);
    ++w.rows;
    w.empty+=src.empty();
    w.edges+=src.size();
    w.bytes+=out.size();
    w.largest=std::max(w.largest,out.size());
    return out;
  }
  void report(int position,int k,size_t stock) const {
    const size_t control=4*w.rows+2*(w.groups+w.runs);
    const size_t geometry=16*w.lines+8*w.chained,style=2*w.paints+4*w.alphas;
    if (w.rows!=rows || w.bytes!=control+geometry+style || w.groups!=w.lines+w.chained+w.repeated)
      throw std::runtime_error("cut wire accounting");
    if (position<0) return;
    std::cout<<"cut_wire frame="<<position<<" k="<<k<<" edges="<<w.edges
             <<" stock_B="<<stock<<" direct_B="<<w.edges*sizeof(Edge)
             <<" wire_B="<<w.bytes<<" control_B="<<control<<" endpoints_B="<<geometry
             <<" paint_B="<<style<<" empty="<<w.empty<<" groups="<<w.groups
             <<" probes="<<w.tests<<" runs="<<w.runs<<" row_steps="<<w.vertical
             <<" longest="<<w.longest<<" repeat="<<w.repeated<<" chained="<<w.chained
             <<" lines="<<w.lines<<" paints="<<w.paints<<" alphas="<<w.alphas
             <<" growth_B="<<w.moved<<" max_packet_B="<<w.largest
             <<" encoder_peak_B="<<sizeof(*this)+sizeof(packet::Group)+sizeof(const Edge*)+w.peak
             <<" decoder_B="<<sizeof(packet::Reader)<<" callbacks="<<w.edges<<std::endl;
  }
};
} // namespace palladion::pq::motion::cut::wire
