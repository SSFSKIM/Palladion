// Development package pair, colour only, fixed 1-step, FFV1, no daemon.
#include "picture.h"
#ifdef PLD_PRIVATE_BOUND
#include "bound.h"
#include "lag.h"
#include "rate_check.h"
#endif
#include "chunks.h"
#ifdef PLD_PRIVATE_WORKER
#include "worker/hint.h"
#include "worker/reader.h"
#include "palladion/scene/frame_program.h"
#include "palladion/ir/self_check.h"
#endif
#include "support.h"
#include "previous.h"
#include "palladion/curve/shape_key.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier1/tier1.h"

namespace palladion::sparse {
namespace {
constexpr U width=1920, height=1080, cut=6;
struct Clip {
    std::string name;
    U duration,rate,start,change,end;
    // SHA256 of C11's concatenated lowercase hex keys per package, no separators.
    std::string original,edit;
};
Clip selection() {
    const auto* select=std::getenv("PQ_SCREEN");
    if (select && std::string_view(select)=="illustration") {
        if (!std::getenv("PQ_HOLDS") || std::getenv("PQ_FULL_FLIGHT"))
            throw std::invalid_argument("illustration screen requires held cold trial");
        select=nullptr;
    }
    if (!select) return {"illustration",360,60,174,181,270,
        "1ee5d40ec5e0bff2488436925046a3c126f498c0a86adb64ffc7c66dd8eef4a2",
        "4a0fc0417c68769666d88ee6d0612c4566fae7a490ed5d9eb17c66706c6eb228"};
    if (std::getenv("PQ_FULL_FLIGHT")) throw std::invalid_argument("ambiguous selection");
    if (std::string_view(select)=="recap") return {"recap",1439,30,666,677,1439,
        "cab805a916c8af22817c5e04595bb5ea1b7b7a18ad6917bd2c2d6335e5d3a852",
        "45e57248564e287b3ad93fb0a72733976eaaf17d6a9eb4924543706cf9ad4dbe"};
    if (std::string_view(select)=="physics" || std::string_view(select)=="physics-order")
        return {"physics",1110,30,std::string_view(select)=="physics-order"?612u:168u,179,1110,
        "b42931efe7e0e1e567bee9333385e4bc377e800ed78d6921134be18dd96bbc90",
        "4a9e5c05e2773ec50c026542f879b90d53fcb97696f7d30e49025aff6516bfb8"};
    throw std::invalid_argument("unknown screen");
}
using Raw=std::vector<uint8_t>;
using Keys=std::vector<ir::Hash>;
using Files=std::vector<std::string>;

constexpr std::array<U,18> expected{565,573,578,581,502,547,547,551,515,
                                    523,535,537,553,567,569,574,575,624};

render::tier0::PathResource resources(const eval::SceneEvaluator& source) {
    return [&source](const schema::Hash256& hash) {
        ir::Hash h;
        for (U i=0;i<32;++i) h.bytes[i]=hash.bytes()->Get(i);
        return source.resource(h).value();
    };
}

// Same evaluator and list expansion as the package comparison at 40eb83a29.
struct Package {
    ir::Diagnostics diag;
    Raw bytes;
    std::optional<ir::Container> file;
    std::optional<eval::SceneEvaluator> scene;

    Package(const std::filesystem::path& path,const Clip& clip) {
        std::string err;
        bytes=ir::read_file(path.string(),err).value();
        file.emplace(ir::parse_container(bytes,ir::Verify::Full,diag).value());
        scene.emplace(eval::SceneEvaluator::create(*file,diag).value());
        pq::require(scene->duration()==clip.duration && scene->grid().num()==clip.rate && scene->grid().den()==1,"film");
    }
    render::tier0::PathResource resource() { return resources(*scene); }
    Keys keys(U first,U n) {
        Keys result;
        for (U i=0;i<n;++i) {
            auto s=scene->snapshot(first+i,1,diag).value();
            result.push_back(ir::frame_key(*flatbuffers::GetRoot<schema::FrameSnapshot>(s.data())));
        }
        return result;
    }
};

struct Input {
    render::tier0::OverlayLists lists;
    pq::Frame frame;
    std::array<float,4> bg{};
    Raw bytes;
    const schema::FrameSnapshot& snapshot() const {
        return *flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
    }
    Input(Package& src,U pos) : Input(src.scene->snapshot(pos,1,src.diag).value(),src.resource()) {}
    Input(Raw data,const render::tier0::PathResource& get) : bytes(std::move(data)) {
        const auto& s=snapshot();
        auto t=s.tier1();
        pq::require(!t || ((!t->draws() || !t->draws()->size()) && (!t->cards() || !t->cards()->size())),"3D");
        const auto rgb=render::tier1::Tier1Pass::background_linear(*s.view());
        std::copy(rgb.begin(),rgb.end(),bg.begin());
        render::tier0::overlay_lists(s,width,height,get,render::tier0::kFlattenTolerance,lists);
        pq::require(lists.steps.size()==1,"shutter");
        frame.list=std::move(lists.steps.front());
        frame.camera=pq::Affine::scale(s.view()->frame_size()->x());
    }
};

void verify_flight(const std::string& path,const Files& hashes,U rate,bool rgb) {
    ASSERT_NO_FATAL_FAILURE(verify_info(path,width,height,rate,U(hashes.size()),rgb));
    auto result=media::run(media::pinnedTool("ffmpeg"),{
        "-nostdin","-v","error","-xerror","-filter_threads","1","-threads","1","-i",path,
        "-map","0:v:0","-fps_mode","passthrough","-threads","1","-pix_fmt",rgb?"rgba":"nv12",
        "-f","framehash","-hash","sha256","pipe:1"});
    ASSERT_EQ(result.status,0) << result.err;
    std::istringstream lines(result.out);
    size_t frame=0;
    for (std::string line;std::getline(lines,line);) {
        if (line.starts_with('#')) continue;
        ASSERT_LT(frame,hashes.size());
        ASSERT_GE(line.size(),64u);
        ASSERT_EQ(line.substr(line.size()-64),hashes[frame]) << "position in clip " << frame;
        ++frame;
    }
    ASSERT_EQ(frame,hashes.size());
}

enum class Arm { Seed, Dense, Book, Decode };
struct Work {
    U parts{}, starts{}, written{}, holds{}, fresh{}, same{}, local{}, missed{};
    B decoderStarts{}, readerPeak{};
    B decoded{}, readback{}, probes{}, disk{}, built{}, originalBytes{}, headers{};
};

std::filesystem::path segment_path(const std::filesystem::path& folder) {
    if (folder.string().find('%')!=std::string::npos)
        throw std::invalid_argument("segment directory contains filename pattern");
    return folder/"%d.mkv";
}

#ifdef PLD_PRIVATE_WORKER
void check_direct(const Work& work,const direct_rows::Charges& charges,bool rgb,bool kernels) {
    EXPECT_EQ(work.local,18u);
    EXPECT_EQ(charges.hashes,0u) << "use the Worker identity, not rehashed snapshots";
    EXPECT_EQ(work.headers,10016u) << "assemble only the selected headers";
    EXPECT_EQ(work.readback,(rgb?1024:384)*10016u);
    if (kernels) {
        const B bytes=B(width)*height*(rgb?8:3)/2;
        EXPECT_EQ(work.decoded,18*bytes);
        EXPECT_EQ(work.decoderStarts,1u);
        EXPECT_EQ(work.readerPeak,bytes) << "reader may stage a picture, not a whole part";
    }
}
#endif

struct FilmIO {
    Device& d;
    const Clip& clip;
    const U first,n;
    const bool rgb=std::getenv("PQ_RGBA")!=nullptr;
    const B frameBytes=rgb ? B(width)*height*4 : B(width)*height*3/2;
    const std::filesystem::path root=tk::artifacts();
    const bool kernels=tk::runsKernels(d);
    pq::ThreadPool pool{1};
    pq::StripBuilder builder{pool};
    std::vector<U> edges;
    Files original;
    Keys staged;
    FilmIO(Device& dev,const Clip& input,U start,U count,U part=cut,bool shortTail=false)
        : d(dev),clip(input),first(start),n(count) {
        pq::require(n && (shortTail || n%cut==0) && (!kernels || !root.empty()),"cut");
        for (U i=0;i<n;i+=part) edges.push_back(i);
        edges.push_back(n);
    }

