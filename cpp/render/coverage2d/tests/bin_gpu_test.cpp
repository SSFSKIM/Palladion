// The front passes and the fine pass against the oracle, on made frames and
// on captures (PLD_BIN_CORPUS): the bins tile by tile, then every pixel, id
// and tile record, with the general kernel alone and with the fast ones in
// front of it. Run through cpp/gpu/testkit/run_battery.sh.
// PLD_BIN_STACK=N: each draw of a capture N times, for a dense frame.
// PLD_BIN_NATIVE: captures at 1x only, and what each frame reserved.
#include "palladion/render/coverage2d/bin.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>

#include "palladion/render/coverage2d/fine.h"
#include "palladion/render/tier0/pattern.h"
#include "boundary_cases.h"
#include "cpu_corpus.h"
#include "stroke_lists.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_coverage2d_bin_shaders.h"
#include "../../../gpu/tests/builder.h"

namespace palladion::render::coverage2d::bin {
namespace {
namespace tk = gpu::testkit;
using layout = shaders::push::coverage2d_bin::pc;
static_assert(sizeof(Push) == layout::size && offsetof(Push, count) == layout::offset::count);
using fine_layout = shaders::push::coverage2d_fine::g;
static_assert(sizeof(FinePush)==fine_layout::size && offsetof(FinePush,ids)==fine_layout::offset::ids);
using U = uint32_t;
using Words = std::vector<U>;
// Metal can run these kernels with API validation alone. Shader instrumentation more than fills the
// threadgroup (62,520 B in fineTiles, 31,264 B without it, on an M2 Pro); it is selected at process start.
bool api_validation() {
  const char* only = std::getenv("PALLADION_GPU_API_VALIDATION_ONLY");
  return tk::options().validation || (tk::executor() == "metal" && only && std::strcmp(only, "1") == 0);
}
struct Result {
  Words work, report, color, ids;
};

// The general kernel over every tile, or the kernels in front of it, each
// taking what the one before left.
using Module = decltype(&shaders::coverage2d_fine);
struct FineArm { const char* name; Module tile, batch; };
const FineArm kFineArms[] = {
  {"general",shaders::coverage2d_fine,shaders::coverage2d_fine},
  {"fast first",shaders::coverage2d_tile,shaders::coverage2d_batch},
};

struct Runner {
  gpu::Device& device;
  std::array<std::shared_ptr<gpu::Pipeline>,7> pipelines;
  std::shared_ptr<gpu::Pipeline> records, flatIds;
  std::vector<std::array<std::shared_ptr<gpu::Pipeline>,3>> fine;
  U width = 0, height = 0;
  t0::ThreadPool pool{8};
  uint64_t frames = 0, tiles = 0, entries = 0, segments = 0, busy = 0;
  std::map<std::string,uint64_t> left;  // tiles a kernel left, by its reason, over all arms

  explicit Runner(gpu::Device& d) : device(d) {
    records = d.computePipeline({shaders::coverage2d_record(),"tileRecords","records"});
    flatIds = d.computePipeline({shaders::coverage2d_record(),"flatIds","flat ids"});
    if (!records || !flatIds) throw std::runtime_error("record pipelines");
    for (const auto& a : kFineArms) {
      auto make = [&](Module m) { return d.computePipeline({m(),"fineTiles",a.name}); };
      auto& of = fine.emplace_back();
      of = {make(a.tile),make(a.batch),make(shaders::coverage2d_fine)};
      if (!of[0] || !of[1] || !of[2]) throw std::runtime_error("fine pipeline");
    }
    const auto module = shaders::coverage2d_bin();
    size_t i = 0;
    for (auto name : {"binDraws", "binPrep", "binCurves", "binCount", "binRows", "binScan", "binPlace"}) {
      auto p = d.computePipeline({module,name,name});
      if (!p) throw std::runtime_error(name);
      pipelines[i++] = std::move(p);
    }
  }

