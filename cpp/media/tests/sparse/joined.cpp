// PDL -> Hybrid64 -> one-step composite -> RGBA8Unorm -> NV12 buffer.
// No dense Y5, linear or RGBA allocation on an edit. Test-only, no daemon.
#include "output.h"
#include "source.h"
#include "palladion/perf/pdl.h"
#include "palladion/shaders/pld_overlay2d_shaders.h"
#include "palladion/shaders/pld_motion_shaders.h"
#include "palladion/shaders/pld_sparse_finish.h"
#include <filesystem>
#include <cstdlib>
#include <iostream>
#include <numeric>

namespace palladion::sparse {
namespace {
using namespace gpu;
namespace tk = gpu::testkit;
namespace ov = render::overlay2d;
namespace motion = render::regions::shaders;
using enum Access;

struct Compose {
    B runs, tables, tiles, samples, overlay, ids;
    U w, h, count, flags, x0, y0, x1, y1;
    B ow, s, edge, view_ids, overlay_ids, picture;
};
struct Finish { U w,h; B linear,encoded; };
using C = motion::push::motion::g;
using F = finish::push::finish::p;
static_assert(sizeof(Compose) == C::size && offsetof(Compose,picture) == C::offset::picture &&
              offsetof(Compose,overlay) == C::offset::overlay && offsetof(Compose,x1) == C::offset::hi);
static_assert(sizeof(Finish) == F::size && offsetof(Finish,encoded) == F::offset::encoded);

void render(Device& d, Scene scene, const pq::StripBuffer& input, std::span<const U> dirty,
            Saved& base, Bytes& result) {
    const bool patch = !dirty.empty();
    const auto& limits = d.facts().limits;
    ASSERT_EQ(route(limits,scene.w,scene.h,scene.pitch,dirty,Sink::Scatter),patch ? Route::Patch : Route::Dense);
    const pq::Source src(input);
    const auto& sec = src.section;
    const U w = sec.uniforms.width, h = sec.uniforms.height;
    ASSERT_EQ(w,patch ? 64 : scene.w);
    ASSERT_EQ(h,patch ? dirty.size()*4 : scene.h);
    ASSERT_EQ(sec.uniforms.wide_w,64u);
    ASSERT_EQ(sec.work.tiles_per_group,1u);
    const B pixels = B(w)*h, words = sec.words*4;
    using Ink = render::tier0::Paint;
    const B inks = std::max<B>(1,sec.paints)*sizeof(Ink);
    constexpr float background[4]{0.032f,0.012f,0.08f,0.f};
    ASSERT_LE(std::max({words,inks,pixels*16}),limits.maxSlotBytes);
    ASSERT_EQ(bool(base),patch);
    if (!patch)
        base = d.product(d.derivedBudget(),{{SlotKind::Bytes,scene.size(),{},"NV12"}},"2D video base");
    ASSERT_EQ(base->state(),patch ? ProductState::Complete : ProductState::Empty);
    ASSERT_EQ(base->component(0).bytes,scene.size());
    enum : U { NV, Output, Commands, Inks, Bg, Y5, Linear, Final, Dirty };
    PassGraph g;
    g.slots = {{.own=Ownership::SharedDerived,.produced=!patch,.bytes=scene.size(),.texture={}},
               {.memory=Memory::Readback,.key=Output,.bytes=scene.size(),.texture={}},
               {.memory=Memory::Stream,.key=Commands,.bytes=words,.texture={}},
               {.memory=Memory::Stream,.key=Inks,.bytes=inks,.texture={}},
               {.memory=Memory::Stream,.key=Bg,.bytes=sizeof background,.texture={}},
               {.key=Y5,.bytes=pixels*16,.texture={}},
               {.kind=SlotKind::Texture,.key=Linear,.texture={Format::RGBA32Float,w,h,1,1,1,kTexStorage|kTexSampled}},
               {.kind=SlotKind::Texture,.key=Final,.texture=rgba(w,h)}};
    auto pass = [&](PassKind type, std::initializer_list<UseDecl> uses) {
        g.passes.push_back({type,U(g.uses.size()),U(uses.size())});
        g.uses.insert(g.uses.end(),uses);
    };
    auto copy = [&] { pass(PassKind::Copy,{{NV,Read,kStageCopy},{Output,Write,kStageCopy}}); };
    if (patch) {
        g.slots.push_back({.memory=Memory::Stream,.key=Dirty,.bytes=dirty.size_bytes(),.texture={}});
        copy();
    } else pass(PassKind::Fill,{{NV,Write,kStageCopy}});
    pass(PassKind::Compute,{{Commands,Read,kStageCompute},{Inks,Read,kStageCompute},{Y5,Write,kStageCompute}});
    pass(PassKind::Compute,{{Bg,Read,kStageCompute},{Y5,Read,kStageCompute},{Linear,Write,kStageCompute}});
    pass(PassKind::Compute,{{Linear,Read,kStageCompute},{Final,Write,kStageCompute}});
    if (patch) pass(PassKind::Compute,{{Final,Read,kStageCompute},{Output,Write,kStageCompute},{Dirty,Read,kStageCompute}});
    else {
        pass(PassKind::Compute,{{Final,Read,kStageCompute},{NV,Write,kStageCompute}});
        copy();
    }
    g.lists = {{0,U(g.passes.size())}};
    g.segments = {{0,1}};
    Bindings bindings;
    bindings.slots.resize(g.slots.size());
    bindings.slots[NV].product = base;
    auto resolve = ov::shaders::overlay2d_resolve();
    auto simple = d.computePipeline({resolve,"resolve_simple","simple"});
    auto complex = d.computePipeline({resolve,"resolve_complex","complex"});
    auto composite = d.computePipeline({motion::motion(),"csComposite","2D"});
    auto pack = d.computePipeline({finish::finish(),"finishColour","rgba"});
    auto video = patch ? d.computePipeline({sh::scatter(),"csScatter","update"}) :
                         d.computePipeline({sh::reader(),"csBuffer","full"});
    ASSERT_TRUE(simple && complex && composite && pack && video);
    auto a = d.admit(d.frameBudget(),d.need(g));
    ASSERT_TRUE(a.frame) << a.what;
    auto commands = a.frame->stream(Commands,words);
    auto paints = a.frame->stream(Inks,inks);
    auto bg = a.frame->stream(Bg,sizeof background);
    ASSERT_GE(commands.size(),words);
    ASSERT_GE(paints.size(),inks);
    ASSERT_GE(bg.size(),sizeof background);
    ov::pack(sec,{reinterpret_cast<U*>(commands.data()),sec.words},
                 {reinterpret_cast<Ink*>(paints.data()),sec.paints});
    std::memcpy(bg.data(),background,sizeof background);
    if (patch) {
        auto ids = a.frame->stream(Dirty,dirty.size_bytes());
        ASSERT_GE(ids.size(),dirty.size_bytes());
        std::memcpy(ids.data(),dirty.data(),dirty.size_bytes());
    }
    auto rec = d.record(a.frame,g,bindings);
    auto* list = rec->list(0);
    ASSERT_TRUE(list) << rec->refusal();
    if (patch) ASSERT_TRUE(list->copy(0,0,0,scene.size()));
    else ASSERT_TRUE(list->fill(0,0,scene.size(),0));
    auto* e = list->compute(1);
    ASSERT_TRUE(e);
    ov::ResolvePush r{sec.uniforms,e->address(0),e->address(1),e->address(2),0};
    for (bool deep : {false,true}) {
        const auto n = deep ? r.u.complex_n : r.u.simple_n;
        if (!n) continue;
        auto grid = ov::grid(n,1);
        e->dispatch(deep ? complex.get() : simple.get(),&r,sizeof r,grid.x,grid.y);
    }
    e->end();
    e = list->compute(2);
    ASSERT_TRUE(e);
    // HasOverlay | First | Last. Background in the table, no view or ID claims.
    Compose c{0,e->address(0),0,0,e->address(1),0,w,h,1,2|16|32,0,0,w,h,0,0,0,0,0,e->handle(2)};
    e->dispatch(composite.get(),&c,sizeof c,(w+7)/8,(h+7)/8);
    e->end();
    e = list->compute(3);
    ASSERT_TRUE(e);
    Finish f{w,h,e->handle(0),e->handle(1)};
    e->dispatch(pack.get(),&f,sizeof f,(w+7)/8,(h+7)/8);
    e->end();
    e = list->compute(4);
    ASSERT_TRUE(e);
    auto yuv = constants(scene,false);
    yuv.nv12 = e->address(1);
    if (patch) {
        yuv.strip = e->handle(0);
        yuv.directory = e->address(2);
        e->dispatch(video.get(),&yuv,sizeof yuv,1,U(dirty.size()));
    } else {
        yuv.base = e->handle(0);
        e->dispatch(video.get(),&yuv,sizeof yuv,(w+63)/64,(h+15)/16);
    }
    e->end();
    if (!patch) ASSERT_TRUE(list->copy(5,0,0,scene.size()));
    ASSERT_TRUE(list->end()) << rec->refusal();
    rec->onSegment([&](SegmentEvent& event) {
        if (event.completion().outcome != Outcome::Completed) return;
        auto bytes = rec->readback(Output);
        result.assign(bytes.begin(),bytes.end());
    });
    const SegmentRef ref{rec,0};
    const auto serial = d.submit({&ref,1});
    ASSERT_NE(serial,0u) << rec->refusal();
    ASSERT_EQ(d.wait(serial).outcome,Outcome::Completed);
    ASSERT_EQ(base->state(),ProductState::Complete);
    std::cout << "joined " << w << "x" << h << " pixels=" << pixels
              << " cpu_stream=" << words+inks+sizeof background+dirty.size_bytes()
              << " frame_reserved=" << a.frame->reserved() << " copy=" << scene.size() << '\n';
    a.frame->release();
    ASSERT_EQ(result.size(),scene.size());
}

void sequence(Device& d,U height) {
    const char* dir = std::getenv("PQ_MVT_DIR");
    ASSERT_TRUE(dir);
    auto read = [&](U i) {
        auto file = std::to_string(i)+"-"+std::to_string(height)+".pdl";
        return perf::pdl::read((std::filesystem::path(dir)/file).string());
    };
    auto start = read(1198), fade = read(1139);
    pq::Frame a{perf::pdl::frame(start,0,1),{}}, b{perf::pdl::frame(fade,0,1),{}};
    const U w = height*16/9;
    const Scene scene{w,height,w};
    ASSERT_EQ(a.list.width,int(w));
    ASSERT_EQ(a.list.height,int(height));
    ASSERT_EQ(a.list.draws.size(),139u);
    pq::ThreadPool pool{1};
    pq::StripBuilder builder{pool};
    auto pinned = pq::fresh(builder,a.list);
    Saved nv;
    Bytes cold;
    ASSERT_NO_FATAL_FAILURE(render(d,scene,pinned,{},nv,cold));
    const bool kernels = tk::runsKernels(d);
    auto check = [&](const char* name,const pq::Frame& frame,pq::Route expected,U n) {
        SCOPED_TRACE(name);
        auto p = pq::decide(a,pinned,frame,d.facts().limits.maxTextureExtent);
        ASSERT_TRUE(p);
        ASSERT_EQ(p->route,expected);
        ASSERT_EQ(p->dirty.size(),n);
        Bytes got;
        if (n) {
            auto strip = pq::override_tiles(builder,*p,pinned,frame.list);
            ASSERT_NO_FATAL_FAILURE(render(d,scene,strip,p->dirty,nv,got));
        } else {
            ASSERT_NO_FATAL_FAILURE(scatter(d,scene,0,nv,got));
        }
        // Force an independent full raster, composite, and dense conversion.
        auto all = pq::fresh(builder,frame.list);
        Saved other;
        Bytes want;
        ASSERT_NO_FATAL_FAILURE(render(d,scene,all,{},other,want));
        if (kernels) {
            auto changed = std::inner_product(cold.begin(),cold.end(),want.begin(),size_t{0},
                                              std::plus<>(),std::not_equal_to<>());
            std::cout << "mvt " << height << " " << name << " tiles=" << n << " changed=" << changed
                      << " compared=" << want.size() << '\n';
            EXPECT_EQ(changed != 0,n != 0);
            equal_bytes(name,got,want);
        }
    };
    ASSERT_NO_FATAL_FAILURE(check("repaint",b,pq::Route::Repaint,height == 1080 ? 61 : 176));
    auto moved = a;
    for (size_t i = a.list.draws.size()-6; i < a.list.draws.size(); ++i)
        moved.list.draws[i].transform = curve::Affine::translate(.375f,-.125f)*a.list.draws[i].transform;
    ASSERT_NO_FATAL_FAILURE(check("subpixel",moved,pq::Route::Local,height == 1080 ? 76 : 252));
    auto off = a;
    off.list.draws.back().transform = curve::Affine::translate(float(w),0)*a.list.draws.back().transform;
    ASSERT_NO_FATAL_FAILURE(check("clear",off,pq::Route::Local,height == 1080 ? 24 : 92));
    ASSERT_NO_FATAL_FAILURE(check("return",a,pq::Route::Same,0));
}

TEST(JoinedVideo, Mvt) {
    const auto name = tk::executor();
    ASSERT_TRUE(name == "trace-apple" || name == "trace-vulkan" || name == "lavapipe");
    PLD_GPU_OPEN(d,tk::options());
    ASSERT_EQ(tk::runsKernels(*d),name == "lavapipe");
    if (tk::runsKernels(*d)) ASSERT_TRUE(d->validationState().api);
    for (U h : {1080,2160}) ASSERT_NO_FATAL_FAILURE(sequence(*d,h));
    EXPECT_TRUE(tk::noErrors(*d));
}
}
}