    void dense(const Input& input,Raw& data) {
        Held held;
        ASSERT_NO_FATAL_FAILURE(read_picture(d,pq::fresh(builder,input.frame.list),held,input.bg,rgb));
        if (std::getenv("PQ_RGBA")) ASSERT_EQ(held->bytes().size(),B(width)*height*4);
        ASSERT_EQ(held->bytes().size(),frameBytes);
        if (kernels) {
            data.resize(frameBytes);
            std::memcpy(data.data(),held->bytes().data(),frameBytes);
        }
    }

    void decode(U j,std::string& old,Work& work) {
        // Whole-part reader. The last part may be shorter than the GOP.
        const U frames=edges.at(j+1)-edges.at(j);
        auto path=(root/original[j]).string();
        auto result=media::run(media::pinnedTool("ffmpeg"),{
            "-nostdin","-v","error","-xerror","-filter_threads","1","-threads","1","-i",path,
            "-map","0:v:0","-fps_mode","passthrough","-frames:v",std::to_string(frames+1),
            "-threads","1","-pix_fmt",rgb?"rgba":"nv12","-f","rawvideo","pipe:1"});
        ASSERT_EQ(result.status,0) << result.err;
        old=std::move(result.out);
        ASSERT_TRUE(matches(old,frameBytes,std::span(staged).subspan(edges[j],frames)));
        ++work.decoderStarts;
        work.readerPeak=std::max<B>(work.readerPeak,old.size());
        work.decoded+=old.size();
        work.disk+=std::filesystem::file_size(path);
    }

};

#ifdef PLD_PRIVATE_WORKER
// Physics-order: every position changes; no retained evaluator or list.
// This separate run checks the post-encode product, not just strip recipes.
struct WorkerFilm : FilmIO {
    using FilmIO::FilmIO;
    direct_rows::ConsumerBook book{width,height,n,std::getenv("PQ_LAG")?0u:4u<<20,16,true};
    std::weak_ptr<const scene::OpenedScene> originalScene;
    Keys seedKeys;
    std::vector<std::array<float,4>> backgrounds;

    static U slice(U t) { return t/30/27*10 + t%30/3; }

#ifdef PLD_PRIVATE_BOUND
    using Digest = std::array<uint8_t,32>;
    std::vector<uint8_t> seedTruth;
    struct Profile {
        U grid, capacity, outer, middle, packets;
    };
    static constexpr std::array<Profile,3> profiles{{
        {100,28,17,18,42}, {225,46,32,30,60}, {450,79,52,46,90}
    }};
    const bool grouped=std::getenv("PQ_BANK")!=nullptr;
    auto arms() const { return std::span(profiles).first(grouped?3:1); }
    auto folder(Profile p) const { return grouped ? root/std::to_string(p.grid) : root; }

    // Controls only. Re-slice the common dense original, or encode a whole
    // independently verified picture sequence to check compressed packets.
    void full_encode(const std::filesystem::path& src,const std::filesystem::path& dst,U grid) {
        auto result=media::run(media::pinnedTool("ffmpeg"),{
            "-nostdin","-v","error","-xerror","-n","-filter_threads","1","-threads","1","-i",src.string(),
            "-map","0:v:0","-fps_mode","passthrough","-threads","1","-c:v","ffv1","-level","3",
            "-pix_fmt",rgb?"bgra":"yuv420p","-g","6","-slices",std::to_string(grid),"-slicecrc","1",dst.string()});
        ASSERT_EQ(result.status,0) << result.err;
    }

