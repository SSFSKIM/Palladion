// Private one-producer measurement only; not a shared cache.
#pragma once
#include "consumer.h"
#include "palladion/curve/flatten.h"
#include <iostream>
#include <list>
#include <map>
#include <memory_resource>
#include <set>

namespace palladion::pq {
using Key = ir::Hash;
using Blob = std::vector<uint8_t>;
template<class T> void put(Blob& v, const T& x) {
  static_assert(std::is_trivially_copyable_v<T>);
  auto p=reinterpret_cast<const uint8_t*>(&x);
  v.insert(v.end(),p,p+sizeof(T));
}
template<class T> void sequence(Blob& v,const std::vector<T>& xs) {
  put(v,uint64_t(xs.size()));
  if (xs.empty()) return;
  auto p=reinterpret_cast<const uint8_t*>(xs.data());
  v.insert(v.end(),p,p+xs.size()*sizeof(T));
}
Affine affine(const scene::Affine2& x) { return {x[0],x[1],x[2],x[3],x[4],x[5]}; }

// Fixed dimensions, tolerance, sample pattern, mode and arithmetic per
// instance. Never persist or share across contexts. Before stroke_draw.
inline Key placed(const scene::Draw2& d,float scale, size_t* bytes=nullptr) {
  static_assert(sizeof(Affine)==24 && sizeof(curve::Segment)==16 && sizeof(curve::Point)==8);
  require(d.place!=scene::Place::InView,"uncomposed key");
  Blob key;
  key.reserve(112);
  put(key,d.geometry.kind);
  put(key,d.geometry.hash.bytes);
  const Affine viewport{scale,0,0,-scale,960,540};
  put(key,viewport*affine(d.transform));
  put(key,uint8_t(d.stroke.has_value()));
  if (d.stroke) {
    put(key,d.scene_map.value_or(d.transform));
    put(key,d.stroke->width*scale);
    put(key,d.stroke->cap); put(key,d.stroke->join); put(key,d.stroke->miter_limit);
  }
  if (bytes) *bytes+=key.size();
  return ir::blake3(key);
}

// Count actual allocator requests for owned, compact copies, both
// index and recency nodes. No retained spans or description pins.
struct Meter : std::pmr::memory_resource {
  size_t live{}, peak{};
  void* do_allocate(size_t n,size_t align) override {
    void* p=std::pmr::new_delete_resource()->allocate(n,align);
    live+=n; peak=std::max(live,peak);
    return p;
  }
  void do_deallocate(void* p,size_t n,size_t align) override {
    live-=n;
    std::pmr::new_delete_resource()->deallocate(p,n,align);
  }
  bool do_is_equal(const std::pmr::memory_resource& o) const noexcept override {
    return this==&o;
  }
};

struct Weight {
  uint64_t calls{}, units{};
  void add(size_t n) { ++calls; units+=n; }
  void print() const { std::cout<<'\t'<<calls<<'\t'<<units; }
};

class Owned {
  struct Entry {
    Key key;
    std::pmr::vector<uint8_t> payload;
    Entry(Key k,Meter* resource) : key(k),payload(resource) {}
  };
  using Chain=std::pmr::list<Entry>;
  Meter memory;
  Chain queue{&memory};
  std::pmr::map<Key,Chain::iterator> by_key{&memory};
  size_t limit, fixed;
 public:
  uint64_t copies{}, evictions{}, bypass{};
  Weight made;
  explicit Owned(size_t cap) : limit(cap>sizeof(Owned) ? cap-sizeof(Owned) : 0) {
    // Calibrate this build's actual node sizes without any data.
    queue.emplace_front(Key{},&memory);
    by_key.emplace(Key{},queue.begin());
    fixed=memory.live;
    by_key.clear(); queue.clear();
    require(!memory.live && fixed<=limit,"cache nodes");
    memory.peak=0;
  }
  void clear() { by_key.clear(); queue.clear(); next(); }
  size_t live() const { return sizeof(Owned)+memory.live; }
  void next() {
    memory.peak=memory.live;
    made={}; copies=evictions=bypass=0;
  }
  bool read(Key k,const Blob& data,size_t units) {
    auto hit=by_key.find(k);
    if (hit!=by_key.end()) {
      auto it=hit->second;
      // Oracle only: every byte of every hit, even after the source died.
      require(std::ranges::equal(it->payload,data),"key aliased unequal realization");
      queue.splice(queue.begin(),queue,it);
      return true;
    }
    made.add(units);
    if (fixed+data.size()>limit) { ++bypass; return false; }
    while (memory.live+fixed+data.size()>limit) {
      by_key.erase(queue.back().key);
      queue.pop_back();
      ++evictions;
    }
    queue.emplace_front(k,&memory);
    by_key.emplace(k,queue.begin());
    auto& value=queue.front().payload;
    value.assign(data.begin(),data.end());
    copies+=value.size();
    require(memory.peak<=limit,"capacity including index");
    return false;
  }
  void print() const {
    made.print();
    std::cout<<'\t'<<copies<<'\t'<<evictions<<'\t'<<bypass<<'\t'<<sizeof(Owned)+memory.peak<<'\t'<<sizeof(Owned)+memory.live;
  }
};

// The slot and previous-work-set baselines have free retention, not
// a limit imposed to make a new cache look better.
struct Recent {
  std::set<Key> last,current;
  std::map<unsigned,Key> slots, compact;
  Weight slot,recent,intra;
  void frame() {
    if (!current.empty()) { last.swap(current); current.clear(); }
  }
  bool visit(unsigned position,Key baseline,size_t amount,unsigned index) {
    auto prev=slots.find(position);
    bool at_slot=prev!=slots.end() && prev->second==baseline;
    if (index!=~0u) {
      auto item=compact.find(index);
      at_slot=at_slot || (item!=compact.end() && item->second==baseline);
      compact[index]=baseline;
    }
    if (!at_slot) slot.add(amount);
    slots[position]=baseline;
    bool duplicate=!current.insert(baseline).second;
    if (duplicate) intra.add(amount);
    bool residual=!duplicate && !at_slot && !last.contains(baseline);
    if (residual) recent.add(amount);
    return residual;
  }
};

struct Stage : Recent {
  std::map<Key,Key> checked;
  std::set<Key> seen,outputs;
  Weight total,compulsory,lifetime,distinct_output,gain,loss;
  Owned small{1u<<20}, bounded{8u<<20}, carried{8u<<20};
  void access(unsigned position,Key k,Key baseline,const Blob& payload,size_t amount,unsigned index=~0u) {
    total.add(amount);
    auto output=ir::blake3(payload);
    auto [it,first]=checked.emplace(k,output);
    require(it->second==output,"unequal bytes across placements");
    if (first) lifetime.add(amount);
    if (seen.insert(k).second) compulsory.add(amount);
    if (outputs.insert(output).second) distinct_output.add(amount);
    bool residual=visit(position,baseline,amount,index);
    small.read(k,payload,amount);
    bool reused=bounded.read(k,payload,amount);
    if (residual && reused) gain.add(amount);
    if (!residual && !reused) loss.add(amount);
    carried.read(k,payload,amount);
  }
  void reset() {
    // Deliberate boundary: only the carried LRU and the shadow
    // lifetime ledger survive the old worker.
    seen.clear(); outputs.clear(); slots.clear(); compact.clear(); current.clear(); last.clear();
    total=slot=recent=compulsory=lifetime=distinct_output=intra=gain=loss={};
    carried.next();
    small.clear(); bounded.clear();
  }
  void print() const {
    for (auto c : {total,slot,recent,compulsory,lifetime,distinct_output,intra,gain,loss}) c.print();
    small.print(); bounded.print(); carried.print();
  }
};
}  // namespace palladion::pq
