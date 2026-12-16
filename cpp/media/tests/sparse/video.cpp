// Isolated fixed-transform, opaque finished-colour probe. No encoder or ID products.
#include "oracle.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_sparse_video_shaders.h"
#include <iostream>
#include <atomic>

namespace palladion::sparse {
using namespace gpu;
namespace tk = gpu::testkit;
using enum Access;
using Saved = std::shared_ptr<Product>;

struct Paint {
    B ids;
    U width, height, columns, edit;
    B target;
};
struct alignas(16) Reader {
    float y[4], cb[4], cr[4];
    U w,h,pitch,patched;
    B nv12, directory, base, strip, luma, chroma;
};
using P = sh::push::paint::p;
using R = sh::push::reader::g;
static_assert(sizeof(Paint) == P::size && offsetof(Paint,target) == P::offset::target);
static_assert(sizeof(Reader) == R::size && offsetof(Reader,nv12) == R::offset::nv12 &&
              offsetof(Reader,base) == R::offset::base && offsetof(Reader,chroma) == R::offset::chroma);

Reader constants(Scene s, bool patch) {
    constexpr auto tags = media::kVideoTags;
    constexpr double r = tags.kr, b = tags.kb, g = 1-r-b;
    constexpr double y = tags.fullRange ? 255 : 219, c = tags.fullRange ? 255 : 224;
    return {{float(r*y),float(g*y),float(b*y),tags.fullRange ? 0.f : 16.f},
            {float(-r/(2*(1-b))*c),float(-g/(2*(1-b))*c),float(0.5*c),128},
            {float(0.5*c),float(-g/(2*(1-r))*c),float(-b/(2*(1-r))*c),128},
            s.w,s.h,s.pitch,U(patch),0,0,0,0,0,0};
}

TextureDesc rgba(U w, U h) {
    return {Format::RGBA8Unorm,w,h,1,1,1,kTexStorage|kTexSampled};
}

// Cold: publish just the dense finished texture. Subsequent requests bind
// that same product irrespective of the order in which edits arrive.
void publish(Device& d, Scene s, Saved& base, int denseEdit = -1) {
    auto tex = rgba(s.w,s.h);
    if (denseEdit >= 0) tex.usage |= kTexCopyDst;
    base = d.product(d.derivedBudget(),{{SlotKind::Texture,0,tex,"base"}},"fixed");
    ASSERT_EQ(base->state(),ProductState::Empty) << base->refusal();
    PassGraph g;
    g.slots = {{.own=Ownership::SharedDerived,.kind=SlotKind::Texture,.produced=true,.texture=tex}};
    g.uses = {{0,Write,kStageCompute}};
    g.passes = {{PassKind::Compute,0,1}};
    const B bytes = B(s.w)*s.h*4;
    if (denseEdit >= 0) {
        g.slots.push_back({.memory=Memory::Stream,.key=1,.bytes=bytes,.texture={}});
        g.uses = {{1,Read,kStageCopy},{0,Write,kStageCopy}};
        g.passes = {{PassKind::Copy,0,2}};
    }
    g.lists = {{0,1}};
    g.segments = {{0,1}};
    Bindings bind;
    bind.slots.resize(1);
    bind.slots[0].product = base;
    auto pipe = d.computePipeline({sh::paint(),"materialize","dense"});
    ASSERT_TRUE(pipe);
    auto a = d.admit(d.frameBudget(),d.need(g));
    ASSERT_TRUE(a.frame) << a.what;
    if (denseEdit >= 0) {
        auto dst = a.frame->stream(1,bytes);
        ASSERT_GE(dst.size(),bytes);
        for (U y = 0; y < s.h; ++y) for (U x = 0; x < s.w; ++x) {
            U rgb = s.colour(x,y,U(denseEdit));
            std::memcpy(dst.data()+4*(s.w*y+x),&rgb,4);
        }
    }
    auto rec = d.record(a.frame,g,bind);
    auto* list = rec->list(0);
    ASSERT_TRUE(list) << rec->refusal();
    if (denseEdit >= 0) {
        ASSERT_TRUE(list->copy(0,0,0,bytes,0,s.w*4));
    } else {
        auto* e = list->compute(0);
        ASSERT_TRUE(e);
        const Paint p{0,s.w,s.h,s.cols(),0,e->handle(0)};
        e->dispatch(pipe.get(),&p,sizeof p,(s.w+7)/8,(s.h+7)/8);
        e->end();
    }
    ASSERT_TRUE(list->end()) << rec->refusal();
    const SegmentRef ref{rec,0};
    const auto serial = d.submit({&ref,1});
    ASSERT_NE(serial,0u) << rec->refusal();
    ASSERT_EQ(d.wait(serial).outcome,Outcome::Completed);
    a.frame->release();
    ASSERT_EQ(base->state(),ProductState::Complete);
    if (denseEdit < 0) std::cout << "base RGBA8=" << B(s.w)*s.h*4 << " derived_budget_used=" << d.derivedBudget().used() << '\n';
}

void convert(Device& d, Scene s, U edit, const Saved& base, Result& out, Saved* retain = nullptr) {
    const auto ids = s.changes(edit);
    const Plan p = plan(d.facts().limits,s.w,s.h,s.pitch,ids);
    const bool patch = edit != 0;
    ASSERT_EQ(p.route,patch ? Route::Patch : Route::Dense);
    const U n = U(ids.size());
    const B dirBytes = p.rank.size()*sizeof(Rank), idBytes = n*sizeof(U);
    enum : U { Base, Words, Y, UV, YRead, UVRead, Strip, RankStream, TileStream };
    if (retain) {
        ASSERT_FALSE(patch);
        *retain = d.product(d.derivedBudget(),{{SlotKind::Bytes,s.size(),{},"NV12"}},"immutable words");
        ASSERT_EQ((*retain)->state(),ProductState::Empty) << (*retain)->refusal();
    }
    PassGraph g;
    g.slots = {{.own=Ownership::SharedDerived,.kind=SlotKind::Texture,.texture=base->component(0).texture},
               {.memory=Memory::Readback,.key=Words,.bytes=s.size(),.texture={}},
               {.kind=SlotKind::Texture,.key=Y,.texture={Format::R8Unorm,s.w,s.h,1,1,1,kTexStorage|kTexCopySrc}},
               {.kind=SlotKind::Texture,.key=UV,.texture={Format::RG8Unorm,s.w/2,s.h/2,1,1,1,kTexStorage|kTexCopySrc}},
               {.memory=Memory::Readback,.key=YRead,.bytes=B(s.w)*s.h,.texture={}},
               {.memory=Memory::Readback,.key=UVRead,.bytes=B(s.w)*s.h/2,.texture={}}};
    const U coldCopy = U(g.slots.size());
    if (retain) {
        g.slots[Words] = {.own=Ownership::SharedDerived,.produced=true,.bytes=s.size(),.texture={}};
        g.slots.push_back({.memory=Memory::Readback,.key=coldCopy,.bytes=s.size(),.texture={}});
    }
    auto pass = [&](PassKind kind, std::initializer_list<UseDecl> uses) {
        g.passes.push_back({kind,U(g.uses.size()),U(uses.size())});
        g.uses.insert(g.uses.end(),uses);
    };
    if (patch) {
        g.slots.push_back({.kind=SlotKind::Texture,.key=Strip,.texture=rgba(64,4*n)});
        g.slots.push_back({.memory=Memory::Stream,.key=RankStream,.bytes=dirBytes,.texture={}});
        g.slots.push_back({.memory=Memory::Stream,.key=TileStream,.bytes=idBytes,.texture={}});
        pass(PassKind::Compute,{{TileStream,Read,kStageCompute},{Strip,Write,kStageCompute}});
    }
    pass(PassKind::Fill,{{Words,Write,kStageCopy}});
    for (bool planes : {false,true}) {
        const U first = U(g.uses.size());
        g.uses.push_back({Base,Read,kStageCompute});
        if (patch) g.uses.insert(g.uses.end(),{{Strip,Read,kStageCompute},{RankStream,Read,kStageCompute}});
        if (planes) g.uses.insert(g.uses.end(),{{Y,Write,kStageCompute},{UV,Write,kStageCompute}});
        else g.uses.push_back({Words,ReadWrite,kStageCompute});
        g.passes.push_back({PassKind::Compute,first,U(g.uses.size())-first});
    }
    if (retain) pass(PassKind::Copy,{{Words,Read,kStageCopy},{coldCopy,Write,kStageCopy}});
    pass(PassKind::Copy,{{Y,Read,kStageCopy},{YRead,Write,kStageCopy}});
    pass(PassKind::Copy,{{UV,Read,kStageCopy},{UVRead,Write,kStageCopy}});
    g.lists = {{0,U(g.passes.size())}};
    g.segments = {{0,1}};
    Bindings bind;
    bind.slots.resize(g.slots.size());
    bind.slots[Base].product = base;
    if (retain) bind.slots[Words].product = *retain;
    auto paint = d.computePipeline({sh::paint(),"materialize","patch"});
    auto words = d.computePipeline({sh::reader(),"csBuffer","NV12 buffer"});
    auto planes = d.computePipeline({sh::reader(),"csPlanes","NV12 planes"});
    ASSERT_TRUE(paint && words && planes);
    auto a = d.admit(d.frameBudget(),d.need(g));
    ASSERT_TRUE(a.frame) << a.what;
    if (patch) {
        auto ranks = a.frame->stream(RankStream,dirBytes);
        auto tiles = a.frame->stream(TileStream,idBytes);
        ASSERT_GE(ranks.size(),dirBytes);
        ASSERT_GE(tiles.size(),idBytes);
        std::memcpy(ranks.data(),p.rank.data(),dirBytes);
        std::memcpy(tiles.data(),ids.data(),idBytes);
    }
    auto rec = d.record(a.frame,g,bind);
    auto* list = rec->list(0);
    ASSERT_TRUE(list) << rec->refusal();
    U index = 0;
    if (patch) {
        auto* e = list->compute(index++);
        ASSERT_TRUE(e);
        const Paint draw{e->address(0),64,4*n,s.cols(),edit,e->handle(1)};
        e->dispatch(paint.get(),&draw,sizeof draw,8,(n+1)/2);
        e->end();
    }
    ASSERT_TRUE(list->fill(index++,0,s.size(),0)) << rec->refusal();
    for (bool toPlanes : {false,true}) {
        auto* e = list->compute(index++);
        ASSERT_TRUE(e);
        auto r = constants(s,patch);
        r.base = e->handle(0);
        if (patch) {
            r.strip = e->handle(1);
            r.directory = e->address(2);
        }
        const U dst = patch ? 3 : 1;
        if (toPlanes) {
            r.luma = e->handle(dst);
            r.chroma = e->handle(dst+1);
            e->dispatch(planes.get(),&r,sizeof r,(s.w+15)/16,(s.h+15)/16);
        } else {
            r.nv12 = e->address(dst);
            e->dispatch(words.get(),&r,sizeof r,(s.w+63)/64,(s.h+15)/16);
        }
        e->end();
    }
    if (retain) ASSERT_TRUE(list->copy(index++,0,0,s.size()));
    ASSERT_TRUE(list->copy(index++,0,0,B(s.w)*s.h,0,s.w));
    ASSERT_TRUE(list->copy(index++,0,0,B(s.w)*s.h/2,0,s.w));
    ASSERT_TRUE(list->end()) << rec->refusal();
    rec->onSegment([&](SegmentEvent& event) {
        if (event.completion().outcome != Outcome::Completed) return;
        for (U slot : {Words,YRead,UVRead}) {
            const auto b = rec->readback(retain && slot == Words ? coldCopy : slot);
            auto& bytes = slot == Words ? out.buffer : out.planes;
            bytes.insert(bytes.end(),b.begin(),b.end());
        }
    });
    const SegmentRef ref{rec,0};
    const auto serial = d.submit({&ref,1});
    ASSERT_NE(serial,0u) << rec->refusal();
    ASSERT_EQ(d.wait(serial).outcome,Outcome::Completed);
    std::cout << "edit=" << edit << " rgba_strip=" << 1024*n << " directory=" << dirBytes
              << " draw_ids=" << idBytes << " nv12_active=" << B(s.w)*s.h*3/2 << " pitched=" << s.size()
              << " both_with_readbacks_reserved=" << a.frame->reserved() << '\n';
    a.frame->release();
    if (retain) ASSERT_EQ((*retain)->state(),ProductState::Complete);
    ASSERT_EQ(out.buffer.size(),s.size());
    ASSERT_EQ(out.planes.size(),B(s.w)*s.h*3/2);
}

void equal_bytes(const char* dest, const Bytes& got, const Bytes& want) {
    ASSERT_EQ(got.size(),want.size());
    const auto i = std::mismatch(got.begin(),got.end(),want.begin()).first;
    if (i != got.end()) {
        const auto j = i-got.begin();
        ADD_FAILURE() << dest << " first byte " << j << ": " << int(*i) << " vs fresh " << int(want[j]);
    }
}

void open_reference(Device& d, std::unique_ptr<rhi::Device>& oracle, std::atomic<U>& errors) {
    const bool kernels = tk::runsKernels(d);
    // The locked CPU Vulkan driver lacks RHI's required samples.4x.
    // It checks selection against dense N2, not the production converter.
    const bool software = tk::executor() == "lavapipe";
    if (kernels) ASSERT_TRUE(d.validationState().api);
    if (kernels && !software) {
        const bool metal = tk::executor() == "metal";
        if (metal) ASSERT_TRUE(d.validationState().shader);
        rhi::DeviceOptions opts;
        opts.validation = true;
        opts.onError = [&](const char* m) { ++errors; std::cerr << m << '\n'; };
        oracle = rhi::createDevice(metal ? rhi::Backend::Metal : rhi::Backend::Vulkan,opts);
        ASSERT_TRUE(oracle);
        ASSERT_TRUE(oracle->caps().validation);
        ASSERT_EQ(oracle->caps().adapter,d.facts().adapter);
    }
}

void fresh(Device& d, rhi::Device* oracle, Scene s, U edit, Result& want) {
    if (oracle) {
        ASSERT_NO_FATAL_FAILURE(ordinary(*oracle,s,edit,want));
    } else {
        ASSERT_EQ(tk::executor(),"lavapipe");
        Saved dense;
        ASSERT_NO_FATAL_FAILURE(publish(d,s,dense,int(edit)));
        ASSERT_NO_FATAL_FAILURE(convert(d,s,0,dense,want));
    }
}

TEST(SparseVideo, BothNativeLayoutsAgainstTodaysConverter) {
    PLD_GPU_OPEN(d,tk::options());
    const bool kernels = tk::runsKernels(*d);
    std::atomic<U> errors{0};
    std::unique_ptr<rhi::Device> oracle;
    ASSERT_NO_FATAL_FAILURE(open_reference(*d,oracle,errors));
    U compared = 0;
    for (Scene s : {Scene{516,34,544},Scene{1920,1080,1920},Scene{3840,2160,4096}}) {
        ASSERT_EQ(plan(d->facts().limits,s.w,s.h,s.pitch,{}).route,Route::Dense);
        Saved base;
        ASSERT_NO_FATAL_FAILURE(publish(*d,s,base));
        std::vector<U> edits{0,2,1,0,1};
        if (s.h == 1080) edits.push_back(3);
        if (s.h == 2160) edits = {0,3};
        Result cold;
        for (U edit : edits) {
            SCOPED_TRACE(::testing::Message() << s.w << " edit=" << edit);
            Result got;
            ASSERT_NO_FATAL_FAILURE(convert(*d,s,edit,base,got));
            if (kernels) {
                Result want;
                ASSERT_NO_FATAL_FAILURE(fresh(*d,oracle.get(),s,edit,want));
                equal_bytes("buffer",got.buffer,want.buffer);
                equal_bytes("planes",got.planes,want.planes);
                if (!edit) cold = std::move(want);
                else {
                    EXPECT_TRUE(cold.buffer != want.buffer);
                    EXPECT_TRUE(cold.planes != want.planes);
                }
                ++compared;
            }
        }
    }
    if (oracle) EXPECT_EQ(oracle->errorCount(),0u);
    oracle.reset();
    EXPECT_EQ(errors.load(),0u);
    EXPECT_TRUE(tk::noErrors(*d));
    if (kernels) EXPECT_EQ(compared,13u);
    if (kernels && !HasFailure()) std::cout << (tk::executor() == "lavapipe" ? "dense N2" : "production RHI")
        << ": both layouts equal fresh on " << compared << " frames, validated\n";
}

// Buffer layout only. One complete copy even for A -> A, no dependency on
// an encoder retaining any previous frame in a recycled surface.
void scatter(Device& d, Scene s, U edit, const Saved& source, Bytes& result) {
    ASSERT_EQ(source->state(),ProductState::Complete);
    ASSERT_EQ(source->component(0).bytes,s.size());
    const auto ids = s.changes(edit);
    const U n = U(ids.size());
    const auto& limits = d.facts().limits;
    ASSERT_EQ(route(limits,s.w,s.h,s.pitch,ids,Sink::Scatter),n ? Route::Patch : Route::Dense);
    const B idBytes = n*sizeof(U);
    using Layout = sh::push::scatter::g;
    static_assert(Layout::size == sizeof(Reader) && Layout::offset::ids == offsetof(Reader,directory) &&
                  Layout::offset::strip == offsetof(Reader,strip) && Layout::offset::nv12 == offsetof(Reader,nv12));
    PassGraph g;
    g.slots = {{.own=Ownership::SharedDerived,.bytes=s.size(),.texture={}},
               {.memory=Memory::Readback,.key=1,.bytes=s.size(),.texture={}}};
    g.uses = {{0,Read,kStageCopy},{1,Write,kStageCopy}};
    g.passes = {{PassKind::Copy,0,2}};
    if (n) {
        g.slots.push_back({.memory=Memory::Stream,.key=2,.bytes=idBytes,.texture={}});
        g.slots.push_back({.kind=SlotKind::Texture,.key=3,.texture=rgba(64,4*n)});
        g.uses.insert(g.uses.end(),{{2,Read,kStageCompute},{3,Write,kStageCompute},
                                    {2,Read,kStageCompute},{3,Read,kStageCompute},{1,Write,kStageCompute}});
        g.passes.push_back({PassKind::Compute,2,2});
        g.passes.push_back({PassKind::Compute,4,3});
    }
    g.lists = {{0,U(g.passes.size())}};
    g.segments = {{0,1}};
    Bindings b;
    b.slots.resize(g.slots.size());
    b.slots[0].product = source;
    auto paint = d.computePipeline({sh::paint(),"materialize","patch"});
    auto update = d.computePipeline({sh::scatter(),"csScatter","replace cells"});
    ASSERT_TRUE(paint && update);
    auto a = d.admit(d.frameBudget(),d.need(g));
    ASSERT_TRUE(a.frame) << a.what;
    if (n) {
        auto dst = a.frame->stream(2,idBytes);
        ASSERT_GE(dst.size(),idBytes);
        std::memcpy(dst.data(),ids.data(),idBytes);
    }
    auto rec = d.record(a.frame,g,b);
    auto* list = rec->list(0);
    ASSERT_TRUE(list) << rec->refusal();
    ASSERT_TRUE(list->copy(0,0,0,s.size()));
    if (n) {
        auto* e = list->compute(1);
        ASSERT_TRUE(e);
        const Paint draw{e->address(0),64,4*n,s.cols(),edit,e->handle(1)};
        e->dispatch(paint.get(),&draw,sizeof draw,8,(n+1)/2);
        e->end();
        e = list->compute(2);
        ASSERT_TRUE(e);
        Reader r = constants(s,false);
        r.directory = e->address(0); // the scatter module binds the tile IDs here
        r.strip = e->handle(1);
        r.nv12 = e->address(2);
        e->dispatch(update.get(),&r,sizeof r,1,n);
        e->end();
    }
    ASSERT_TRUE(list->end()) << rec->refusal();
    rec->onSegment([&](SegmentEvent& event) {
        if (event.completion().outcome != Outcome::Completed) return;
        const auto bytes = rec->readback(1);
        result.assign(bytes.begin(),bytes.end());
    });
    const SegmentRef ref{rec,0};
    const auto serial = d.submit({&ref,1});
    ASSERT_NE(serial,0u) << rec->refusal();
    ASSERT_EQ(d.wait(serial).outcome,Outcome::Completed);
    std::cout << "scatter edit=" << edit << " tiles=" << n << " copy=" << s.size()
              << " reserved=" << a.frame->reserved() << '\n';
    a.frame->release();
    ASSERT_EQ(result.size(),s.size());
}

TEST(SparseVideo, OnlyPitchedNv12SurvivesAcrossBufferEdits) {
    PLD_GPU_OPEN(d,tk::options());
    const bool kernels = tk::runsKernels(*d);
    std::atomic<U> errors{0};
    std::unique_ptr<rhi::Device> oracle;
    ASSERT_NO_FATAL_FAILURE(open_reference(*d,oracle,errors));
    U compared = 0;
    for (Scene s : {Scene{516,34,544},Scene{1920,1080,1920},Scene{3840,2160,4096}}) {
        Saved nv;
        Result cold;
        std::weak_ptr<Product> old;
        {
            Saved rgba;
            ASSERT_NO_FATAL_FAILURE(publish(*d,s,rgba));
            old = rgba;
            ASSERT_NO_FATAL_FAILURE(convert(*d,s,0,rgba,cold,&nv));
        }
        ASSERT_TRUE(old.expired());
        if (kernels) {
            Result want;
            ASSERT_NO_FATAL_FAILURE(fresh(*d,oracle.get(),s,0,want));
            equal_bytes("cold",cold.buffer,want.buffer);
        }
        std::cout << "held NV12=" << nv->component(0).bytes << " derived_charge=" << d->derivedBudget().used() << '\n';
        std::vector<U> edits{2,1,0,1};
        if (s.h == 1080) edits.push_back(3);
        if (s.h == 2160) edits = {3,0};
        for (U edit : edits) {
            SCOPED_TRACE(::testing::Message() << s.w << " edit=" << edit);
            Bytes got;
            ASSERT_NO_FATAL_FAILURE(scatter(*d,s,edit,nv,got));
            if (!kernels) continue;
            // Render the entire requested picture separately, after the
            // candidate finished. Never use the patch path as its oracle.
            Result want;
            ASSERT_NO_FATAL_FAILURE(fresh(*d,oracle.get(),s,edit,want));
            ++compared;
            EXPECT_EQ(want.buffer != cold.buffer,edit != 0);
            equal_bytes("scatter",got,want.buffer);
        }
    }
    if (oracle) EXPECT_EQ(oracle->errorCount(),0u);
    oracle.reset();
    EXPECT_EQ(errors.load(),0u);
    if (kernels) EXPECT_EQ(compared,11u);
    if (kernels && !HasFailure()) std::cout << (tk::executor() == "lavapipe" ? "dense N2" : "production RHI")
        << ": NV12 scatter equal fresh on " << compared << " requests after 3 cold starts, validated\n";
    EXPECT_TRUE(tk::noErrors(*d));
}
}
