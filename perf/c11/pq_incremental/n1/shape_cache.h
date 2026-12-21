#pragma once
// Private CPU policy, NOT bit-equivalent to device-space expansion.
// Only the pinned overlay bridge's stroke arm is replaced. Its local
// paths are transient. Cache owns the shared outlines, not the fills;
// the cache and each OverlayLists must outlive the corresponding draws.
#include "palladion/curve/stroke.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/strips.h"
#include <algorithm>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace pqshape {
namespace cache_detail {
namespace c=palladion::curve;
using std::size_t;
using U=std::uint32_t;
inline void check(bool ok,const char* what) {
  if (!ok) throw std::runtime_error(what);
}
inline c::Path mapped(const c::Path& p,const c::Affine& m) {
  std::vector<c::Point> pts;
  pts.reserve(p.points().size());
  for (auto q:p.points()) pts.push_back(m.apply(q));
  return c::Path::from(p.verbs(),pts);
}
inline bool identical(const c::Path& a,const c::Path& b) {
  return a.verbs()==b.verbs()&&a.points().size()==b.points().size()&&
         (a.points().empty()||!std::memcmp(a.points().data(),b.points().data(),
                                           a.points().size()*sizeof(c::Point)));
}

struct Bill {
  size_t calls=0,hits=0,misses=0,extreme=0,seams=0,failed=0,rejected=0;
  size_t closures=0,endpoints=0,handles=0,input=0,canonicalInput=0,stockInput=0;
  size_t cached=0,borrowed=0,bypassed=0,discarded=0,requests=0,compares=0,words=0;
  size_t keyBytes=0,pathBytes=0,peakKey=0,peakClosure=0;
};
using Key=std::vector<U>;
struct Less {
  Bill* work;
  bool operator()(const Key& a,const Key& b) const {
    ++work->compares;
    const auto n=std::min(a.size(),b.size());
    for (size_t i=0;i<n;++i) {
      ++work->words;
      if (a[i]!=b[i]) return a[i]<b[i];
    }
    return a.size()<b.size();
  }
};
struct Entry {
  c::Path outline;
  double bound; // max magnitude of canonical centre and outline coordinates
};
inline double magnitude(c::Point q) { return std::max(std::abs(q.x),std::abs(q.y)); }
inline double extent(const c::Path& p) {
  double v=0;
  for (auto q:p.points()) v=std::max(v,magnitude(q));
  return v;
}

inline bool oneStep(c::Point a,c::Point b) {
  return std::nearbyint(double(a.x)*256)==std::nearbyint(double(b.x)*256)&&
         std::nearbyint(double(a.y)*256)==std::nearbyint(double(b.y)*256);
}

// stroke.cpp:stroke_draw consults the scene map only through
// stroker_closures. Keep each real decision in the key. For a joined
// seam the actual and translation-free mappings must agree on exact
// coincidence, 24.8 snap and EVERY control snapped with the endpoint.
// This check runs even on hits. It does not promise equal tangents,
// subdivision, or coverage away from those decisions.
inline bool compatible(const c::Path& local,c::Affine scene,c::Affine linear,
                       c::Affine px,Key& key,Bill& b) {
  const auto seams=c::stroker_closures(local,scene);
  b.closures+=seams.size();
  b.peakClosure=std::max(b.peakClosure,seams.capacity()*sizeof(c::SubpathClosure));
  const auto& p=local.points();
  for (const auto& s:seams) {
    key.push_back(U(s.closes));
    if (!s.closes&&!s.has_close) continue;
    b.endpoints+=2;
    const auto a=linear.apply(p[s.first]),z=linear.apply(p[s.last]);
    const auto u=px.apply(p[s.first]),v=px.apply(p[s.last]);
    if ((a==z)!=(u==v)) return false;
    if (!s.closes||a==z) continue;
    const bool snap=oneStep(a,z);
    if (snap!=oneStep(u,v)) return false;
    if (snap) for (size_t i=s.last-s.controls;i<s.last;++i) {
      ++b.handles;
      if (oneStep(linear.apply(p[i]),a)!=oneStep(px.apply(p[i]),u)) return false;
    }
  }
  return true;
}
} // namespace cache_detail

class Cache {
  using Bill=cache_detail::Bill;
  using Path=palladion::curve::Path;
  using Affine=palladion::curve::Affine;
  using Style=palladion::curve::StrokeStyle;
  using Index=std::map<cache_detail::Key,cache_detail::Entry,cache_detail::Less>;
  Bill b;
  Index index{cache_detail::Less{&b}};
  // Conservative domain of this experiment: after adding the offset,
  // stay within 2^13 px (float spacing <= 1/1024). Never rescale to fit.
  static constexpr double limit=8192;
public:
  Cache() {
    cache_detail::check(std::fegetround()==FE_TONEAREST,"unexpected seam rounding");
  }
  Cache(const Cache&)=delete;
  Cache& operator=(const Cache&)=delete;