    // One cold pass. The oracle is not built until the file is closed.
    template<class Reader>
    void cold(const std::filesystem::path& dir) {
        using direct_rows::Charges;
        using direct_rows::LocalRows;
        using direct_rows::HistoryGrid;
        using direct_rows::Revision;
        using Book=direct_rows::BasicBook<Reader>;
        using direct_rows::Rows;
        constexpr bool automatic=std::is_same_v<Reader,direct_rows::ColourOnly>;
        constexpr U depth=automatic?4:1;
        const bool motion=clip.name=="physics";
        const bool holds=automatic && !motion;
        const bool fast=clip.name=="illustration";
        // The motion clip starts with an empty ring. After four dense
        // parts, a clean part supplies a later sparse one across wrap.
        struct Expected {
            std::vector<U> slots;
            U rate, frames, repeats, reused, cells, staged, groups;
            std::vector<U> recoveries;
        };
        const Expected expected=[&]() -> Expected {
            if (fast) return {{225,19,19,0},60,22,12,8,56808,51336,48,{}};
            if (motion) return {{225,225,225,225,0,22,24,26,28,28},30,60,0,0,222048,222048,120,{}};
            if (holds) return {{225,4,1,0,0,3,4,4},30,48,23,9,52056,51372,42,{60,78}};
            return {{225,5,6},30,18,0,0,50976,50976,30,{}};
        }();
        const auto path=dir/(clip.name+".pldn");
        const auto dest=root/"pending.mkv";
        const auto budget=d.frameBudget().used();
        ASSERT_EQ(clip.rate,expected.rate);
        ASSERT_EQ(n,expected.frames);
        ASSERT_EQ((n+cut-1)/cut,expected.slots.size());
        PQLag* raw=nullptr;
        const int rc=!kernels ? 0 : fast
            ? pq_lag_new_rate(&raw,dest.c_str(),225,rgb,46,n,depth,clip.rate,1)
            : pq_lag_new_depth(&raw,dest.c_str(),225,rgb,46,n,depth);
        std::unique_ptr<PQLag,decltype(&pq_lag_drop)> job(raw,pq_lag_drop);
        ASSERT_EQ(rc,0);
        PQLagTotals totals{};
        PQLagLive live{};
        if (kernels && holds) {
            ASSERT_EQ(pq_lag_direct(job.get()),0);
        }
        U densePackets=0,groups=0,repeats=0,reused=0;
        std::vector<U> recovered;
        B copied=0, replaced=0, readback=0, codec=0;
        {
            ir::Diagnostics diag;
            auto opened=scene::OpenedScene::open_file(path,diag);
            ASSERT_TRUE(opened);
            auto get=resources(opened->evaluator());
            scene::Worker worker(opened);
            LocalRows assembler(pool);
            struct Part {
                U number=UINT32_MAX;
                std::unique_ptr<Book> book;
                std::array<ir::Hash,cut> keys{};
                std::array<std::array<float,4>,cut> bg{};
            };
            std::array<Part,depth> ring;
            std::vector<Keys> hints(depth);
            Charges bill;
            std::optional<ir::Hash> previous;
            Held held;
            int previousMode=-1;
            std::vector<U> previousIds;
            for (U base=0;base<n;base+=cut) {
                std::array<std::shared_ptr<const scene::FrameDescription>,cut> frames;
                std::array<std::optional<Revision>,cut> batch;
                HistoryGrid grid(225);
                const U part=base/cut;
                Part next;
                next.number=part;
                const U length=std::min(cut,n-base);
                auto freshBook=[length] { return std::make_unique<Book>(width,height,length,1u<<20,16,true); };
                next.book=freshBook();
                for (U k=0;k<length;++k) {
                    auto& f=frames[k];
                    f=worker.describe(first+base+k,1,diag);
                    ASSERT_TRUE(f);
                }
                direct_rows::OpeningHint hint;
                if constexpr (automatic) hint.choose(Reader(*frames.front()),part,hints);
                else hint.back=part?1:0;
                U back=hint.back;
                ASSERT_LE(back,std::min(part,depth));
                const auto& donor=ring[(part-back)%depth];
                if (back) {
                    ASSERT_EQ(donor.number,part-back);
                    ASSERT_TRUE(donor.book);
                    for (U k=0;k<length;++k) {
                        const auto& f=frames[k];
                        auto& r=batch[k];
                        r=donor.book->witness(k,Reader(*f),get,&donor.keys[k],f->digest,
                            d.facts().limits.maxTextureExtent,bill,false,true,true,next.book.get());
                        if (!r) { back=0; break; }
                        for (U t:r->dirty) grid.mark(t);
                    }
                }
                auto order=grid.order();
                if (order.ids.size()>46 || order.screen.size()*4>d.facts().limits.maxTextureExtent) back=0;
                if (!back && hint.back) {
                    // Even one refused phase invalidates the whole tentative
                    // successor. Seed every phase again from its full list.
                    next.book.reset();
                    next.book=freshBook();
                    order={};
                }
                const auto& [ids,screen,source]=order;
                const int mode=!back?PQ_LAG_FULL:ids.empty()?PQ_LAG_CLEAN:PQ_LAG_SPARSE;
                ASSERT_EQ(back,expected.slots.at(part)==225?0u:motion?4u:1u) << base;
                std::cout << "opening=" << first+base << " proposed=" << hint.back
                          << " used=" << back << " active=" << ids.size() << "\n";
                ASSERT_EQ(mode==PQ_LAG_FULL?225u:ids.size(),expected.slots.at(base/cut)) << base;
                for (U k=0;k<length;++k) {
                    auto& f=frames[k];
                    // Only the immediately preceding readback can be staged.
                    // Same byte count is insufficient: the ordered cells must
                    // agree. Even on a hit the codec consumes the next phase.
                    const bool repeat=previous && *previous==f->digest;
                    const bool reuse=repeat && held && (k || (previousMode==mode && previousIds==ids));
                    if (repeat) ++repeats;
                    if (reuse) ++reused;
                    else {
                        held.reset();
                        if (repeat && mode!=PQ_LAG_CLEAN) recovered.push_back(first+base+k);
                    }
                    previous=f->digest;
                    if (back) next.bg[k]=donor.bg[k]; // witness matched the entire view
                    if (!back) {
                        Input input(scene::to_snapshot(*f),get);
                        ASSERT_TRUE(next.book->add(k,Reader(*f),f->digest,input.frame.list,bill));
                        next.bg[k]=input.bg;
                        if (!reuse) {
                            auto s=pq::fresh(builder,input.frame.list);
                            ASSERT_NO_FATAL_FAILURE(read_picture(d,s,held,next.bg[k],rgb));
                        }
                    } else if (!ids.empty() && !reuse) {
                        auto& r=*batch[k];
                        donor.book->widen(Reader(*f),get,r,grid,bill);
                        Rows rows;
                        auto s=assembler.assemble(r.selected,screen,rows);
                        ASSERT_EQ(rows.grid,screen.size());
                        ASSERT_NO_FATAL_FAILURE(read_picture(d,s,held,next.bg[k],rgb));
                    }
                    next.keys[k]=f->digest;
                    auto bytes=held?held->bytes().size():0;
                    ASSERT_EQ(bytes,back?screen.size()*(rgb?1024:384):frameBytes);
                    codec+=bytes;
                    if (!reuse) readback+=bytes;
                    if (kernels) {
                        PQLagRow row{};
                        auto data=held?reinterpret_cast<const uint8_t*>(held->bytes().data()):nullptr;
                        ASSERT_EQ(pq_lag_packet_from(job.get(),base+k,mode,back,int(ids.size()),ids.data(),
                            source.data(),int(source.size()),data,int(bytes),&row),0) << base+k;
                        copied+=row.copied;
                        replaced+=row.replaced;
                        densePackets+=row.dense_packets;
                        groups+=row.bank.packets;
                    }
                }
                // At back==depth the target is also the source until the
                // final phase has consumed its history.
                ring[part%depth]=std::move(next);
                hints[part%depth]=std::move(hint.signature);
                previousMode=mode;
                previousIds=std::move(order.ids);
                if (holds) {
                    // Do not drop the just-written generation on a full wrap.
                    // Keep the small hints to reproduce the original scoring.
                    for (auto& old:ring)
                        if (old.book && old.number<part && (hint.dominated & (1u<<(part-old.number-1))))
                            old.book.reset();
                    const auto books=std::count_if(ring.begin(),ring.end(),
                                                   [](const Part& p) { return bool(p.book); });
                    ASSERT_EQ(books,1);
                    if (kernels) {
                        ASSERT_EQ(pq_lag_retire(job.get(),base,hint.dominated,&live),0);
                        ASSERT_EQ(live.packets,length);  // only this part remains
                        ASSERT_EQ(live.copy_bytes,0);
                    }
                }
            }
        }
        d.wait(d.mark());
        ASSERT_EQ(d.frameBudget().used(),budget);
        if (holds) {
            ASSERT_EQ(repeats,expected.repeats);
            ASSERT_EQ(reused,expected.reused);
            ASSERT_EQ(recovered,expected.recoveries);
            std::cout << "staged=" << reused << " recoveries=" << recovered.size()
                      << " codec=" << codec << " workspace=" << live.workspace_peak << "\n";
        } else {
            ASSERT_EQ(repeats,0u);
        }
        ASSERT_EQ(codec,expected.cells*(rgb?1024u:384u));
        ASSERT_EQ(readback,expected.staged*(rgb?1024u:384u));
        std::cout << "cold 225-grid " << clip.name << " positions=" << n << " readback=" << readback << std::endl;
        if (!kernels) return;
        ASSERT_EQ(pq_lag_finish(job.get(),&totals),0);
        job.reset();
        ASSERT_EQ(densePackets,motion?24u:6u);
        ASSERT_GT(copied,0u);
        ASSERT_EQ(groups,expected.groups);
        Package oracle(path,clip);
        Raw truth;
        for (U i=0;i<n;++i) {
            Raw denseBytes;
            ASSERT_NO_FATAL_FAILURE(dense(Input(oracle,first+i),denseBytes));
            auto hash=curve::sha256(denseBytes);
            truth.insert(truth.end(),hash.begin(),hash.end());
        }
        ASSERT_EQ(truth.size(),n*32);
        if (fast) {
            PQRateSeal seal{};
            Raw receipts(expected.slots.size()*32);
            ASSERT_EQ(pq_rate_check(dest.c_str(),rgb,n,clip.rate,1,truth.data(),truth.size(),
                                    receipts.data(),receipts.size(),&seal),0);
            ASSERT_EQ(seal.end_ms,367);
            ASSERT_EQ(seal.read_bytes,std::filesystem::file_size(dest));
            std::cout << "closed at " << seal.end_ms << " ms; verified=" << seal.read_bytes
                      << " nominal duration differs at " << seal.not_adjacent << " positions\n";
        } else {
            Digest digest{};
            ASSERT_EQ(pq_check_positions(dest.c_str(),rgb,truth.data(),digest.data(),n),0);
        }
        ASSERT_NO_FATAL_FAILURE(verify_info(dest.string(),width,height,expected.rate,n,rgb));
        const auto full=root/"dense.mkv";
        ASSERT_NO_FATAL_FAILURE(full_encode(dest,full,225));
        Files actual,ref;
        ASSERT_NO_FATAL_FAILURE(packets(dest.string(),n,actual));
        ASSERT_NO_FATAL_FAILURE(packets(full.string(),n,ref));
        ASSERT_EQ(actual,ref);
        ASSERT_FALSE(::testing::Test::HasFailure());
        std::cout << "lag dense=" << densePackets << " grouped=" << groups << " copied=" << copied
                  << " replaced=" << replaced << " bytes=" << readback << " ring=" << totals.ring_peak
                  << " buffers=" << totals.ring_buffer_peak << " written=" << totals.written << std::endl;
    }

