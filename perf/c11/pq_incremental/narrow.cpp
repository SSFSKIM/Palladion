// Private N1 M4 comparison only. Supply a SHA-pinned writer translation
// unit to a static executable. Do not inject a second definition in a library.
#include "writer.h"
#include "palladion/ir/self_check.h"
#include "palladion/ir/keys.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/leaf4.h"
#include <cstring>
#include <iostream>
#include <set>
#include <stdexcept>
// Linux static-link attribution of ordinary operator-new requests. Do
// not count oracle work. Retain the actual allocator and object lifetime.
struct Traffic { std::uint64_t calls=0,bytes=0; };
static thread_local Traffic* traffic=nullptr;
#ifdef PQ_SITES
#include "sites.h"
#endif
extern "C" void* __real__Znwm(std::size_t);
extern "C" void* __wrap__Znwm(std::size_t n) {
  if (traffic) { ++traffic->calls; traffic->bytes+=n; }
  void* p=__real__Znwm(n);
#ifdef PQ_SITES
  if (traffic && sites::phase==sites::During) sites::add(p,n);
#endif
  return p;
}
struct Scope {
  Traffic* prev;
  explicit Scope(Traffic* t):prev(traffic) { traffic=t; }
  ~Scope() { traffic=prev; }
};
namespace palladion::pq {
namespace S=schema;
using namespace scene;
using N=std::uint64_t;
using Maybe=std::optional<GeometryRef>;
void check(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }

enum Policy { Baseline, Stream, DirectOnly, Fused };
inline Policy policy=Baseline;
struct Price {
  Traffic total,conversion,hashing;
  N frames{},hits{},misses{},nonempty{},clipped{},verbs{},points{},hash{},large{},other{},other_bytes{};
  N calls{},source{},inline_cap{},verb_cap{},encoded{},leaf_input{},written{},steps{},draws{},refs{},paths{},reachable{},description{},snapshot{};
  N affected{},max_bytes{},direct{},fallback{},scanned{},copied{},checks{};
  void miss(const Maybe& g,bool cut) {
    Scope pause(nullptr);
    ++misses;
    clipped+=cut;
    if (!g) return;
    auto& p=*g->path;
    ++nonempty;
    verbs+=p.verbs.size(); points+=p.points.size()*sizeof(Vec2);
    Bytes bytes;
    check(path32_hash(p.verbs,p.points,&bytes)==p.hash,"Path32 hash");
    check(bytes.size()==24+kPath32Domain.size()+p.verbs.size()+p.points.size()*8,"preimage");
    hash+=bytes.size();
    large+=bytes.size()>256;
  }
  void observe(const FrameDescription& frame) {
    check(frame.scene3->cards.empty() && frame.scene3->draws.empty(),"outside 2D");
    // Count reachable value storage once within this frame. A pin to the
    // scene itself does not recursively count the whole package.
    description+=sizeof(frame)+sizeof(View)+sizeof(Scene3)
      +frame.view->steps.size()*sizeof(CameraStep)+frame.scene3->lights.size()*sizeof(Light)
      +frame.overlay.size()*sizeof(frame.overlay[0])+frame.pins.size()*sizeof(frame.pins[0]);
    std::set<const Draw2*> seen;
    std::set<const Path32*> named;
    std::set<const OverlayStep*> overlays;
    std::set<const Draw2* const*> lists;
    steps+=frame.overlay.size();
    for (auto& step:frame.overlay) {
      draws+=step->draws.size();
      if (!overlays.insert(step.get()).second) continue;
      description+=sizeof(*step)+step->blocks.size()*sizeof(step->blocks[0]);
      if (lists.insert(step->draws.data()).second) description+=step->draws.size()*sizeof(const Draw2*);
      for (const Draw2* draw:step->draws) {
        if (!seen.insert(draw).second) continue;
        description+=sizeof(*draw);
        const auto& p=draw->geometry.path;
        if (!p) continue;
        ++refs;
        if (!named.insert(p.get()).second) continue;
        ++paths;
        auto size=p->verbs.size()+sizeof(Vec2)*p->points.size();
        reachable+=size;
        description+=sizeof(*p)+size;
      }
    }
    snapshot+=to_snapshot(frame).size();
  }
  void print(const char* phase) const {
    std::cout<<phase;
    for (N v:{frames,hits,misses,nonempty,clipped,verbs,points,hash,large,other,other_bytes,
              calls,source,inline_cap,verb_cap,encoded,leaf_input,written,steps,draws,refs,
              paths,reachable,description,snapshot,affected,max_bytes,direct,fallback,scanned,copied,checks,total.calls,total.bytes,conversion.calls,conversion.bytes,hashing.calls,hashing.bytes})
      std::cout<<'\t'<<v;
    std::cout<<'\n';
  }
};
inline thread_local Price* job=nullptr;
inline thread_local bool inside=false;
size_t charge(size_t n) {
  if (job) { ++job->encoded; job->leaf_input+=n; }
  return n;
}
Maybe stock(S::InlinePathT path) {
  if (path.verbs.empty()) return std::nullopt;
  std::vector<Vec2> pts;
  pts.reserve(path.points.size());
  for (auto p:path.points) pts.push_back({p.x(),p.y()});
  return GeometryRef::generated(make_path32(std::move(path.verbs),std::move(pts)));
}
void verify(const Maybe& ref,const Maybe& candidate) {
  check(bool(ref)==bool(candidate),"presence");
  if (!ref) return;
  auto& a=*ref->path; auto& b=*candidate->path;
  check(a.verbs==b.verbs && a.points.size()==b.points.size() &&
        (a.points.empty() || !std::memcmp(a.points.data(),b.points.data(),a.points.size()*8)) &&
        a.hash==b.hash && ref->hash==candidate->hash,"bytes differ");
}
// Exactly the six fields in hashes.cpp. Coalesce small parts on the
// stack and give the hasher large parts directly. No change to Encoder.
ir::Hash stream_hash(const Path32& p,Bytes* tap=nullptr) {
  blake3_hasher h;
  blake3_hasher_init(&h);
  std::uint8_t buffer[256];
  size_t n=0;
  auto flush=[&] {
    if (n) blake3_hasher_update(&h,buffer,n);
    n=0;
  };
  auto add=[&](const void* data,size_t len) {
    if (!len) return;
    auto src=static_cast<const std::uint8_t*>(data);
    if (tap) tap->insert(tap->end(),src,src+len);
    if (len>sizeof buffer-n) flush();
    if (len>sizeof buffer) blake3_hasher_update(&h,src,len);
    else { std::memcpy(buffer+n,src,len); n+=len; }
  };
  auto count=[&](N size){ add(&size,sizeof size); };
  if (tap) tap->clear();
  count(kPath32Domain.size()); add(kPath32Domain.data(),kPath32Domain.size());
  count(p.verbs.size()); add(p.verbs.data(),p.verbs.size());
  count(p.points.size()); add(p.points.data(),p.points.size()*sizeof(Vec2));
  flush();
  ir::Hash result;
  blake3_hasher_finalize(&h,result.bytes.data(),result.bytes.size());
  return result;
}

Maybe finish(std::vector<uint8_t> verbs,std::vector<Vec2> points) {
  if (verbs.empty()) return {};
  auto path=std::make_shared<Path32>();
  path->verbs=std::move(verbs);
  path->points=std::move(points);
  auto& cost=job->hashing;
  auto before=cost;
  {
    Scope stage(&cost);
    path->hash=(policy==Baseline || policy==DirectOnly)?path32_hash(path->verbs,path->points):stream_hash(*path);
  }
  job->conversion.calls+=cost.calls-before.calls;
  job->conversion.bytes+=cost.bytes-before.bytes;
  return GeometryRef::generated(std::move(path));
}

Maybe ordinary(const eval::EvaluatedPath& p) {
  auto tmp=eval::narrowed_path(p);
  if (tmp.verbs.empty()) return {};
  std::vector<Vec2> pts;
  pts.reserve(tmp.points.size());
  for (auto v:tmp.points) pts.push_back({v.x(),v.y()});
  job->copied+=tmp.points.size()*sizeof(Vec2);
  return finish(std::move(tmp.verbs),std::move(pts));
}

Maybe direct(const eval::EvaluatedPath& p) {
  // The no-repair case only. A segment after a Close without a Move
  // also needs repair (an extra Move), even with finite input.
  using V=S::PathVerb;
  auto slow=[&] { ++job->fallback; return ordinary(p); };
  if (!p.complete || p.verbs.empty() || p.points.size()%2) return slow();
  bool open=false;
  size_t need=0;
  for (auto raw:p.verbs) {
    auto v=V(raw);
    if (v==V::MoveTo) { open=true; ++need; continue; }
    if (!open) return slow();
    switch (v) {
      case V::LineTo: ++need; break;
      case V::QuadTo: need+=2; break;
      case V::CubicTo: need+=3; break;
      case V::Close: open=false; break;
      default: return slow();
    }
  }
  if (need!=p.points.size()/2) return slow();
  std::vector<Vec2> pts;
  pts.reserve(need);
  for (size_t i=0;i<need;++i) {
    auto q=eval::narrowed_point(p.points[2*i],p.points[2*i+1]);
    ++job->scanned;
    if (!std::isfinite(q.x()) || !std::isfinite(q.y())) return slow();
    pts.push_back({q.x(),q.y()});
  }
  ++job->direct;
  return finish(p.verbs,std::move(pts));
}

Maybe probe(const eval::EvaluatedPath& p) {
  if (!job || !inside) {
    auto out=stock(eval::narrowed_path(p));
    if (job) {
      ++job->other;
      if (out) job->other_bytes+=out->path->points.size()*8+out->path->verbs.size();
    }
    return out;
  }
  ++job->calls;
  job->source+=p.points.size()*sizeof(double)+p.verbs.size();
  Traffic stage;
  Maybe out;
  {
    Scope meter(&stage);
    out=(policy==Fused || policy==DirectOnly)?direct(p):ordinary(p);
  }
  auto& cost=job->conversion;
  cost.calls+=stage.calls;
  cost.bytes+=stage.bytes;
  // Hash requests were attributed to a nested counter, not to stage.
  // Sum at the end of the frame, outside this function.
  Scope pause(nullptr);
  auto tmp=eval::narrowed_path(p);
  job->inline_cap+=tmp.points.capacity()*sizeof(S::Vec2f);
  job->verb_cap+=tmp.verbs.capacity();
  verify(stock(std::move(tmp)),out);
  if (out) {
    auto& path=*out->path;
    Bytes a,b;
    auto ref=path32_hash(path.verbs,path.points,&a);
    check(stream_hash(path,&b)==ref && a==b,"different hash preimages");
  }
  ++job->checks;
  return out;
}
void control() {
  using V=S::PathVerb;
  auto test=[](std::initializer_list<V> verbs,std::vector<double> values,bool simple) {
    eval::EvaluatedPath path;
    path.points=std::move(values);
    for (auto v:verbs) path.verbs.push_back(uint8_t(v));
    Price trial;
    job=&trial; inside=true;
    policy=Fused;
    auto out=probe(path);
    job=nullptr; inside=false;
    verify(stock(eval::narrowed_path(path)),out);
    check(trial.direct==N(simple) && trial.fallback==N(!simple),"unsupported path admitted");
  };
  eval::EvaluatedPath path;
  for (int i=0;i<3500;++i) {
    path.verbs.push_back(uint8_t(i?V::LineTo:V::MoveTo));
    path.points.insert(path.points.end(),{double(i),i%2?-0.:0.});
  }
  for (Policy p:{Baseline,Stream,Fused}) {
    Price trial;
    job=&trial; inside=true; policy=p;
    auto out=probe(path);
    job=nullptr; inside=false;
    verify(stock(eval::narrowed_path(path)),out);
    check(out && trial.hashing.bytes==(p==Baseline?Encoder::kPiece:0),"hash scratch not removed");
    if (p==Fused) check(trial.direct==1 && !trial.copied,"still copies inline points");
  }
  // One byte under, equal and over the small-buffer boundary. The
  // 23-point path contributes 207 bytes to the 49-byte prefix.
  for (size_t size:{206,207,208,16334,16335,16336}) {
    Path32 p;
    p.verbs.resize(size%8,1);
    p.points.resize(size/8,{-0.f,7});
    Bytes stock_bytes,stream_bytes;
    auto ref=path32_hash(p.verbs,p.points,&stock_bytes);
    check(ref==stream_hash(p,&stream_bytes) && stock_bytes==stream_bytes,"encoder boundary");
  }
  test({V::MoveTo,V::CubicTo,V::Close,V::MoveTo,V::LineTo},{0,-0.,1,2,-3,4,5,6,7,8,9,10},true);
  test({V::MoveTo,V::LineTo,V::Close,V::LineTo},{0,0,1,1,2,2},false);
  test({V::MoveTo,V::LineTo,V::LineTo,V::LineTo,V::Close},{0,0,1,1,1e99,2,3,3},false);
  test({V::MoveTo,V::QuadTo,V::LineTo,V::Close},{0,0,NAN,1,1,1,2,2},false);
  test({V::MoveTo,V::CubicTo},{1,1,2,2},false);
  test({V::LineTo},{-0.,1},false);
  test({},{},false);
  std::cout<<"conversion controls passed\n";
}
void trial(const char* path,unsigned steps) {
  ir::Diagnostics diag;
  auto scene=OpenedScene::open_file(path,diag);
  check(bool(scene) && !ir::self_check(),"release scene without self-check required");
  Worker w(scene);
  auto base=OpenedScene::open_file(path,diag);
  check(bool(base),"reference open");
  Worker unmodified(base);
  Price first,later;
  for (int i=0;i<scene->duration();++i) {
    auto& cost=i?later:first;
    auto begin=w.counts();
    auto bytes=cost.verbs+cost.points;
    auto misses=cost.misses;
    auto prior=cost.conversion;
    auto total_before=cost.total;
#ifdef PQ_SITES
    if (i) sites::start();
#endif
    job=&cost;
    traffic=&cost.total;
    auto frame=w.describe(i,steps,diag);
    traffic=nullptr;
#ifdef PQ_SITES
    sites::phase=sites::Returned;
#endif
    cost.total.calls+=cost.conversion.calls-prior.calls;
    cost.total.bytes+=cost.conversion.bytes-prior.bytes;
    job=nullptr;
    auto end=w.counts();
    check(frame && !inside,"refused");
    check(cost.misses-misses==end.narrow.misses-begin.narrow.misses &&
          end.narrow.made-begin.narrow.made==cost.misses-misses,"miss accounting");
    ir::Diagnostics independent;
    Traffic stock_request;
    traffic=&stock_request;
    auto ref=unmodified.describe(i,steps,independent);
    traffic=nullptr;
    check(ref && ref->digest==frame->digest && to_snapshot(*ref)==to_snapshot(*frame),
          "description projection differs");
    if (policy==Baseline) check(stock_request.calls==cost.total.calls-total_before.calls &&
                              stock_request.bytes==cost.total.bytes-total_before.bytes,"instrumentation drift");
    ++cost.frames;
    auto made=cost.verbs+cost.points-bytes;
    cost.affected+=made>0;
    cost.max_bytes=std::max(cost.max_bytes,made);
    cost.hits+=end.narrow.hits-begin.narrow.hits;
    cost.written+=end.records_made-begin.records_made;
    cost.observe(*frame);
    auto snapshot=scene->evaluator().snapshot(i,steps,diag);
    check(bool(snapshot),"legacy refusal");
    auto key=ir::frame_key(std::span<const uint8_t>(*snapshot));
    check(bool(key),"frame key");
    std::cout<<i<<' '<<frame->digest.hex()<<' '<<key->hex()<<'\n';
#ifdef PQ_SITES
    frame.reset();
    if (i) sites::finish();
#endif
  }
  std::cout<<"phase\tframes\thits\tmisses\tnonempty\tclipped\tverbs\tpoints\thash\tlarge"
             "\tother\tother_bytes\tcalls\tsource\tinline_cap\tverb_cap\tencoded\tleaf_input"
             "\twritten\tsteps\tdraws\trefs\tpaths\treachable\tdescription\tsnapshot"
             "\taffected\tmax_bytes\tdirect\tfallback\tscanned\tcopied\tchecks\tnew_calls\tnew_bytes\tconvert_calls\tconvert_bytes\thash_calls\thash_bytes\n";
  first.print("first"); later.print("later");
#ifdef PQ_SITES
  sites::report(later.total);
#endif
}
}
#ifdef PQ_WIDE
#include "stock-encoder.h"
#include "pq-wide.inc"
#else
#include "pq-price.inc"
int main(int argc,char** argv) try {
  using namespace palladion::pq;
  if (argc==2 && std::string_view(argv[1])=="--controls") { control(); return 0; }
  check(argc==4,"package steps policy");
  auto arm=std::string_view(argv[3]);
  if (arm=="stream") policy=Stream;
  else if (arm=="direct") policy=DirectOnly;
  else if (arm=="fused") policy=Fused;
  else check(arm=="stock","bad policy");
  palladion::pq::trial(argv[1],std::stoul(argv[2]));
} catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
#endif