  Result run(const Upload& u, bool finest=false, U fault=0, bool noIds=false, size_t which=0) {
    using namespace gpu;
    using gpu::testing::Builder;
    using gpu::testing::R;
    using gpu::testing::RW;
    using gpu::testing::W;
    Builder b;
    const uint64_t bytes = uint64_t(u.bounds.work_words) * 4;
    const auto w = b.scratch(bytes), r = b.scratch(uint64_t(u.bounds.report_words)*4);
    const auto constants = b.stream(C_WORDS*4), draws = b.stream(std::max<size_t>(1,u.draws.size())*sizeof(Draw));
    const auto paths = b.stream(std::max<size_t>(4,4*size_t(u.path_words)));
    auto wr = b.readback(bytes), rr = b.readback(uint64_t(u.bounds.report_words)*4);
    const bool ids = !noIds;
    // motion.overlay.v2: a record a tile, and the pixels of the tiles that
    // name some. Every other place keeps its poison.
    const uint64_t nt = u.constants[C_TX]*u.constants[C_TY], size = 256*nt;
    const U pattern = b.stream(65*4);
    const U color = b.scratch(16*size), tile = b.scratch(16*nt);
    const U entity = ids ? b.texture(kTexStorage|kTexCopySrc,Format::R32Uint,width,height) : 0;
    U cr = b.readback(16*size), tr = b.readback(16*nt);
    U ir = ids ? b.readback(uint64_t(4)*width*height) : 0;
    b.fill(w);
    b.fill(r);
    b.fill(color);
    b.fill(tile);
    auto cuts = [&](U i) { return finest && i != 1 && i != 5 ? u.bounds.groups[i]*64 : 1u; };
    for (U i = 0; i < 7; ++i)
      for (U cut = 0; cut < cuts(i); ++cut)
        b.compute({{constants,R,kStageCompute},{draws,R,kStageCompute},{paths,R,kStageCompute},
                   {w,RW,kStageCompute},{r,RW,kStageCompute}});
    // The records, then P6's three over the pixels, then the flat ids.
    for (U i = 0; i < (ids ? 5u : 4u); ++i) {
      const bool store = i && i < 4;
      U p = b.compute({{constants,R,kStageCompute},{draws,R,kStageCompute},
                       {w,i == 1 ? RW : R,kStageCompute | (i == 2 ? kStageIndirect : 0u)},
                       {r,i == 2 ? RW : R,kStageCompute | (i == 1 || i == 3 ? kStageIndirect : 0u)},
                       {pattern,R,kStageCompute},
                       {store ? color : tile,i > 1 ? RW : W,kStageCompute}});
      if (ids && i) {
        b.g.uses.push_back({entity,i > 1 ? RW : W,kStageCompute});
        ++b.g.passes[p].useCount;
      }
    }
    U copyWork = b.copy(w,wr);
    U copyReport = b.copy(r,rr);
    U copyColor = b.copy(color,cr), copyTile = b.copy(tile,tr), copyId = ids ? b.copy(entity,ir) : 0;
    const auto graph = b.build();
    auto f = tk::admit(device,graph);
    if (!f) throw std::runtime_error("admit bins");
    auto stream = [&](U id) {
      auto& s = graph.slots[id];
      auto dst = f->stream(s.key,s.bytes).bytes;
      if (dst.size() < s.bytes) throw std::runtime_error("stream refused");
      return dst.data();
    };
    const auto samples = fine_pattern();
    std::memcpy(stream(pattern),samples.data(),sizeof(samples));
    std::memcpy(stream(constants), u.constants.data(), C_WORDS*4);
    auto* drawDst = stream(draws);
    if (!u.draws.empty()) std::memcpy(drawDst,u.draws.data(),sizeof(Draw)*u.draws.size());
    write_paths(u,{stream(paths),4*size_t(u.path_words)});
    auto rec = device.record(f,graph);
    auto out = std::make_shared<Result>();
    rec->onSegment([this,out,wr,rr,cr,tr,ir,ids,rec = rec.get()](SegmentEvent&) {
      auto copy = [&](U id, Words& words) {
        auto s = rec->readback(id);
        words.resize(s.size()/4);
        if (!words.empty()) std::memcpy(words.data(),s.data(),words.size()*4);
      };
      copy(wr,out->work);
      copy(rr,out->report);
      Words stored, tiles;
      copy(cr,stored);
      copy(tr,tiles);
      out->color.resize(size_t(4)*width*height);
      for (U y=0; y<height; ++y) for (U x=0; x<width; ++x) {
        const U* record = &tiles.at(4*(size_t(y/16)*((width+15)/16)+x/16));
        if (record[0] == 0xffffffffu) record = &stored.at(4*(size_t(record[1])+16*(y%16)+x%16));
        std::memcpy(&out->color[4*(size_t(y)*width+x)],record,16);
      }
      if (ids) copy(ir,out->ids);
    });
    auto* l = rec->list(0);
    if (!l || !l->fill(0,0,bytes,0xfeedbeef) || !l->fill(1,0,uint64_t(u.bounds.report_words)*4,0xaabbccdd))
      throw std::runtime_error("poison: " + std::string(rec->refusal()));
    U pass = 2;
    if (!l->fill(pass++,0,16*size,0xbadcafeu) || !l->fill(pass++,0,16*nt,0xbadcafeu)) throw std::runtime_error("color poison");
    for (U i = 0; i < pipelines.size(); ++i) for (U cut = 0; cut < cuts(i); ++cut) {
      auto* e = l->compute(pass++);
      if (!e) throw std::runtime_error("compute refused");
      Push push{e->address(0),e->address(1),e->address(2),e->address(3),e->address(4)};
      if (cuts(i) > 1) push.first = cut, push.count = 1;
      e->dispatch(pipelines[i].get(), &push, sizeof(push), cuts(i) > 1 ? 1 : u.bounds.groups[i]);
      e->end();
    }
    for (U i = 0; i < (ids ? 5u : 4u); ++i) {
      auto* e = l->compute(pass++);
      if (!e) throw std::runtime_error("fine refused");
      const bool store = i && i < 4;
      FinePush push{e->address(0),e->address(1),e->address(2),e->address(3),
                    store ? e->address(5) : 0,store ? 0 : e->address(5),e->address(4),0,
                    width,height,U(i == 3),fault,U(ids),0,ids && i ? e->handle(6) : 0};
      if (store) e->dispatchIndirect(fine[which][i-1].get(),&push,sizeof(push),i == 2 ? 2 : 3,
                                     4*(i == 1 ? K_ARGS : i == 2 ? u.constants[C_REG+2*R_DENSE] : K_HARD));
      else e->dispatch((i ? flatIds : records).get(),&push,sizeof(push),i ? U(nt) : U((nt+63)/64));
      e->end();
    }
    if (!l->copy(copyWork,0,0,bytes) || !l->copy(copyReport,0,0,uint64_t(u.bounds.report_words)*4) ||
        !l->copy(copyColor,0,0,16*size) || !l->copy(copyTile,0,0,16*nt) || (ids && !l->copy(copyId,0,0,0)) || !l->end())
      throw std::runtime_error("readback refused");
    const SegmentRef sr{rec,0};
    auto serial = device.submit({&sr,1});
    if (!serial) throw std::runtime_error("submit refused");
    device.wait(serial);
    f->release();
    return std::move(*out);
  }