    void deliver_parts(const std::filesystem::path& path,Profile arm) {
        const auto out=folder(arm);
        const auto seed=out/"worker-seed.mkv";
        Digest identity{};
        if (kernels) {
            if (grouped) {
                ASSERT_TRUE(std::filesystem::create_directory(out));
                if (arm.grid==100) std::filesystem::create_hard_link(root/"worker-seed.mkv",seed);
                else ASSERT_NO_FATAL_FAILURE(full_encode(root/"worker-seed.mkv",seed,arm.grid));
            }
            ASSERT_EQ(seedTruth.size(),32*n);
            ASSERT_EQ(pq_check(seed.c_str(),rgb,seedTruth.data(),identity.data()),0);
        }
        ir::Diagnostics diag;
        auto opened=scene::OpenedScene::open_file(path,diag);
        ASSERT_TRUE(opened);
        scene::Worker worker(opened);
        auto get=resources(opened->evaluator());
        direct_rows::LocalRows assembler(pool);
        direct_rows::Charges charges;
        Work work;
        std::string hex;
        PQJoin* raw=nullptr;
        int rc=kernels ? pq_begin(&raw,seed.c_str(),
                                  (out/"pending.mkv").c_str(),rgb,identity.data()) : 0;
        std::unique_ptr<PQJoin,decltype(&pq_drop)> job(raw,pq_drop);
        ASSERT_EQ(rc,0);
        if (kernels && grouped) ASSERT_EQ(pq_group(job.get(),arm.grid,arm.capacity),0);
        PQBankRow row{};
        U calls=0, replaced=0;
        B visible=0, late=0, stored=0, peakPoints=0;
        for (U base=0; base<n; base+=cut) {
            std::array<std::shared_ptr<const scene::FrameDescription>,cut> frames;
            std::array<std::optional<direct_rows::Revision>,cut> revisions;
            direct_rows::HistoryGrid used(arm.grid);
            const B prior=charges.points;
            for (U k=0;k<cut;++k) {
                const U i=base+k;
                auto& f=frames[k];
                f=worker.describe(first+i,1,diag);
                ASSERT_TRUE(f);
                hex+=f->digest.hex();
                const direct_rows::Consumer current(*f);
                visible+=current.size();
                const auto& key=seedKeys.at(i);
                ASSERT_NE(f->digest,key);
                auto& p=revisions[k];
                p=book.witness(i,current,get,&key,f->digest,
                    d.facts().limits.maxTextureExtent,charges,false,true,true);
                ASSERT_TRUE(p) << charges.reason;
                ASSERT_EQ(p->dirty.size(),expected.at(i));
                for (U t : p->dirty) used.mark(t);
                stored+=p->pending.size();
            }
            peakPoints=std::max<B>(peakPoints,charges.points-prior);
            const auto [ids,screen,source]=used.order();
            ASSERT_EQ(ids.size(),base==cut ? arm.middle : arm.outer);
            ASSERT_EQ(screen.size(),source.size());
            ASSERT_LE(screen.size()*4,d.facts().limits.maxTextureExtent);
            for (U k=0;k<cut;++k) {
                const U i=base+k;
                auto& rev=*revisions[k];
                const auto overlaps=charges.overlaps;
                book.widen(direct_rows::Consumer(*frames[k]),get,rev,used,charges);
                late+=charges.overlaps-overlaps;
                direct_rows::Rows rows;
                auto patch=assembler.assemble(rev.selected,screen,rows);
                ASSERT_EQ(rows.grid,screen.size());
                if (!kernels) {
                    // Independent full current expansion, only in the trace.
                    Input input(scene::to_snapshot(*frames[k]),get);
                    auto fresh=direct_rows::compact(pq::fresh(builder,input.frame.list),screen);
                    ASSERT_TRUE(patch.same_content(fresh)) << i;
                }
                work.headers+=rows.grid;
                work.built+=patch.stats.segments;
                Held held;
                ASSERT_NO_FATAL_FAILURE(read_picture(d,patch,held,backgrounds.at(i),rgb));
                auto bytes=held->bytes();
                ASSERT_EQ(bytes.size(),(rgb?1024:384)*rows.grid);
                work.readback+=bytes.size();
                if (kernels) {
                    auto data=reinterpret_cast<const uint8_t*>(bytes.data());
                    if (grouped) {
                        ASSERT_EQ(pq_group_emit(job.get(),i,int(ids.size()),ids.data(),source.data(),
                            int(source.size()),data,int(bytes.size()),&row),0) << i;
                        calls+=row.packets;
                        replaced+=row.relocated;
                    } else ASSERT_EQ(pq_emit(job.get(),i,int(ids.size()),ids.data(),source.data(),
                                             data,int(bytes.size())),0);
                }
                revisions[k].reset();
                frames[k].reset();
            }
        }
        ASSERT_EQ(curve::to_hex(curve::sha256({reinterpret_cast<const uint8_t*>(hex.data()),hex.size()})),
                  "5630a4f887d80cb280b22207c9043314f6ed42084781e2b28249ddf799db737a");
        if (kernels) {
            ASSERT_EQ(pq_finish(job.get()),0);
            ASSERT_EQ(pq_drop(job.release()),0);
        }
        ASSERT_EQ(charges.attempted,n);
        std::cout << "bound grid=" << arm.grid << " descriptions=" << n << " visible=" << visible << " changed=" << charges.changed
                  << " pending=" << stored << " overlaps=" << late << " probes=" << charges.probes
                  << " peakChangedPoints=" << peakPoints << " gathered=" << charges.gathered
                  << " headers=" << work.headers << " segments=" << work.built
                  << " readback=" << work.readback << std::endl;
        const U histories=cut*(2*arm.outer+arm.middle);
        EXPECT_EQ(work.headers,histories*(8100/arm.grid));
        EXPECT_EQ(work.readback,(rgb?1024u:384u)*work.headers);
        if (kernels && grouped) {
            EXPECT_EQ(replaced,histories);
            EXPECT_EQ(calls,arm.packets);
            std::cout << "bank grid=" << arm.grid << " packets=" << calls << " relocated=" << replaced
                      << " contexts=" << row.contexts << " resident=" << row.resident_slices
                      << " buffer=" << row.buffer_capacity << std::endl;
        }
        EXPECT_LT(work.built,413341u); // full-expansion control
        EXPECT_EQ(work.decoderStarts,0u);
        if (kernels) EXPECT_FALSE(std::filesystem::exists(root/"atlas.raw"));
    }
#endif

