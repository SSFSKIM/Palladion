// Single-TU CPU falsifier for shadow.md. Real Tier0 below a synthetic
// section boundary. No graph, generated schema, resource reader or GPU.
#include <cstring>
#include <iostream>
#include <optional>
#include <span>

#include "cpp/curve/src/path.cpp"
#include "cpp/curve/src/flatten.cpp"
#include "cpp/curve/src/stroke.cpp"
#include "cpp/render/tier0/src/thread_pool.cpp"
#include "cpp/render/tier0/src/pattern.cpp"
#include "cpp/render/tier0/src/coverage.cpp"
#include "cpp/render/tier0/src/strips.cpp"
#include "cpp/render/tier0/src/resolve.cpp"

namespace ordinal {
using namespace palladion::render::tier0;
namespace curve = palladion::curve;
using U = uint32_t;

void require(bool ok, const char* why) {
  if (!ok) throw std::runtime_error(why);
}

// All geometry is defined by this finite program. Compare the complete
// non-label input, not addresses, frame numbers or a simulated digest hit.
struct Program {
  int shift = 0;
  int first_width = 0;
  int stroke_scale = 1;
  int width = 160;
  bool front = true;
  bool operator==(const Program&) const = default;
};
struct Description {
  Program program;
  std::array<U, 7> ids;
};
Description scene(U base, U foreground) {
  return {{}, {base, base+1, base+2, base+3, base+4, foreground, base+6}};
}
struct Work {
  size_t probes=0, hits=0, builds=0, strokes=0, segments=0, gathers=0;
};

StripBuffer build(const Description& d, bool ordinals, ThreadPool& pool, Work& w) {
  ++w.builds;
  auto p=d.program;
  DisplayList list{p.width,90,{}};
  curve::Path empty, box, line, outline;
  box.move_to({.25f,.25f}).line_to({31.75f,.25f}).line_to({31.75f,24.5f})
     .line_to({.25f,24.5f}).close();
  auto add=[&](U raw, const curve::Path& path, float x, float y, float a) {
    list.draws.push_back({&path,curve::Affine::translate(x+p.shift,y),
                          {a*.25f,0,a*.5f,a},FillRule::NonZero,ordinals?raw:d.ids.at(raw)});
  };
  // Raw 0 is suppressed before the list. Raw 1 and 2 are removed by
  // StripBuilder; raw 3 still occupies a paint despite being offscreen.
  if (float(p.first_width*p.stroke_scale)>0) add(0,box,0,0,1);
  add(1,box,0,0,0);
  add(2,empty,0,0,1);
  add(3,box,-100,0,1);
  add(4,box,8,8,1);
  add(5,box,16,12,p.front?0x1p-30f:0.f);
  if (p.stroke_scale>0) {
    line.move_to({8,50}).quad_to({88,77},{159,89});
    curve::StrokeStyle style;
    style.width=3.f*p.stroke_scale;
    outline=curve::stroke_draw(line,{},line,style,kFlattenTolerance);
    ++w.strokes;
    add(6,outline,0,0,.75f);
  }
  StripBuffer s;
  StripBuilder builder(pool);
  builder.build(list,{},s);
  w.segments+=s.stats.segments;
  return s;
}

std::vector<U> words(const StripBuffer& s) {
  std::vector<U> a;
  for (auto v:{&s.tiles,&s.commands,&s.data,&s.simple,&s.complex})
    a.insert(a.end(),v->begin(),v->end());
  return a;
}
bool equal(const StripBuffer& a, const StripBuffer& b) {
  return a.same_content(b) && words(a)==words(b) &&
         !std::memcmp(a.paints.data(),b.paints.data(),a.paints.size()*sizeof(Paint));
}
Overlay render(const StripBuffer& b, ThreadPool& pool) {
  Overlay o;
  resolve(b,pool,o);
  return o;
}
size_t differences(const Overlay& a, const Overlay& b) {
  require(a.width==b.width && a.height==b.height,"extent");
  require(!std::memcmp(a.rgba.data(),b.rgba.data(),a.rgba.size()*sizeof(float)) &&
          !std::memcmp(a.alpha_at.data(),b.alpha_at.data(),a.alpha_at.size()*sizeof(float)) &&
          a.overflows==b.overflows,"colour or point alpha");
  size_t changes=0;
  for (size_t i=0;i<a.entity.size();++i) changes+=a.entity[i]!=b.entity.at(i);
  return changes;
}

struct Cache {
  struct Entry { Program key; StripBuffer program; };
  std::optional<Entry> entry;
  Work work;
  std::optional<StripBuffer> demand(const Description&, bool, ThreadPool&);
};

void trial() {
  ThreadPool pool(1);
  Work oracle;
  const auto now=scene(500,0);
  const auto fresh=build(now,false,pool,oracle);
  const auto ref=render(fresh,pool);
  require(fresh.paints.size()==4 && fresh.paints[0].entity==503 &&
          ref.entity[10*160+10]==504 && ref.entity[16*160+20]==0,"fixture order");
  // Negative arms: the stale seed and a paint-rank gather have correct
  // geometry and colour. Both must fail on real opening pixels.
  auto old=build(scene(10,15),false,pool,oracle);
  auto rank=old;
  for (size_t j=0;j<rank.paints.size();++j) rank.paints[j].entity=now.ids[j];
  const auto stale=differences(render(old,pool),ref);
  const auto wrong=differences(render(rank,pool),ref);
  require(stale && wrong && !equal(old,fresh) && !equal(rank,fresh),"controls failed to reject");
  std::cout<<"rejected\tstale_ids\t"<<stale<<"\trank_ids\t"<<wrong<<std::endl;

  Cache cache;
  require(!cache.demand(now,false,pool) && !cache.work.probes,"pruned work");
  auto compare=[&](const char* name, const Description& d, bool hit) {
    const Work before=cache.work;
    auto want=build(d,false,pool,oracle);
    auto got=cache.demand(d,true,pool);
    const Work& w=cache.work;
    require(got && equal(*got,want),"packed strips or current labels");
    require(!differences(render(*got,pool),render(want,pool)),"opening pixels");
    require(w.builds-before.builds==size_t(!hit) && w.hits-before.hits==size_t(hit),"reuse");
    require(!hit || (w.strokes==before.strokes && w.segments==before.segments),"rebuilt geometry");
    require(w.gathers-before.gathers==want.paints.size(),"paint gathers");
    std::cout<<name<<'\t'<<hit<<'\t'<<w.builds-before.builds<<'\t'<<w.strokes-before.strokes
             <<'\t'<<w.segments-before.segments<<'\t'<<want.paints.size()<<'\t'
             <<words(*got).size()*4+got->paints.size()*sizeof(Paint)<<'\n';
  };
  compare("cold",scene(10,15),false);
  compare("relabel",now,true);
  compare("duplicate",scene(900,905),true);
  compare("return",now,true);
  cache.entry.reset();
  compare("evicted",now,false);
  auto edit=now;
  edit.program.shift=1;
  compare("pan",edit,false);
  edit.program.stroke_scale=0;
  compare("suppressed",edit,false);
  edit.program.front=false;
  compare("zero_alpha",edit,false);
  edit.program.width=159;
  compare("extent",edit,false);
  edit.ids[4]=0;
  compare("last_label",edit,true);
  require(cache.work.probes==10 && cache.work.builds==6 && cache.work.hits==4,"totals");
}

std::optional<StripBuffer> Cache::demand(const Description& d, bool needed, ThreadPool& pool) {
  if (!needed) return {};
  ++work.probes;
  if (entry && entry->key==d.program) {
    ++work.hits;
  } else {
    entry.emplace(Entry{d.program,build(d,true,pool,work)});
  }
  // Materialize for the ordinary CPU mirror. Never mutate cached ordinals.
  StripBuffer live=entry->program;
  for (auto& p:live.paints) {
    p.entity=d.ids.at(p.entity);
    ++work.gathers;
  }
  return live;
}
}  // namespace ordinal

int main() {
  try {
    ordinal::trial();
  } catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
  }
}