  void expand(const Path& local,Affine scene,Affine px,const Style& style,float tol,
              palladion::render::tier0::OverlayLists& out,palladion::render::tier0::Draw& draw) {
    using namespace cache_detail;
    ++b.calls;
    b.input+=local.points().size();
    auto stock=[&] {
      b.stockInput+=local.points().size();
      out.paths.push_back(c::stroke_draw(local,scene,mapped(local,px),style,tol));
      draw.path=&out.paths.back();
      draw.transform={};
      b.bypassed+=draw.path->points().size();
    };
    const double offset=magnitude({px.e,px.f});
    if (!std::isfinite(px.e)||!std::isfinite(px.f)||offset>limit) {
      ++b.extreme; return stock();
    }
    const Affine linear{px.a,px.b,px.c,px.d,0,0};
    cache_detail::check(local.points().size()<=UINT32_MAX&&local.verbs().size()<=UINT32_MAX,
                        "shape key overflow");
    Key key;
    key.reserve(11+2*(local.verbs().size()+local.points().size()));
    for (float v:{px.a,px.b,px.c,px.d,style.width,style.miter_limit,tol})
      key.push_back(std::bit_cast<U>(v));
    key.push_back(U(style.cap)); key.push_back(U(style.join));
    key.push_back(U(local.verbs().size())); key.push_back(U(local.points().size()));
    for (auto v:local.verbs()) key.push_back(U(v));
    for (auto q:local.points()) {
      key.push_back(std::bit_cast<U>(q.x)); key.push_back(std::bit_cast<U>(q.y));
    }
    const bool ok=compatible(local,scene,linear,px,key,b);
    b.requests+=key.size();
    b.peakKey=std::max(b.peakKey,key.capacity()*sizeof(U));
    if (!ok) { ++b.seams; return stock(); }

    auto it=index.lower_bound(key);
    if (it!=index.end()&&!index.key_comp()(key,it->first)) {
      if (it->second.bound+offset>limit) { ++b.extreme; return stock(); }
      ++b.hits;
      b.borrowed+=it->second.outline.points().size();
    } else {
      b.canonicalInput+=local.points().size();
      const auto center=mapped(local,linear);
      const auto maxCenter=extent(center);
      if (maxCenter+offset>limit) { ++b.extreme; return stock(); }
      ++b.misses;
      Path path;
      try {
        path=c::stroke_draw(local,scene,center,style,tol);
      } catch (const std::length_error&) {
        ++b.failed; return stock();
      } catch (const std::range_error&) {
        ++b.failed; return stock();
      }
      const double bound=std::max(maxCenter,extent(path));
      if (bound+offset>limit) {
        ++b.rejected; b.discarded+=path.points().size(); return stock();
      }
      b.keyBytes+=key.capacity()*sizeof(U);
      b.pathBytes+=path.points().capacity()*sizeof(c::Point)+path.verbs().capacity()*sizeof(c::Verb);
      b.cached+=path.points().size();
      it=index.emplace_hint(it,std::move(key),Entry{std::move(path),bound});
    }
    draw.path=&it->second.outline;
    draw.transform=Affine::translate(px.e,px.f);
  }

  void report() const {
    const auto fallback=b.extreme+b.seams+b.rejected+b.failed;
    cache_detail::check(b.calls==b.hits+index.size()+fallback&&
                        b.misses==index.size()+b.rejected+b.failed,"shape cache accounting");
    std::cout<<"shapeCache strokes="<<b.calls<<" hits="<<b.hits<<" entries="<<index.size()
             <<" canonicalAttempts="<<b.misses<<" failed="<<b.failed<<" rejected="<<b.rejected
             <<" seamBypass="<<b.seams<<" extremeBypass="<<b.extreme
             <<" stockExpansions="<<fallback<<" expansions="<<b.misses+fallback
             <<" inputPoints="<<b.input<<" canonicalMapped="<<b.canonicalInput
             <<" stockMapped="<<b.stockInput<<" closures="<<b.closures
             <<" endpointPairs="<<b.endpoints<<" handlePairs="<<b.handles<<'\n';
    std::cout<<"shapeCachePoints created="<<b.cached<<" reused="<<b.borrowed
             <<" stock="<<b.bypassed<<" discarded="<<b.discarded
             <<" drawVisits="<<b.cached+b.borrowed+b.bypassed
             <<" generated="<<b.cached+b.discarded+b.bypassed<<'\n';
    // Index payload only: not tree links, allocator, stock bypasses
    // owned by OverlayLists, or the stroker's own transient scratch.
    std::cout<<"shapeCacheIndex keyWritten_B="<<b.requests*sizeof(cache_detail::U)
             <<" compareCalls="<<b.compares<<" compared_B="<<2*b.words*sizeof(cache_detail::U)
             <<" peakKey_B="<<b.peakKey<<" peakClosures_B="<<b.peakClosure
             <<" keys_B="<<b.keyBytes<<" paths_B="<<b.pathBytes
             <<" entries_B="<<index.size()*sizeof(Index::value_type)
             <<" cache_B="<<sizeof(*this)<<std::endl;
  }
};

