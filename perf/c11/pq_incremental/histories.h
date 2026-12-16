// A deterministic routing challenge on the same ordered trace. One
// CPU thread, no scheduling or communication latency measurements.
#pragma once
#include "realization.h"

namespace palladion::pq {
struct Bank {
  std::array<std::unique_ptr<Owned>,16> lanes;
  size_t limit,live{},peak{},cross{},hit_bytes{};
  Weight made;
  explicit Bank(size_t per_lane) : limit(16*per_lane) {
    for (auto& p:lanes) {
      p=std::make_unique<Owned>(per_lane);
      live+=p->live();
    }
    peak=live;
  }
  void visit(unsigned lane,unsigned worker,Key k,const Blob& bytes,size_t amount) {
    auto& p=*lanes.at(lane);
    live-=p.live();
    if (p.read(k,bytes,amount)) {
      hit_bytes+=bytes.size();
      if (lane!=worker) cross+=bytes.size();
    } else made.add(amount);
    live+=p.live();
    peak=std::max(peak,live);
    require(peak<=limit,"worker budget");
  }
  void print() const {
    uint64_t copies=0,evictions=0,bypass=0;
    for (auto& p:lanes) { copies+=p->copies; evictions+=p->evictions; bypass+=p->bypass; }
    made.print();
    std::cout<<'\t'<<copies<<'\t'<<evictions<<'\t'<<bypass<<'\t'<<peak<<'\t'<<hit_bytes<<'\t'<<cross;
  }
};

struct Histories {
  std::array<Recent,16> local;
  Bank divided{512u<<10}, replicated{8u<<20}, sharded{512u<<10};
  unsigned worker{};
  Weight total, baseline;
  void frame(unsigned w) {
    worker=w;
    local.at(w).frame();
  }
  void observe(unsigned slot,Key input,Key post,const Blob& bytes,size_t amount,unsigned compact=~0u) {
    total.add(amount);
    if (local[worker].visit(slot,post,amount,compact)) baseline.add(amount);
    divided.visit(worker,worker,input,bytes,amount);
    replicated.visit(worker,worker,input,bytes,amount);
    sharded.visit(input.bytes[0]&15,worker,input,bytes,amount);
  }
  void print(const char* phase,const char* stage,unsigned block) const {
    std::cout<<"W\t"<<phase<<'\t'<<stage<<'\t'<<block;
    total.print(); baseline.print();
    divided.print(); replicated.print(); sharded.print();
    std::cout<<'\n';
  }
};
} // namespace palladion::pq
