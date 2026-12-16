// Linux, serial, diagnostic executable only. Retain no object references.
// Record the stack and the lifetime bucket for each request, not merely
// the total bytes passing through a vector allocator.
#pragma once
#include <array>
#include <cstdlib>
#include <dlfcn.h>
#include <execinfo.h>
#include <cstdint>
#include <cstdio>

namespace sites {
using N=std::uint64_t;
constexpr int depth=11;
struct Site {
  std::array<void*,depth> stack{};
  Traffic issued[3]{};
};
struct Sample {
  void* ptr;
  Site* site;
  size_t n;
  int next;
};
constexpr unsigned table=16384;
inline Site stacks[4096];
inline Sample samples[table];
inline int heads[table];
inline int used=0;
inline bool measuring=false;
enum Phase { During,Returned,Released };
inline Phase phase=Released;
inline unsigned bucket(void* p) { return (uintptr_t(p)>>4)%table; }

inline Site* find() {
  std::array<void*,depth> trace{};
  if (backtrace(trace.data(),depth)<4) std::abort();
  unsigned hash=1;
  for (auto p:trace) hash=(hash*16777619u)^unsigned(uintptr_t(p));
  for (size_t j=0;j<std::size(stacks);++j) {
    auto& s=stacks[(hash+j)%std::size(stacks)];
    if (!s.stack.front()) s.stack=trace;
    if (s.stack==trace) return &s;
  }
  std::abort();
}
inline void start() {
  used=0;
  std::fill_n(heads,table,-1);
  phase=During;
  measuring=true;
}
inline void add(void* p,size_t n) {
  if (!measuring) return;
  if (used==table || phase!=During) std::abort();
  auto& chain=heads[bucket(p)];
  for (int j=chain;j!=-1;j=samples[j].next)
    if (samples[j].ptr==p) std::abort(); // unmatched delete
  samples[used]={p,find(),n,chain};
  chain=used++;
}
inline void bill(Sample& s) {
  auto& t=s.site->issued[phase];
  ++t.calls;
  t.bytes+=s.n;
  s.ptr=nullptr;
}
inline void drop(void* p) {
  if (!p || !measuring) return;
  for (int j=heads[bucket(p)];j!=-1;j=samples[j].next)
    if (samples[j].ptr==p) { bill(samples[j]); return; }
}
inline void finish() {
  measuring=false;
  phase=Released;
  for (int i=0;i<used;++i) if (samples[i].ptr) bill(samples[i]);
}
inline void report(Traffic expected) {
  Dl_info img{};
  if (!dladdr(reinterpret_cast<void*>(&report),&img)) std::abort();
  Traffic seen;
  for (auto& s:stacks) if (s.stack.front()) {
    std::printf("S");
    for (auto t:s.issued) {
      seen.calls+=t.calls;
      seen.bytes+=t.bytes;
      std::printf(" %zu %zu",size_t(t.calls),size_t(t.bytes));
    }
    for (auto p:s.stack) {
      Dl_info got{};
      if (!p || !dladdr(p,&got) || got.dli_fbase!=img.dli_fbase) break;
      std::printf(" %zx",uintptr_t(p)-uintptr_t(img.dli_fbase)-1);
    }
    std::puts("");
  }
  if (seen.calls!=expected.calls || seen.bytes!=expected.bytes) std::abort();
}
}
extern "C" void __real__ZdlPv(void*);
extern "C" void __real__ZdlPvm(void*,size_t);
extern "C" void __wrap__ZdlPv(void* p) {
  sites::drop(p);
  __real__ZdlPv(p);
}
extern "C" void __wrap__ZdlPvm(void* p,size_t n) {
  sites::drop(p);
  __real__ZdlPvm(p,n);
}
