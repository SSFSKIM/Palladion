// PDL -> Hybrid64 -> one-step composite -> RGBA8Unorm -> NV12 buffer.
// No dense Y5, linear or RGBA allocation on an edit. Test-only, no daemon.
#include "output.h"
#include "chunks.h"
#include "previous.h"
#include "source.h"
#include "palladion/perf/pdl.h"
#include "palladion/shaders/pld_overlay2d_shaders.h"
#include "palladion/shaders/pld_motion_shaders.h"
#include "palladion/shaders/pld_sparse_finish.h"
#include <filesystem>
#include <cstdlib>
#include <iostream>
#include <array>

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

using Held = std::unique_ptr<ReadbackHold>;

// Same four kernels for dense frames and compact strips. The latter is
// already 64 wide and 4N tall: all its chroma cells are tile-local.
void read_picture(Device& d, const pq::StripBuffer& input, Held& result) {
    ASSERT_FALSE(result);
    const auto& limits = d.facts().limits;
    const pq::Source src(input);
    const auto& sec = src.section;
    const U w = sec.uniforms.width, h = sec.uniforms.height;
    Scene scene{w,h,w};
    ASSERT_EQ(route(limits,w,h,w,{},Sink::Ranked),Route::Dense);
    ASSERT_EQ(sec.uniforms.wide_w,64u);
    ASSERT_EQ(sec.work.tiles_per_group,1u);
    const B pixels = B(w)*h, words = sec.words*4;
    using Ink = render::tier0::Paint;
    const B inks = std::max<B>(1,sec.paints)*sizeof(Ink);
    constexpr float background[4]{0.032f,0.012f,0.08f,0.f};
    ASSERT_LE(std::max({words,inks,pixels*16}),limits.maxSlotBytes);
    enum : U { Output, Commands, Inks, Bg, Y5, Linear, Final };
    PassGraph g;
    g.slots = {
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
    pass(PassKind::Compute,{{Commands,Read,kStageCompute},{Inks,Read,kStageCompute},{Y5,Write,kStageCompute}});
    pass(PassKind::Compute,{{Bg,Read,kStageCompute},{Y5,Read,kStageCompute},{Linear,Write,kStageCompute}});
    pass(PassKind::Compute,{{Linear,Read,kStageCompute},{Final,Write,kStageCompute}});
    pass(PassKind::Compute,{{Final,Read,kStageCompute},{Output,Write,kStageCompute}});
    g.lists = {{0,U(g.passes.size())}};
    g.segments = {{0,1}};
    auto resolve = ov::shaders::overlay2d_resolve();
    auto simple = d.computePipeline({resolve,"resolve_simple","simple"});
    auto complex = d.computePipeline({resolve,"resolve_complex","complex"});
    auto composite = d.computePipeline({motion::motion(),"csComposite","2D"});
    auto pack = d.computePipeline({finish::finish(),"finishColour","rgba"});
    auto video = d.computePipeline({sh::reader(),"csBuffer","readback"});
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
    auto rec = d.record(a.frame,g);
    auto* list = rec->list(0);
    ASSERT_TRUE(list) << rec->refusal();
    auto* e = list->compute(0);
    ASSERT_TRUE(e);
    ov::ResolvePush r{sec.uniforms,e->address(0),e->address(1),e->address(2),0};
    for (bool deep : {false,true}) {
        const auto n = deep ? r.u.complex_n : r.u.simple_n;
        if (!n) continue;
        auto grid = ov::grid(n,1);
        e->dispatch(deep ? complex.get() : simple.get(),&r,sizeof r,grid.x,grid.y);
    }
    e->end();
    e = list->compute(1);
    ASSERT_TRUE(e);
    // HasOverlay | First | Last. Background in the table, no view or ID claims.
    Compose c{0,e->address(0),0,0,e->address(1),0,w,h,1,2|16|32,0,0,w,h,0,0,0,0,0,e->handle(2)};
    e->dispatch(composite.get(),&c,sizeof c,(w+7)/8,(h+7)/8);
    e->end();
    e = list->compute(2);
    ASSERT_TRUE(e);
    Finish f{w,h,e->handle(0),e->handle(1)};
    e->dispatch(pack.get(),&f,sizeof f,(w+7)/8,(h+7)/8);
    e->end();
    e = list->compute(3);
    ASSERT_TRUE(e);
    auto yuv = constants(scene,false);
    yuv.nv12 = e->address(1);
    yuv.base = e->handle(0);
    e->dispatch(video.get(),&yuv,sizeof yuv,(w+63)/64,(h+15)/16);
    e->end();
    ASSERT_TRUE(list->end()) << rec->refusal();
    rec->onSegment([&](SegmentEvent& event) {
        if (event.completion().outcome != Outcome::Completed) return;
        result = rec->holdReadback(Output);
        if (!result) event.reject("NV12 hold refused");
    });
    const SegmentRef ref{rec,0};
    const auto serial = d.submit({&ref,1});
    ASSERT_NE(serial,0u) << rec->refusal();
    ASSERT_EQ(d.wait(serial).outcome,Outcome::Completed);
    a.frame->release();
    ASSERT_TRUE(result);
    ASSERT_EQ(result->bytes().size(),scene.size());
}

void file_pair(Device& d,U height) {
    const char* dir = std::getenv("PQ_MVT_DIR");
    ASSERT_TRUE(dir);
    auto read = [&](U i) {
        auto file = std::to_string(i)+"-"+std::to_string(height)+".pdl";
        return perf::pdl::read((std::filesystem::path(dir)/file).string());
    };
    auto start = read(1198), fade = read(1139);
    pq::Frame a{perf::pdl::frame(start,0,1),{}}, b{perf::pdl::frame(fade,0,1),{}};
    const U w = height*16/9;
    const B bytes = B(w)*height*3/2;
    ASSERT_EQ(a.list.width,int(w));
    ASSERT_EQ(a.list.height,int(height));
    ASSERT_EQ(a.list.draws.size(),139u);
    const bool kernels = tk::runsKernels(d);
    pq::ThreadPool pool{1};
    pq::StripBuilder builder{pool};
    auto pinned = pq::fresh(builder,a.list);
    const auto budget = d.frameBudget().used();
    Held base;
    ASSERT_NO_FATAL_FAILURE(read_picture(d,pinned,base));
    const auto baseCharge = d.frameBudget().used()-budget;
    EXPECT_GE(baseCharge,bytes);
    auto moved = a, off = a;
    for (size_t i=a.list.draws.size()-6;i<a.list.draws.size();++i)
        moved.list.draws[i].transform = curve::Affine::translate(.375f,-.125f)*a.list.draws[i].transform;
    off.list.draws.back().transform = curve::Affine::translate(float(w),0)*a.list.draws.back().transform;

    // Revision changes only the middle position. It repaints instead of
    // translating. On revision each override uses the old picture at
    // its own position, without any old base texture or strip recipe.
    const std::array<const pq::Frame*,5> original{&a,&b,&moved,&off,&a};
    const std::array<const pq::Frame*,5> revision{&a,&b,&b,&off,&a};
    std::array<ir::Hash,5> hashes{};
    const auto root = std::filesystem::path(tk::artifacts());
    if (kernels) ASSERT_FALSE(root.empty());
    Parts parts;
    for (bool revised : {false,true}) {
        SCOPED_TRACE(::testing::Message() << height << " revised=" << revised);
        const auto& sequence = revised ? revision : original;
        auto name = "mvt-"+std::to_string(height)+(revised ? "-revision" : "-original");
        auto path = (root/(name+".mkv")).string();
        B readback = revised ? 0 : bytes;
        B decoded = 0;
        U written = 0;
        for (U j=0;j<parts.size();++j) {
            // Same live immutable inputs at every position of this cut,
            // same fixed conversion and codec. Never persist pointers as
            // keys: this is a controlled edit, not cross-job key discovery.
            if (revised && std::equal(original.begin()+cuts[j],original.begin()+cuts[j+1],
                                      revision.begin()+cuts[j])) continue;
            std::string old;
            if (revised && kernels) {
                ASSERT_LE(cuts[j+1]-cuts[j],2u);
                auto prior = media::run(media::pinnedTool("ffmpeg"),{
                    "-nostdin","-v","error","-xerror","-filter_threads","1","-threads","1",
                    "-i",(root/parts[j]).string(),"-map","0:v:0","-fps_mode","passthrough",
                    "-threads","1","-pix_fmt","nv12","-f","rawvideo","pipe:1"});
                ASSERT_EQ(prior.status,0) << prior.err;
                old = std::move(prior.out);
                ASSERT_TRUE(matches(old,bytes,std::span(hashes).subspan(cuts[j],cuts[j+1]-cuts[j])));
                decoded += old.size();
            }
            parts[j] = name+"-part-"+std::to_string(j)+".mkv";
            std::unique_ptr<media::ChildProcess> pipe;
            if (kernels) {
                std::string error;
                pipe = encoder((root/parts[j]).string(),w,height,error);
                ASSERT_TRUE(pipe) << error;
            }
            for (U i=cuts[j]; i<cuts[j+1]; ++i) {
                const auto& frame = *sequence[i];
                auto p = pq::decide(revised ? *original[i] : a,pinned,frame,d.facts().limits.maxTextureExtent);
                ASSERT_TRUE(p);
                if (revised) {
                    ASSERT_TRUE(pinned.tiles.empty());
                    ASSERT_EQ(p->route,i==2 ? pq::Route::Local : pq::Route::Same);
                    std::cout << "source " << height << " position=" << i << " tiles=" << p->dirty.size() << '\n';
                }
                ASSERT_EQ(p->dirty.empty(),revised ? i!=2 : (i==0 || i==4));
                Held patch;
                if (!p->dirty.empty()) {
                    auto strip = pq::override_tiles(builder,*p,pinned,frame.list);
                    ASSERT_NO_FATAL_FAILURE(read_picture(d,strip,patch));
                    ASSERT_EQ(patch->bytes().size(),384*p->dirty.size());
                    readback += patch->bytes().size();
                }
                if (kernels) {
                    auto source = revised
                        ? std::as_bytes(std::span(old)).subspan((i-cuts[j])*bytes,bytes) : base->bytes();
                    auto data = stage(w,height,source,p->dirty,patch ? patch->bytes() : PlaneBytes{});
                    if (!revised) hashes[i] = ir::blake3(data);
                    patch.reset(); // only the pipe's own contiguous vector goes into the queue
                    ASSERT_TRUE(pipe->write(std::move(data))) << pipe->diagnostics();
                }
                ++written;
            }
            if (kernels) ASSERT_TRUE(pipe->close()) << pipe->diagnostics();
        }
        ASSERT_EQ(written,revised ? 2u : 5u);
        if (!revised) {
            base.reset();
            pinned = {};
            d.wait(d.mark());
            ASSERT_EQ(d.frameBudget().used(),budget);
        }
        if (!kernels) continue;
        ASSERT_EQ(decoded,revised ? 2*bytes : 0);
        ASSERT_NO_FATAL_FAILURE(assemble(root,parts,name));

        // No verification raster or decoder inside the candidate's delivery.
        Bytes expected;
        expected.reserve(bytes*sequence.size());
        for (U i=0;i<sequence.size();++i) {
            Held dense;
            ASSERT_NO_FATAL_FAILURE(read_picture(d,pq::fresh(builder,sequence[i]->list),dense));
            const auto src = dense->bytes();
            ASSERT_EQ(src.size(),bytes);
            if (i!=0)
                ASSERT_EQ(std::equal(src.begin(),src.end(),expected.begin()),i==4)
                    << "expected a visible edit except on the final return, position " << i;
            auto digest = ir::blake3({reinterpret_cast<const uint8_t*>(src.data()),src.size()});
            ASSERT_EQ(digest != hashes[i],revised && i==2);
            expected.insert(expected.end(),src.begin(),src.end());
        }
        ASSERT_NO_FATAL_FAILURE(verify_file(path,w,height,expected));
        std::cout << "FFV1 " << height << " revised=" << revised << " held=" << (revised ? 0 : baseCharge) << " decoded=" << decoded
                  << " readback=" << readback << " pipe=" << written*bytes
                  << " file=" << std::filesystem::file_size(path) << '\n';
    }
    d.wait(d.mark());
    EXPECT_EQ(d.frameBudget().used(),budget);
}

TEST(JoinedFile, Mvt) {
    const auto name = tk::executor();
    ASSERT_TRUE(name == "trace-apple" || name == "trace-vulkan" || name == "lavapipe");
    PLD_GPU_OPEN(d,tk::options());
    ASSERT_EQ(tk::runsKernels(*d),name == "lavapipe");
    if (tk::runsKernels(*d)) ASSERT_TRUE(d->validationState().api);
    for (U h : {1080,2160}) ASSERT_NO_FATAL_FAILURE(file_pair(*d,h));
    EXPECT_TRUE(tk::noErrors(*d));
}
}
}