// Two translations straddle a nearest-even 24.8 boundary. Reusing
// just the endpoint test also fails: keep the end on the same step
// while moving its last handle across it.
inline void cacheControls() {
  namespace c=palladion::curve;
  namespace t=palladion::render::tier0;
  using cache_detail::check;
  t::OverlayLists owned;
  c::StrokeStyle style;
  style.width=2.f;
  const auto scene=c::Affine::scale(0x1p-11f);
  const float tol=t::kFlattenTolerance;
  auto trial=[&](Cache& cache,const c::Path& path,c::Affine m) {
    t::Draw d;
    cache.expand(path,scene,m,style,tol,owned,d);
    check(d.path!=nullptr,"missing stroke");
    return d;
  };
  auto fallback=[&](Cache& cache,const c::Path& path,c::Affine m) {
    const auto size=owned.paths.size();
    auto d=trial(cache,path,m);
    auto ref=c::stroke_draw(path,scene,cache_detail::mapped(path,m),style,tol);
    check(owned.paths.size()==size+1&&d.path==&owned.paths.back()&&
          d.transform==c::Affine{}&&cache_detail::identical(*d.path,ref),
          "unsafe reuse or non-stock bypass");
  };
  Cache cache;
  c::Path seam;
  seam.move_to({0,0}).line_to({5,1}).line_to({3,4}).line_to({0x1p-10f,0});
  const auto shift=c::Affine::translate(24.f,81.f);
  auto first=trial(cache,seam,shift);
  check(first.transform==shift,"non-crossing snap refused");
  fallback(cache,seam,c::Affine::translate(0x1p-9f,0));
  c::Path handle;
  handle.move_to({0,0}).line_to({5,1}).line_to({3,4})
        .quad_to({0x1p-10f,0},{0x1p-12f,0});
  auto safe=trial(cache,handle,shift);
  check(safe.transform==shift&&safe.path!=first.path,"handle key");
  fallback(cache,handle,c::Affine::translate(3.f/2048,0));

  // Same local value in different allocations, in opposite request
  // orders. Neither cache may inherit the first translated rounding.
  c::Path twin=seam;
  const auto other=c::Affine::translate(731.25f,512.125f);
  auto second=trial(cache,twin,other);
  Cache reverse;
  auto back=trial(reverse,twin,other);
  auto front=trial(reverse,seam,shift);
  check(first.path==second.path&&back.path==front.path&&second.transform==other&&
        cache_detail::identical(*first.path,*back.path),"placement-dependent outline");
  auto changed=seam.points();
  changed[1].x=std::nextafter(changed[1].x,6.f);
  twin=c::Path::from(seam.verbs(),changed);
  check(trial(cache,twin,shift).path!=first.path,"local point bit lost");
  twin=seam;
  // With the same device transform, the actual scene can leave the
  // same seam open. A key without the scene closure bits aliases it.
  t::Draw open;
  cache.expand(twin,{},shift,style,tol,owned,open);
  check(open.path!=first.path&&open.transform==shift,"scene closure lost");
  auto scaled=shift; scaled.a=2;
  check(trial(cache,twin,scaled).path!=first.path,"linear map lost");
  style.cap=c::Cap::Round;
  check(trial(cache,twin,shift).path!=first.path,"style lost");
  style.cap=c::Cap::Butt;
  t::Draw finer;
  cache.expand(twin,scene,shift,style,tol/2,owned,finer);
  check(finer.path!=first.path,"tolerance lost");
  c::Path line;
  line.move_to({0,0}).line_to({4,0});
  fallback(cache,line,c::Affine::translate(32768,0));
  fallback(cache,line,c::Affine::scale(4096));
  style.cap=c::Cap::Square;
  fallback(cache,line,c::Affine::translate(8188,0)); // outline, not centre, exceeds bound
  style.cap=c::Cap::Butt;
  check(trial(cache,twin,shift).path==first.path,"failed placement poisoned cache");
  std::cout<<"shapeCacheControls seam24_8=1 handle=1 scene=1 extreme=3"
           <<" order=1 content=1 linear=1 style=1 tolerance=1\n";
}
} // namespace pqshape
