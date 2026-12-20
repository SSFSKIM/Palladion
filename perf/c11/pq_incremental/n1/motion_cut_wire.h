// Private row transport; this is supplementary geometry, not Y5.
#pragma once
#include "motion_cut.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace palladion::pq::motion::cut::wire {
static_assert(width==1920 && height==1080);
using BytesView=std::span<const uint8_t>;

struct Counts {
  size_t rows=0,edges=0,bytes=0,largest=0;
};

class Encoder {
  Counts w;
  std::vector<uint8_t> out;
 public:
  const Counts& cost() const { return w; }
  BytesView encode(uint32_t y,std::span<const Edge> src) {
    if (y>=rows || src.size()>4*width) throw std::runtime_error("invalid cut strip");
    const uint16_t header[]={uint16_t(y),uint16_t(src.size())};
    out.resize(sizeof(header)+src.size_bytes());
    std::memcpy(out.data(),header,sizeof(header));
    if (!src.empty()) std::memcpy(out.data()+sizeof(header),src.data(),src.size_bytes());
    ++w.rows;
    w.edges+=src.size();
    w.bytes+=out.size();
    w.largest=std::max(w.largest,out.size());
    return out;
  }
  void report(int position,int k,size_t stock) const {
    if (w.rows!=rows) throw std::runtime_error("missing cut strips");
    if (position<0) return;
    std::cout<<"cut_wire frame="<<position<<" k="<<k<<" edges="<<w.edges
             <<" stock_B="<<stock<<" direct_B="<<w.edges*sizeof(Edge)
             <<" wire_B="<<w.bytes<<" max_packet_B="<<w.largest<<std::endl;
  }
};

inline uint32_t decode(BytesView bytes,auto&& emit) {
  uint16_t header[2];
  if (bytes.size()<sizeof(header)) throw std::runtime_error("short cut header");
  std::memcpy(header,bytes.data(),sizeof(header));
  bytes=bytes.subspan(sizeof(header));
  if (bytes.size()!=header[1]*sizeof(Edge)) throw std::runtime_error("cut size mismatch");
  while (!bytes.empty()) {
    Edge e;
    std::memcpy(&e,bytes.data(),sizeof(e));
    emit(e);
    bytes=bytes.subspan(sizeof(e));
  }
  return header[0];
}
} // namespace palladion::pq::motion::cut::wire