  // Read the declared spans only: unused capacity is poisoned.
  OracleBins unpack(const Upload& u, const Result& result) {
    auto& c = u.constants;
    auto& k = result.report;
    for (U i = 0; i < B_COUNT; ++i) {
      U promise = k.at(K_PAIRS+2*i), found = k.at(K_PAIRS+2*i+1);
      if (promise != c[C_PROMISE+i] || found > promise)
        throw std::runtime_error("bin counter " + std::to_string(i) + ": found " + std::to_string(found) +
                                 " promised " + std::to_string(promise));
    }
    for (U i = 0; i < 6; ++i)
      if (k.at(K_ERROR+i)) throw std::runtime_error("failed P" + std::to_string(i));
    auto read = [&](U r,U index,U stride=1,U word=0) {
      if (index >= c[C_REG+2*r+1]) throw std::runtime_error("invalid bin slot");
      return result.work.at(c[C_REG+2*r]+index*stride+word);
    };
    OracleBins bins(c[C_TX]*c[C_TY]);
    U live = 0, count = 0, edges = 0;
    for (U t = 0; t < bins.size(); ++t) {
      if (read(R_TOFF,t) != count || read(R_TOFF,t+1)-count != (read(R_TCNT,t)&0xffffu))
        throw std::runtime_error("entry cursor");
      const bool flat = read(R_TCNT,t)&G2_FLAT;  // else drawn, and in the list
      if (!flat && read(R_TLIST,live++) != t) throw std::runtime_error("drawn list");
      if (flat && read(R_TCNT,t,1)-G2_FLAT > G2_MAX_FLAT) throw std::runtime_error("flat tile's entries");
      for (; count < read(R_TOFF,t+1); ++count) {
        auto& d = u.draws.at(read(R_ENT,count,2));
        auto pt = read(R_ENT,count,2,1);
        auto word = [&](U i) { return read(R_PT,pt,4,i); };
        OracleEntry en{d.original,int32_t(word(2)), bool(d.flags & 1), bool(d.flags & 2), {}};
        if (word(0) != word(1)) throw std::runtime_error("segment cursor");
        for (U i = 0; i < word(0); ++i) {
          auto& s = en.segments.emplace_back();
          for (U j = 0; j < 4; ++j) s[j] = int32_t(read(R_SEGT,word(3)+i,4,j));
        }
        edges += word(0);
        if (flat && word(0)) throw std::runtime_error("an edge in a flat tile");
        std::sort(en.segments.begin(),en.segments.end());
        bins[t].push_back(std::move(en));
      }
      std::sort(bins[t].begin(),bins[t].end(),[](auto& a,auto& b){return a.draw < b.draw;});
    }
    if (k.at(K_ARGS) != live || k.at(K_ARGS+1) != 1 || k.at(K_ARGS+2) != 1 ||
        k.at(K_PAIRS+2*B_ENTRIES+1) != count || k.at(K_PAIRS+2*B_SLOTS+1) != edges ||
        k.at(K_PAIRS+2*(B_PLACE_STEPS+4)+1) != edges || k.at(K_PAIRS+2*(B_COUNT_STEPS+4)+1) != edges)
      throw std::runtime_error("totals");
    return bins;
  }