    void write_atlas(scene::Worker& worker,const render::tier0::PathResource& get,
                     const std::array<bool,100>& used,const std::string& hex,Work& work) {
        // One geometry per clip. Render in screen order, then stack
        // complete 192x108 slices vertically in slice-index order.
        std::vector<U> screen, dest;
        for (U t=0;t<8100;++t) {
            U s=slice(t);
            if (!used[s]) continue;
            screen.push_back(t);
            dest.push_back(81*std::count(used.begin(),used.begin()+s,true) + t/30%27*3 + t%3);
        }
        const U tiles=U(screen.size());
        ASSERT_GT(tiles,0u);
        ASSERT_LE(4*tiles,d.facts().limits.maxTextureExtent);
        std::ofstream out(root/"atlas.raw",std::ios::binary);
        direct_rows::LocalRows assembler(pool);
        ir::Diagnostics diag;
        B snapshotBytes=0;
        for (U i=0;i<n;++i) {
            // Widen BEFORE assembly. Neighbours outside the original
            // proof may contribute. Charge a second describe and full
            // current expansion; no old snapshot or decoded pixels.
            auto f=worker.describe(first+i,1,diag);
            ASSERT_TRUE(f);
            ASSERT_EQ(f->digest.hex(),hex.substr(i*64,64));
            Input input(scene::to_snapshot(*f),get);
            snapshotBytes+=input.bytes.size();
            direct_rows::Rows rows;
            auto patch=assembler.assemble(input.frame.list,screen,rows);
            ASSERT_EQ(rows.grid,tiles);
            work.headers+=rows.grid;
            work.built+=patch.stats.segments;
            Held held;
            ASSERT_NO_FATAL_FAILURE(read_picture(d,patch,held,input.bg,rgb));
            auto bytes=held->bytes();
            ASSERT_EQ(bytes.size(),(rgb?1024:384)*rows.grid);
            work.readback+=bytes.size();
            Raw data(bytes.size());
            auto copy=[&](U offset,U lines,U stride) {
                for (U k=0;k<tiles;++k) {
                    U tile=dest[k];
                    U start=(tile/3*3*lines + tile%3)*stride;
                    for (U r=0;r<lines;++r)
                        std::memcpy(data.data()+offset+start+3*r*stride,
                                    bytes.data()+offset+(k*lines+r)*stride,stride);
                }
            };
            copy(0,4,rgb?256:64);
            if (!rgb) copy(tiles*256,2,64);
            out.write(reinterpret_cast<const char*>(data.data()),data.size());
            ASSERT_TRUE(out);
        }
        out.close();
        ASSERT_TRUE(out);
        std::cout << "atlas tiles=" << tiles << " edit descriptions=" << n*2
                  << " full snapshot bytes=" << snapshotBytes << "\n";
    }

    void deliver(const std::filesystem::path& path,bool seed) {
        const std::string name=seed?"worker-seed":"worker-edit";
        const U parts=U(edges.size()-1);
        SCOPED_TRACE(name);
        ir::Diagnostics diag;
        auto opened=scene::OpenedScene::open_file(path,diag);
        ASSERT_TRUE(opened);
        if (seed) originalScene=opened;
        const auto& source=opened->evaluator();
        ASSERT_EQ(source.duration(),clip.duration);
        ASSERT_EQ(source.grid().num(),clip.rate);
        ASSERT_EQ(source.grid().den(),1);
        scene::Worker worker(opened);
        auto get=resources(source);
        direct_rows::LocalRows assembler(pool);
        direct_rows::Charges charges;
        Work work;
        Files files;
        std::string hex;
        const bool slices=std::getenv("PQ_ATLAS") || std::getenv("PQ_BOUND");
        const bool atlas=slices && !seed;
        std::array<bool,100> used{};
        PictureReader reader;
        std::unique_ptr<media::ChildProcess> pipe;
        if (kernels) ASSERT_TRUE(std::filesystem::create_directory(root/name));
        if (kernels && !atlas) {
            std::string error;
            pipe=encoder(segment_path(root/name).string(),width,height,error,clip.rate,edges.at(1),parts,rgb,slices);
            ASSERT_TRUE(pipe) << error;
            if (!seed) {
                // All parts are selected in this particular window.
                ++work.decoderStarts;
                ASSERT_TRUE(reader.start((root/"worker-seed.ffconcat").string(),rgb,n));
            }
        }
        for (U j=0;j<parts;++j) {
            files.push_back(name+"/"+std::to_string(j)+".mkv");
            if (kernels && !seed && !atlas) work.disk+=std::filesystem::file_size(root/original.at(j));
            for (U i=edges[j];i<edges[j+1];++i) {
                SCOPED_TRACE(first+i);
                auto f=worker.describe(first+i,1,diag);
                ASSERT_TRUE(f);
                hex+=f->digest.hex();
                const direct_rows::Consumer current(*f);
                Raw data;
                if (seed) {
                    Input input(scene::to_snapshot(*f),get);
                    ASSERT_NO_FATAL_FAILURE(dense(input,data));
                    ASSERT_TRUE(book.add(i,current,f->digest,input.frame.list,charges));
                    seedKeys.push_back(f->digest);
                    backgrounds.push_back(input.bg);
                    if (kernels) staged.push_back(ir::blake3(data));
#ifdef PLD_PRIVATE_BOUND
                    if (kernels && std::getenv("PQ_BOUND")) {
                        auto digest=curve::sha256(data);
                        seedTruth.insert(seedTruth.end(),digest.begin(),digest.end());
                    }
#endif
                } else {
                    // Traces model the graph but never publish an image.
                    if (kernels && !atlas) {
                        data.resize(frameBytes);
                        ASSERT_TRUE(reader.read(data,staged.at(i))) << "unverified prior picture";
                        work.readerPeak=std::max<B>(work.readerPeak,data.size());
                        work.decoded+=data.size();
                    }
                    const auto& key=seedKeys.at(i);
                    ASSERT_NE(f->digest,key);
                    auto p=book.witness(i,current,get,&key,f->digest,
                        d.facts().limits.maxTextureExtent,charges,false,true);
                    ASSERT_TRUE(p) << charges.reason;
                    ASSERT_EQ(p->dirty.size(),expected.at(i));
                    if (atlas || (kernels && std::getenv("PQ_SLICE_PROOF"))) {
                        std::ofstream cells(root/name/(std::to_string(i)+".cells"));
                        for (U t : p->dirty) cells << t << '\n';
                        cells.close();
                        ASSERT_TRUE(cells);
                    }
                    if (atlas) {
                        for (U t : p->dirty) used.at(slice(t))=true;
                        continue;
                    }
                    direct_rows::Rows rows;
                    auto patch=assembler.assemble(p->selected,p->dirty,rows);
                    ASSERT_EQ(rows.grid,p->dirty.size());
                    work.headers+=rows.grid;
                    work.built+=patch.stats.segments;
                    // witness checks the entire view identity, including background.
                    Held held;
                    ASSERT_NO_FATAL_FAILURE(read_picture(d,patch,held,backgrounds.at(i),rgb));
                    ASSERT_EQ(held->bytes().size(),(rgb?1024:384)*rows.grid);
                    ++work.local;
                    work.readback+=held->bytes().size();
                    if (kernels) {
                        (rgb?patch_rgba:patch_rows)(width,height,data,p->dirty,held->bytes());
                    }
                }
                if (kernels) {
                    ASSERT_EQ(data.size(),frameBytes);
                    ASSERT_TRUE(pipe->write(std::move(data))) << pipe->diagnostics();
                }
            }
        }
        if (atlas) {
            ASSERT_NO_FATAL_FAILURE(write_atlas(worker,get,used,hex,work));
        } else if (kernels) {
            if (!seed) { ASSERT_TRUE(reader.finish()) << "trailing picture or failed decoder"; }
            ASSERT_TRUE(pipe->close()) << pipe->diagnostics();
        }
        ASSERT_EQ(hex.size(),1152u);
        auto digest=curve::sha256({reinterpret_cast<const uint8_t*>(hex.data()),hex.size()});
        ASSERT_EQ(curve::to_hex(digest),seed ?
            "06344f5b7c873d72ebe76939e16b5c6ffd88c4babe84a2f85bd524464811c96f":
            "5630a4f887d80cb280b22207c9043314f6ed42084781e2b28249ddf799db737a");
        if (seed) {
            ASSERT_EQ(charges.stores,n);
            original=files;
        } else {
            ASSERT_EQ(charges.attempted,n);
            if (atlas) {
                EXPECT_EQ(work.decoderStarts,0u);
                EXPECT_EQ(work.decoded,0u);
                EXPECT_GT(work.readback,0u);
                EXPECT_LT(work.readback,n*frameBytes/4);
                EXPECT_EQ(work.readback,std::filesystem::file_size(root/"atlas.raw"));
            } else check_direct(work,charges,rgb,kernels);
        }
        if (kernels && !atlas) ASSERT_NO_FATAL_FAILURE(assemble(root,files,name,edges));
        std::cout << name << (rgb?" rgba":" nv12") << " book=" << book.used()
                  << " parts=" << parts << " reserved=" << book.bytes() << " keys=" << seedKeys.size()*sizeof(ir::Hash)
                  << " staged=" << staged.size()*sizeof(ir::Hash)
                  << " background=" << backgrounds.size()*sizeof(backgrounds.front())
                  << " groups=" << charges.groups << " gathered=" << charges.gathered
                  << " headers=" << work.headers << " localSegments=" << work.built
                  << " readback=" << (seed?n*frameBytes:work.readback)
                  << " decoders=" << work.decoderStarts << " readerPeak=" << work.readerPeak
                  << " decoded=" << work.decoded << " disk=" << work.disk
                  << " pipe=" << (atlas ? 0 : n*frameBytes) << std::endl;
    }

    void run(const std::filesystem::path& dir) {
        ASSERT_EQ(first,612u);
        ASSERT_EQ(n,expected.size());
        if (std::getenv("PQ_WORKER_CUT")) {
            ASSERT_STREQ(std::getenv("PQ_WORKER_CUT"),"12");
            ASSERT_EQ(edges,(std::vector<U>{0,12,18})) << "must close the short final part";
        } else {
            ASSERT_EQ(edges,(std::vector<U>{0,6,12,18}));
        }
        if (std::getenv("PQ_ATLAS")) {
            ASSERT_TRUE(kernels);
            ASSERT_FALSE(std::getenv("PQ_WORKER_CUT"));
        }
        ASSERT_FALSE(ir::self_check()) << "self-check rebuilds full snapshots";
        auto budget=d.frameBudget().used();
        for (bool seed : {true,false}) {
#ifdef PLD_PRIVATE_BOUND
            if (std::getenv("PQ_BOUND")) {
                ASSERT_FALSE(std::getenv("PQ_ATLAS") || std::getenv("PQ_WORKER_CUT"));
                if (seed) {
                    ASSERT_NO_FATAL_FAILURE(deliver(dir/"physics.pldn",true));
                } else {
                    for (auto arm:arms()) {
                        SCOPED_TRACE(arm.grid);
                        ASSERT_NO_FATAL_FAILURE(deliver_parts(dir/"physics-edit.pldn",arm));
                    }
                }
            } else
#endif
            {
                ASSERT_FALSE(std::getenv("PQ_BOUND")) << "enable PLD_PRIVATE_BOUND";
                ASSERT_NO_FATAL_FAILURE(deliver(dir/(seed?"physics.pldn":"physics-edit.pldn"),seed));
            }
            ASSERT_TRUE(originalScene.expired());
            d.wait(d.mark());
            ASSERT_EQ(d.frameBudget().used(),budget);
        }
        if (!kernels) return;
        // The oracle uses the old, independent SceneEvaluator snapshot route.
        for (bool seed : {true,false}) {
            Package oracle(dir/(seed?"physics.pldn":"physics-edit.pldn"),clip);
            Files hashes;
            Raw truth;
            Keys fresh;
            for (U i=0;i<n;++i) {
                Raw data;
                ASSERT_NO_FATAL_FAILURE(dense(Input(oracle,first+i),data));
                auto hash=curve::sha256(data);
                hashes.push_back(curve::to_hex(hash));
                truth.insert(truth.end(),hash.begin(),hash.end());
                fresh.push_back(ir::blake3(data));
            }
            if (seed) { ASSERT_EQ(staged,fresh); }
            else { ASSERT_NE(staged,fresh); }
#ifdef PLD_PRIVATE_BOUND
            if (std::getenv("PQ_BOUND") && !seed) {
                std::ofstream expectedFile(root/"fresh.sha256");
                for (auto& h : hashes) expectedFile << h << '\n';
                expectedFile.close();
                ASSERT_TRUE(expectedFile);
                ASSERT_EQ(truth.size(),32*n);
                for (auto arm:arms()) {
                    SCOPED_TRACE(arm.grid);
                    auto out=folder(arm);
                    auto candidate=out/"pending.mkv";
                    Digest edit{};
                    ASSERT_EQ(pq_check(candidate.c_str(),rgb,truth.data(),edit.data()),0);
                    if (grouped) {
                        auto full=out/"full.mkv";
                        ASSERT_NO_FATAL_FAILURE(full_encode(candidate,full,arm.grid));
                        Files actual,control;
                        ASSERT_NO_FATAL_FAILURE(packets(candidate.string(),n,actual));
                        ASSERT_NO_FATAL_FAILURE(packets(full.string(),n,control));
                        ASSERT_EQ(actual,control);
                        ASSERT_NO_FATAL_FAILURE(verify_info(candidate.string(),width,height,clip.rate,n,rgb));
                    }
                    ASSERT_TRUE(tk::noErrors(d));
                    ASSERT_FALSE(::testing::Test::HasFailure()) << "refusing failed metadata or work checks";
                    std::filesystem::create_hard_link(candidate,out/"worker-edit.mkv");
                    ASSERT_TRUE(std::filesystem::remove(candidate));
                }
                continue;
            }
#endif
            if (std::getenv("PQ_ATLAS") && !seed) {
                std::ofstream oracle(root/"fresh.sha256");
                for (auto& h : hashes) oracle << h << '\n';
                oracle.close();
                ASSERT_TRUE(oracle);
                continue; // Verify after the external slice join.
            }
            const std::string name=seed?"worker-seed":"worker-edit";
            ASSERT_NO_FATAL_FAILURE(verify_flight((root/(name+".mkv")).string(),hashes,clip.rate,rgb));
            std::cout << "verified " << name << " positions=" << n << std::endl;
        }
    }
};
#endif

struct Film : FilmIO {
    using FilmIO::FilmIO;
    std::vector<U> decodePatches, supportPatches;
    pq::SupportBook support{width,height,n,4u<<20};

    void local(const pq::DisplayList& selected,const std::vector<U>& dirty,
               std::array<float,4> bg,Raw& data,Work& work) {
        const auto built=pq::fresh(builder,selected);
        work.built+=built.stats.segments;
        auto patch=pq::compact(built,dirty);
        Held held;
        ASSERT_NO_FATAL_FAILURE(read_picture(d,patch,held,bg,rgb));
        ASSERT_EQ(held->bytes().size(),(rgb?1024:384)*dirty.size());
        if (kernels) (rgb?patch_rgba:patch_rows)(width,height,data,dirty,held->bytes());
        ++work.local;
        work.readback+=held->bytes().size();
    }