  void check(const scene::FrameDescription& desc, const t0::DisplayList& dl, std::span<const LastMap> maps, bool control=false) {
    auto u = build(desc,0,dl.width,dl.height);
    if (!u) throw std::runtime_error(u.refusal);
    width = U(dl.width);
    height = U(dl.height);
    auto r = run(u);
    const auto bins = unpack(u,r);  // a broken promise first: P6 draws nothing after one
    {
      Output expected;
      Model(pool).render(dl,expected,{},kCurveTolerance,maps);
      auto differs = [&](const Result& got) {
        return got.color.size() != expected.pixels.size()*4 ||
               std::memcmp(got.color.data(),expected.pixels.data(),got.color.size()*4);
      };
      for (size_t which=0; which<fine.size(); ++which) {
        SCOPED_TRACE(kFineArms[which].name);
        if (which) r = run(u,false,0,false,which);
        if (differs(r)) {
          size_t wrong = 0;
          for (size_t i=0; i<expected.pixels.size(); ++i)
            for (U k=0; k<4; ++k)
              if (auto word = r.color.at(4*i+k); word != expected.pixels[i][k] && ++wrong <= 8)
                ADD_FAILURE() << "Y5 pixel " << i%width << "," << i/width << " channel pair " << k
                              << " got " << std::hex << word << " expected " << expected.pixels[i][k];
          FAIL() << "Y5: " << wrong << " words differ";
        }
        for (auto [name,tiles] : {std::pair{"dense",&r.work.at(u.constants[C_REG+2*R_DENSE])},{"hard",&r.report.at(K_HARD)}})
          for (U i=0; i<tiles[0]; ++i) ++left[name + std::to_string(tiles[3+i]>>24)];
        ASSERT_EQ(r.ids,expected.entity);
        if (control) {
          EXPECT_FALSE(differs(run(u,false,0,true,which)));
          EXPECT_TRUE(differs(run(u,false,1,false,which)));
          EXPECT_TRUE(differs(run(u,false,2,false,which)));
          EXPECT_TRUE(differs(run(u,false,3,false,which)));
        }
      }
    }
    auto expected = Model(pool).bins(dl,maps);
    ASSERT_EQ(bins.size(),expected.size());
    for (size_t t = 0; t < bins.size(); ++t)
      if (bins[t] != expected[t]) FAIL() << "bin mismatch at tile " << t << " got " << bins[t].size()
                                         << " expected " << expected[t].size();
    if (std::getenv("PLD_BIN_NATIVE")) {
      // Native-size captures: byte requirements and the bounds actually
      // consumed by each pass. Pairs in bin_layout.h order. No geometry.
      size_t pathBytes = 4*size_t(u.path_words), peak = 0;
      for (const auto& tile : bins) {
        size_t n = 0;
        for (const auto& entry : tile) n += entry.segments.size();
        peak = std::max(peak,n);
      }
      std::cout << "bin-fit " << frames << ' ' << dl.width << ' ' << dl.height << ' ' << u.draws.size()
                << ' ' << u.paths.size() << ' ' << pathBytes << ' ' << 4ull*u.bounds.work_words
                << ' ' << u.bounds.max_tile_segments << ' ' << peak;
      for (U i = 0; i < 2*B_COUNT; ++i) std::cout << ' ' << r.report.at(K_PAIRS+i);
      std::cout << std::endl;
    }
    ++frames;
    tiles += bins.size();
    busy += r.report.at(K_ARGS);
    entries += r.report.at(K_PAIRS+2*B_ENTRIES+1);
    segments += r.report.at(K_PAIRS+2*B_SLOTS+1);
    if (control) {
      const U kPromise = u.constants[C_PROMISE+B_ENTRIES];
      // The same kernels and judge, but one promise is a deliberate lie.
      ASSERT_GT(u.constants[C_PROMISE+B_ENTRIES],0u);
      u.constants[C_PROMISE+B_ENTRIES] = 0;
      auto bad = run(u);
      EXPECT_EQ(bad.report.at(K_PAIRS+2*B_ENTRIES),0u);
      EXPECT_GT(bad.report.at(K_PAIRS+2*B_ENTRIES+1),0u);
      EXPECT_THROW(unpack(u,bad),std::runtime_error);
      // Capacity is distinct from a false promise. Re-use the streams
      // unchanged, observing first a short capacity and then a retry.
      u.constants[C_PROMISE+B_ENTRIES] = kPromise;
      u.constants[C_REG+2*R_ENT+1] = 0;
      auto shortResult = run(u);
      EXPECT_GT(shortResult.report.at(K_ERROR+4),0u);
      EXPECT_GT(shortResult.report.at(K_PAIRS+2*B_ENTRIES+1),0u);
      EXPECT_LE(shortResult.report.at(K_PAIRS+2*B_ENTRIES+1),kPromise);
      u.constants[C_REG+2*R_ENT+1] = kPromise;
      EXPECT_EQ(unpack(u,run(u,true)),expected);
    }
  }
  void totals() {
    std::cout << "bin: frames=" << frames << " tiles=" << tiles << " entries=" << entries
              << " incidences=" << segments << " busy=" << busy;
    for (const auto& [name,n] : left) std::cout << ' ' << name << '=' << n;
    std::cout << std::endl;
  }
};

// A denser frame than any on this host: every draw `copies` times, each a
// step to the right and down, so that no copy hides the frame.
corpus::Picture stacked(corpus::Picture p, int copies) {
  auto list = p.list;
  std::vector<scene::Draw2> values;
  list.draws.clear();
  p.maps.clear();
  for (size_t i=0; i<p.list.draws.size(); ++i) for (int k=0; k<copies; ++k) {
    auto& d = values.emplace_back(*p.frame->overlay.at(0)->draws[i]);
    d.transform[4] += float(37*k);
    d.transform[5] -= float(23*k);
    auto& t = list.draws.emplace_back(p.list.draws[i]).transform;
    t.e = d.transform[4] + .5f*float(list.width);
    t.f = .5f*float(list.height) - d.transform[5];
    p.maps.push_back(fill_map(d,std::nullopt,1,list.width,list.height));
  }
  scene::DescriptionBuilder db;
  db.view(*p.frame->view);
  db.overlay_step(std::move(values));
  p.list = std::move(list);
  p.frame = db.finish();
  return p;
}

TEST(Front, Fixtures) {
  PLD_GPU_OPEN(d,tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  ASSERT_EQ(d->validationState().api,api_validation());
  Runner runner(*d);
  using namespace scene;
  auto draw = [](curve::Path p) {
    Draw2 a;
    std::vector<uint8_t> v;
    std::vector<Vec2> xy;
    for (auto verb : p.verbs()) v.push_back(uint8_t(verb));
    for (auto q : p.points()) xy.push_back({q.x,q.y});
    a.geometry = GeometryRef::generated(make_path32(std::move(v),std::move(xy)));
    a.transform = {1,0,0,-1,0,0};
    a.color = {.5f,.25f,.25f,1};
    a.opacity = 1;
    a.entity = 97;
    return a;
  };
  auto check = [&](int width, int height, std::vector<Draw2> draws, bool control=false) {
    View v;
    v.frame_size = {float(width),float(height)};
    DescriptionBuilder db;
    db.view(v);
    db.overlay_step(std::move(draws));
    auto f = db.finish();
    t0::OverlayLists lists;
    testing::tier0_lists(*f,width,height,{},kCurveTolerance,lists);
    std::vector<std::vector<LastMap>> maps;
    testing::n5_lists(*f,width,height,{},kCurveTolerance,lists,maps);
    runner.check(*f,lists.steps.at(0),maps.at(0),control);
  };
  check(65,33,{});
  for (auto& t : testing::boundary_pairs()) {
    SCOPED_TRACE(t.name);
    check(32,32,{draw(testing::polygon(t.first,-8,-8)),draw(testing::polygon(t.second,-8,-8))});
  }
  auto solid = draw(testing::polygon({{-50,-50},{50,-50},{50,50},{-50,50}}));
  auto clear = solid;
  clear.opacity = 0;
  auto edge = draw(testing::polygon({{-9000,-4},{9000,3},{4500,200}}));
  edge.fill_rule = schema::FillRule::EvenOdd;
  check(65,47,{edge,clear,solid,edge});
  check(32,32,{draw(testing::polygon({{-16,-16},{12,15},{-16,15}}))},true);
  check(16384,16,{edge});
  curve::Path p;
  p.move_to({0,0}).quad_to({-4,-15},{-14,2}).cubic_to({12,5},{7,10},{-2,-6});
  auto stroke = draw(p);
  stroke.stroke = Stroke{2};
  check(32,35,{draw(p),stroke});
  auto zoom = draw(testing::polygon({{1000,1000},{1000.01f,1000},{1000,1000.02f}}));
  zoom.transform = {1234.56f,0,0,-1234.56f,-1234560,1234560};
  check(48,48,{zoom});
  // Long curves beside each side of the view, and across it, in a shape of short lines else: each
  // alone, so that no other verb's bounds hide its own.
  for (const int turn : {0, 1, 2, 3}) for (const float out : {180.f, 150.f}) for (const float bend : {10.f, 60.f}) {
    curve::Path beside;
    beside.move_to({-out,-150});
    for (int k = 0; k < 3; ++k) beside.quad_to({-out-bend,-100.f+100*k},{-out,-50.f+100*k});
    for (int k = 1; k < 7; ++k) beside.line_to({-out+10*k,150});
    for (int k = 0; k < 60; ++k) beside.line_to({-out+60,150.f-5*k});
    for (int k = 6; k >= 0; --k) beside.line_to({-out+10*k,-150});
    auto a = draw(beside), b = a;
    const float c = turn == 0 ? 1.f : turn == 2 ? -1.f : 0.f, s = turn == 1 ? 1.f : turn == 3 ? -1.f : 0.f;
    a.transform = b.transform = {c,s,-s,c,0,0};
    b.stroke = Stroke{3};
    check(320,320,{a});
    check(320,320,{b});
  }
  // Strokes whose sides the kernels cut: of every bend, width, cap and join, some of them partly or wholly out of view, turned
  // and grown, and a few that go on far beyond it. Then as large on the screen far into a zoom, away from the origin; and at
  // last curves of up to half a million px, large beside what the zoom shows of them.
  std::mt19937 random(11);
  const auto in = [&](double from, double to) { return float(from + (to-from)*double(random())/4294967296.); };
  for (int frame_ = 0; frame_ < 110; ++frame_) {
    const bool large = frame_ >= 90;
    const float zoom = frame_ < 60 ? 1 : large ? (frame_ < 100 ? 100 : 400) : frame_ < 70 ? 100 : frame_ < 80 ? 1000 : 10000;
    std::vector<Draw2> draws;
    for (int k = 0; k < 9; ++k) {
      const float size = std::exp2(in(1,large ? 7 : frame_%10 == 9 ? 14 : 9)), bend = std::exp2(in(-4,1));
      curve::Path path;
      curve::Point at{in(-200,200),in(-200,200)};
      float heading = in(0,6.28);
      const auto step = [&](float turn) {
        heading += in(-turn,turn);
        at = {at.x+.3f*size*std::cos(heading),at.y+.3f*size*std::sin(heading)};
        return at;
      };
      const curve::Point place = frame_ < 60 ? curve::Point{} : large ? at : curve::Point{in(-1000,1000),in(-1000,1000)};
      const auto far = [&](curve::Point q) { return large ? q : curve::Point{place.x+q.x/zoom,place.y+q.y/zoom}; };
      path.move_to(far(at));
      for (int n = int(in(1,6)); n > 0; --n) {
        const auto a = step(n%3 ? 0 : 2), b = step(bend), c = step(bend);
        if (n%4 == 1) path.quad_to(far(a),far(b));
        else path.cubic_to(far(a),far(b),far(c));
      }
      if (k%4 == 3) path.close();
      auto a = draw(path);
      const float turn = in(0,6.28), grow = zoom*std::exp2(in(-1,1));
      a.transform = {grow*std::cos(turn),grow*std::sin(turn),-grow*std::sin(turn),grow*std::cos(turn),in(-30,30),in(-30,30)};
      a.transform[4] -= a.transform[0]*place.x+a.transform[2]*place.y;
      a.transform[5] -= a.transform[1]*place.x+a.transform[3]*place.y;
      a.stroke = Stroke{std::exp2(in(-1,6))/zoom,schema::LineJoin(k%3),schema::LineCap(frame_%3)};
      draws.push_back(a);
    }
    SCOPED_TRACE(::testing::Message() << "strokes " << frame_);
    check(318,234,std::move(draws));
  }
  // Multi-block scans, many duplicate geometry references, and a tile
  // at the current P6 depth limit. Entirely synthetic, so hosts without
  // the captured corpus still exercise these shapes.
  std::vector<Draw2> grid;
  auto stamp = draw(p);
  stamp.opacity = .75f;
  for (int i = 0; i < 4097; ++i) {
    stamp.transform[4] = float((i%96)*40-1900);
    stamp.transform[5] = float((i/96)*48-1056);
    grid.push_back(stamp);
  }
  check(3840,2160,std::move(grid));
  check(16,16,std::vector<Draw2>(512,draw(p)));
  runner.totals();
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(Front, Corpus) {
  const char* paths = std::getenv("PLD_BIN_CORPUS");
  if (!paths) GTEST_SKIP() << "set PLD_BIN_CORPUS to the manifest's PDL paths (colon separated)";
  PLD_GPU_OPEN(d,tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  ASSERT_EQ(d->validationState().api,api_validation());
  Runner runner(*d);
  std::istringstream input(paths);
  for (std::string file; std::getline(input,file,':');) {
    corpus::Corpus corpus(file);
    const int maxScale = std::getenv("PLD_BIN_NATIVE") ? 1 : 2;
    for (int scale = 1; scale <= maxScale; ++scale) {
      for (U f = 0; f < corpus.source.frame_count; ++f) {
        SCOPED_TRACE(runner.frames);
        auto p = corpus.picture(f,float(scale));
        if (const char* copies = std::getenv("PLD_BIN_STACK")) p = stacked(std::move(p),std::stoi(copies));
        runner.check(*p.frame,p.list,p.maps);
        if (HasFailure()) return;
      }
    }
  }
  runner.totals();
  EXPECT_GT(runner.frames,0u);
  EXPECT_TRUE(tk::noErrors(*d));
}
}  // namespace
}  // namespace palladion::render::coverage2d::bin