    void draw(Package& before,Package& src,Arm arm,U i,const ir::Hash& key,const ir::Hash& target,
              const std::string& old,Raw& data,Work& work,pq::Charges& charges) {
        if (arm==Arm::Book || arm==Arm::Decode) {
            // decode() has checked this entire part against the exact seed.
            // Traces walk graph calls only; no image is published on a trace.
            if (kernels) {
                data.resize(frameBytes);
                std::memcpy(data.data(),old.data()+(i%cut)*frameBytes,frameBytes);
            }
            if (key==target) { ++work.same; return; }
        }
        if (arm==Arm::Book && support.has(i,key,charges)) {
            auto a=before.scene->snapshot(first+i,1,before.diag).value();
            auto b=src.scene->snapshot(first+i,1,src.diag).value();
            work.originalBytes+=a.size();
            const auto& next=*flatbuffers::GetRoot<schema::FrameSnapshot>(b.data());
            auto p=support.patch(i,*flatbuffers::GetRoot<schema::FrameSnapshot>(a.data()),next,
                                 src.resource(),&key,target,d.facts().limits.maxTextureExtent,charges);
            if (p) {
                if (p->dirty.empty()) { ++work.same; return; }
                const auto rgb=render::tier1::Tier1Pass::background_linear(*next.view());
                ASSERT_NO_FATAL_FAILURE(local(p->selected,p->dirty,{rgb[0],rgb[1],rgb[2],0},data,work));
                if (first==612) {
                    // Frozen before this file comparison by the independent CPU replay.
                    ASSERT_LT(i,std::size(expected));
                    EXPECT_EQ(p->dirty.size(),expected[i]);
                }
                supportPatches.push_back(i);
                return;
            }
        }
        // Ordinary decode path expands both full lists. The support path
        // reaches the stock expansion only on a refusal or a missing entry.
        const Input next(src,first+i);
        if (arm==Arm::Book) ++work.missed;
        if (arm==Arm::Decode) {
            const Input previous(before,first+i);
            work.originalBytes+=previous.bytes.size();
            pq::Change change;
            std::optional<pq::Plan> p;
            if (previous.bg==next.bg)
                p=pq::decide(previous.frame,{},next.frame,d.facts().limits.maxTextureExtent,false,&change);
            work.probes+=change.probes;
            if (p) {
                if (p->dirty.empty()) { ++work.same; return; }
                ASSERT_EQ(p->route,pq::Route::Local);
                ASSERT_NO_FATAL_FAILURE(local(p->selected,p->dirty,next.bg,data,work));
                decodePatches.push_back(i);
                return;
            }
        }
        ASSERT_NO_FATAL_FAILURE(dense(next,data));
        if (arm==Arm::Seed) support.add(i,next.snapshot(),key,next.frame.list,charges);
        ++work.fresh;
        work.readback+=frameBytes;
    }

    void deliver(Package& before,Package& src,const Keys& a,const Keys& keys,Arm arm,
                 const std::string& name) {
        SCOPED_TRACE(name);
        Work work;
        pq::Charges charges;
        Files files=original;
        const bool seed=arm==Arm::Seed;
        if (seed) files.resize(n/cut);
        Raw data;
        U last=n;
        auto writePart=[&](U j) {
            return seed || !std::equal(a.begin()+edges[j],a.begin()+edges[j+1],keys.begin()+edges[j]);
        };
        std::unique_ptr<media::ChildProcess> pipe;
        U spanEnd=0;
        for (U j=0;j<n/cut;++j) {
            if (!writePart(j)) continue;
            ++work.parts;
            if (j>=spanEnd) {
                ++work.starts;
                spanEnd=j+1;
                while (spanEnd<n/cut && writePart(spanEnd)) ++spanEnd;
                const auto folder=name+"-"+std::to_string(j);
                for (U k=j;k<spanEnd;++k) files[k]=folder+"/"+std::to_string(k-j)+".mkv";
                if (kernels) {
                    ASSERT_FALSE(pipe);
                    ASSERT_TRUE(std::filesystem::create_directory(root/folder));
                    std::string error;
                    const auto pattern=spanEnd==j+1 ? root/folder/"0.mkv" : segment_path(root/folder);
                    pipe=encoder(pattern.string(),width,height,error,clip.rate,cut,spanEnd-j,rgb);
                    ASSERT_TRUE(pipe) << error;
                }
            }
            std::string old;
            if (kernels && (arm==Arm::Decode || arm==Arm::Book)) ASSERT_NO_FATAL_FAILURE(decode(j,old,work));
            for (U i=edges[j];i<edges[j+1];++i) {
                SCOPED_TRACE(first+i);
                if (last+1==i && keys[i]==keys[last]) {
                    ++work.holds;
                    if (seed) support.hold(i,a[i],charges);
                } else {
                    ASSERT_NO_FATAL_FAILURE(draw(before,src,arm,i,a[i],keys[i],old,data,work,charges));
                }
                last=i;
                ++work.written;
                if (!kernels) continue;
                ASSERT_EQ(data.size(),frameBytes);
                if (seed) {
                    staged.push_back(ir::blake3(data));
                }
                // Keep a vector only for a contiguous, equal-key successor.
                if (i+1<n && keys[i]==keys[i+1]) {
                    ASSERT_TRUE(pipe->write(data)) << pipe->diagnostics();
                } else {
                    ASSERT_TRUE(pipe->write(std::move(data))) << pipe->diagnostics();
                }
            }
            if (kernels && j+1==spanEnd) {
                ASSERT_TRUE(pipe->close()) << pipe->diagnostics();
                pipe.reset();
            }
        }
        if (seed) original=files;
        if (kernels) ASSERT_NO_FATAL_FAILURE(assemble(root,files,name,edges));
        // The changed parts in Flight are contiguous, as are all originals.
        ASSERT_EQ(work.starts,1u) << "one writer per contiguous span";
        ASSERT_EQ(work.written,work.parts*cut);
        ASSERT_EQ(work.written,work.holds+work.fresh+work.local+work.same);
        ASSERT_EQ(work.parts,seed || first==612 ? n/cut : n==360 ? 15u : 2u);
        if (first==612 && arm==Arm::Book) {
            ASSERT_EQ(work.local,18u);
            ASSERT_EQ(work.missed,0u);
            ASSERT_EQ(work.readback,(rgb?1024:384)*10016u);
        }
        if (arm==Arm::Decode && clip.name=="illustration") EXPECT_GT(work.local,0u);
        if (arm==Arm::Book) {
            work.probes=charges.probes;
        }
        if (seed && clip.name=="illustration") ASSERT_EQ(charges.stores,n) << "the old package must supply a validated support record per position";
        if (arm==Arm::Book && clip.name=="illustration") {
            ASSERT_EQ(charges.attempted,n==360?89u:11u);
            ASSERT_EQ(work.local,charges.attempted);
            EXPECT_EQ(charges.hashes,charges.attempted*2);
            ASSERT_GT(charges.overlaps,0u);
            ASSERT_GT(charges.changed,0u);
            ASSERT_LT(charges.overlaps+charges.changed,charges.comparisons);
        }
        std::cout << clip.name << (rgb?" rgba ":" nv12 ") << name << " starts=" << work.starts << " parts=" << work.parts << " pipe=" << work.written*frameBytes
                  << " held=" << work.holds << " dense=" << work.fresh << " local=" << work.local
                  << " same=" << work.same << " readback=" << work.readback << " probes=" << work.probes
                  << " localSegments=" << work.built << " oldSnapshots=" << work.originalBytes << " miss=" << work.missed
                  << " disk=" << work.disk << " decoded=" << work.decoded;
        if (seed) std::cout << " stored=" << charges.stores << " bytes=" << support.used()
                            << " reserved=" << support.bytes() << " boxes=" << charges.seed_boxes
                            << " points=" << charges.seed_points << " hashes=" << charges.hashes;
        if (arm==Arm::Book) std::cout << " changed=" << charges.changed << " overlap=" << charges.overlaps
                            << " compared=" << charges.comparisons << " reads=" << charges.reads
                            << " hashes=" << charges.hashes << " gathered=" << charges.gathered;
        if (kernels) std::cout << " file=" << std::filesystem::file_size(root/(name+".mkv"));
        std::cout << std::endl;
    }

    void run(Package& before,Package& after) {
        const auto budget=d.frameBudget().used();
        auto checked=[&](Package& src,const std::string& expected) {
            auto all=src.keys(0,clip.duration);
            std::string hex;
            for (auto& key : all) hex+=key.hex();
            auto digest=curve::sha256({reinterpret_cast<const uint8_t*>(hex.data()),hex.size()});
            pq::require(curve::to_hex(digest)==expected,"not the C11 ordered key stream");
            return Keys(all.begin()+first,all.begin()+first+n);
        };
        const auto a=checked(before,clip.original);
        const auto b=checked(after,clip.edit);
        for (U i=0;i<n;++i) {
            const U pos=first+i;
            ASSERT_EQ(a[i]!=b[i],pos>=clip.change && pos<clip.end) << pos;
        }
        // Shared cold delivery: charge capture only to the arms using it.
        // No strips or held frames survive any delivery.
        const Files names{"seed","dense","book","decode"};
        for (Arm arm : {Arm::Seed,Arm::Dense,Arm::Book,Arm::Decode}) {
            const bool seed=arm==Arm::Seed;
            ASSERT_NO_FATAL_FAILURE(deliver(before,seed?before:after,a,seed?a:b,arm,names[U(arm)]));
            d.wait(d.mark());
            ASSERT_EQ(d.frameBudget().used(),budget);
        }
        if (!kernels) return;
        for (bool edit : {false,true}) {
            Files hashes;
            Keys fresh;
            for (U i=0;i<n;++i) {
                Raw data;
                ASSERT_NO_FATAL_FAILURE(dense(Input(edit?after:before,first+i),data));
                hashes.push_back(curve::to_hex(curve::sha256(data)));
                fresh.push_back(ir::blake3(data));
            }
            if (edit) {
                ASSERT_NE(staged,fresh) << "no visible edit in the clip";
                if (clip.name=="illustration" || !supportPatches.empty())
                    ASSERT_TRUE(changed_locally(staged,fresh,supportPatches));
                if (clip.name=="illustration" || !decodePatches.empty())
                    ASSERT_TRUE(changed_locally(staged,fresh,decodePatches));
            } else {
                ASSERT_EQ(staged,fresh);
            }
            for (auto& name : names) {
                if (edit==(name=="seed")) continue;
                SCOPED_TRACE(name);
                ASSERT_NO_FATAL_FAILURE(verify_flight((root/(name+".mkv")).string(),hashes,clip.rate,rgb));
                std::cout << "verified " << name << " positions=" << n << std::endl;
            }
        }
    }
};

TEST(JoinedFile, Flight) {
    if (std::getenv("PQ_HOLDS")) {
        ASSERT_TRUE(std::getenv("PQ_LAG")) << "PQ_HOLDS requires PQ_LAG";
    }
    if (std::getenv("PQ_LAG")) {
        ASSERT_TRUE(std::getenv("PQ_WORKER") && std::getenv("PQ_BOUND"));
        ASSERT_FALSE(std::getenv("PQ_BANK") || std::getenv("PQ_ATLAS") || std::getenv("PQ_WORKER_CUT"));
    }
    if (std::getenv("PQ_BANK")) ASSERT_TRUE(std::getenv("PQ_WORKER") && std::getenv("PQ_BOUND"));
#ifndef PLD_PRIVATE_WORKER
    ASSERT_FALSE(std::getenv("PQ_WORKER")) << "PQ_WORKER requires -DPLD_PRIVATE_WORKER=ON";
#endif
    // Segment muxer treats the entire path as a printf pattern. Do not
    // permit a literal directory to resolve outside the fresh root.
    EXPECT_THROW(segment_path("path%%/seed-0"),std::invalid_argument);
    EXPECT_THROW(segment_path("path%06d/seed-0"),std::invalid_argument);
    const auto name=tk::executor();
    ASSERT_TRUE(name=="trace-apple" || name=="trace-vulkan" || name=="lavapipe");
    PLD_GPU_OPEN(d,tk::options());
    ASSERT_EQ(tk::runsKernels(*d),name=="lavapipe");
    if (tk::runsKernels(*d)) ASSERT_TRUE(d->validationState().api);
    ASSERT_TRUE(std::getenv("PQ_MVT_DIR"));
    const std::filesystem::path dir=std::getenv("PQ_MVT_DIR");
    const auto clip=selection();
#ifdef PLD_PRIVATE_WORKER
    if (std::getenv("PQ_WORKER")) {
        const bool lag=std::getenv("PQ_LAG");
        const bool motion=lag && clip.name=="physics";
        const bool holds=std::getenv("PQ_HOLDS")!=nullptr;
        const bool fast=holds && clip.name=="illustration";
        if (holds) {
            ASSERT_TRUE(lag && std::getenv("PQ_SCREEN") && (clip.name=="recap" || fast));
        }
        U start=clip.start, positions=18;
        if (motion) { start=144; positions=60; }
        else if (fast) { start=306; positions=22; }
        else if (holds) { start=48; positions=48; }
        else if (lag) start=12;
        WorkerFilm test(*d,clip,start,positions,std::getenv("PQ_WORKER_CUT")?12u:cut,fast);
        if (lag) {
#ifdef PLD_PRIVATE_BOUND
            ASSERT_TRUE(motion || fast || clip.name=="recap");
            ASSERT_FALSE(ir::self_check());
            if (motion || holds) {
                ASSERT_NO_FATAL_FAILURE(test.cold<direct_rows::ColourOnly>(dir));
            } else {
                ASSERT_NO_FATAL_FAILURE(test.cold<direct_rows::Consumer>(dir));
            }
#else
            FAIL() << "enable PLD_PRIVATE_BOUND";
#endif
        } else ASSERT_NO_FATAL_FAILURE(test.run(dir));
        if (lag) {
            ASSERT_TRUE(test.original.empty() && test.seedKeys.empty()) << "second export or previous seed";
            ASSERT_TRUE(test.staged.empty()) << "retained whole clip";
            d->wait(d->mark());
        }
        ASSERT_TRUE(tk::noErrors(*d));
        if (lag && test.kernels) {
            ASSERT_FALSE(::testing::Test::HasFailure());
            std::filesystem::create_hard_link(test.root/"pending.mkv",test.root/"cold.mkv");
            ASSERT_TRUE(std::filesystem::remove(test.root/"pending.mkv"));
        }
        return;
    }
#endif
    ASSERT_FALSE(std::getenv("PQ_BOUND")) << "direct delivery requires PQ_WORKER";
    ASSERT_FALSE(std::getenv("PQ_WORKER_CUT")) << "a 12-frame cut requires PQ_WORKER";
    Package a(dir/(clip.name+".pldn"),clip),b(dir/(clip.name+"-edit.pldn"),clip);
    const bool whole=std::getenv("PQ_FULL_FLIGHT")!=nullptr;
    Film test(*d,clip,whole?0:clip.start,whole?360:18);
    if (std::getenv("PQ_SCREEN")) {
        ASSERT_EQ(a.scene->grid().num(),30) << "screen must not silently run Flight";
        ASSERT_EQ(test.n,18u);
        std::string_view request=std::getenv("PQ_SCREEN");
        ASSERT_EQ(test.first,request=="recap"?666u:request=="physics-order"?612u:168u);
    }
    ASSERT_NO_FATAL_FAILURE(test.run(a,b));
    EXPECT_TRUE(tk::noErrors(*d));
}
}
}
