// Development package pair, colour only, fixed 1-step, FFV1, no daemon.
#include "picture.h"
#include "chunks.h"
#include "history.h"
#include "previous.h"
#include "palladion/curve/shape_key.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier1/tier1.h"

namespace palladion::sparse {
namespace {
constexpr U width=1920, height=1080, rate=60, cut=6;
constexpr B frameBytes=B(width)*height*3/2;
using Raw=std::vector<uint8_t>;
using Keys=std::vector<ir::Hash>;
using Files=std::vector<std::string>;

// Same evaluator and list expansion as the package comparison at 40eb83a29.
struct Package {
    ir::Diagnostics diag;
    Raw bytes;
    std::optional<ir::Container> file;
    std::optional<eval::SceneEvaluator> scene;

    explicit Package(const std::filesystem::path& path) {
        std::string err;
        bytes=ir::read_file(path.string(),err).value();
        file.emplace(ir::parse_container(bytes,ir::Verify::Full,diag).value());
        scene.emplace(eval::SceneEvaluator::create(*file,diag).value());
        pq::require(scene->duration()==360 && scene->grid().num()==rate && scene->grid().den()==1,"film");
    }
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
    Input(Package& src,U pos) {
        auto bytes=src.scene->snapshot(pos,1,src.diag).value();
        const auto& s=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
        auto t=s.tier1();
        pq::require(!t || ((!t->draws() || !t->draws()->size()) && (!t->cards() || !t->cards()->size())),"3D");
        const auto rgb=render::tier1::Tier1Pass::background_linear(*s.view());
        std::copy(rgb.begin(),rgb.end(),bg.begin());
        render::tier0::overlay_lists(s,width,height,[&](const schema::Hash256& hash) {
            ir::Hash h;
            for (U i=0;i<32;++i) h.bytes[i]=hash.bytes()->Get(i);
            return src.scene->resource(h).value();
        },render::tier0::kFlattenTolerance,lists);
        pq::require(lists.steps.size()==1,"shutter");
        frame.list=std::move(lists.steps.front());
        frame.camera=pq::Affine::scale(s.view()->frame_size()->x());
    }
};

void verify_flight(const std::string& path,const Files& hashes) {
    ASSERT_NO_FATAL_FAILURE(verify_info(path,width,height,rate,U(hashes.size())));
    auto result=media::run(media::pinnedTool("ffmpeg"),{
        "-nostdin","-v","error","-xerror","-filter_threads","1","-threads","1","-i",path,
        "-map","0:v:0","-fps_mode","passthrough","-threads","1","-pix_fmt","nv12",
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
    U parts{}, starts{}, written{}, holds{}, fresh{}, same{}, local{}, fromBook{}, missed{};
    B decoded{}, readback{}, probes{}, disk{}, built{}, attempted{};
};

struct Film {
    Device& d;
    const U first,n;
    const std::filesystem::path root=tk::artifacts();
    const bool kernels=tk::runsKernels(d);
    pq::ThreadPool pool{1};
    pq::StripBuilder builder{pool};
    std::vector<U> edges;
    Files original;
    Keys staged;
    std::vector<U> decodePatches;
    History history;
    bool full=false;
    Film(Device& dev,U start,U count) : d(dev),first(start),n(count),
        history(width,height,n,count==360 ? 256ull<<20 : 16ull<<20) {
        pq::require(n%cut==0 && (!kernels || !root.empty()),"cut");
        for (U i=0;i<=n;i+=cut) edges.push_back(i);
    }

    void dense(const Input& input,Raw& data) {
        Held held;
        ASSERT_NO_FATAL_FAILURE(read_picture(d,pq::fresh(builder,input.frame.list),held,input.bg));
        ASSERT_EQ(held->bytes().size(),frameBytes);
        if (kernels) {
            data.resize(frameBytes);
            std::memcpy(data.data(),held->bytes().data(),frameBytes);
        }
    }

    void decode(U j,std::string& old,Work& work) {
        // Tied to these six-frame cuts, not a generic streaming decoder.
        auto path=(root/original[j]).string();
        auto result=media::run(media::pinnedTool("ffmpeg"),{
            "-nostdin","-v","error","-xerror","-filter_threads","1","-threads","1","-i",path,
            "-map","0:v:0","-fps_mode","passthrough","-frames:v",std::to_string(cut+1),
            "-threads","1","-pix_fmt","nv12","-f","rawvideo","pipe:1"});
        ASSERT_EQ(result.status,0) << result.err;
        old=std::move(result.out);
        ASSERT_TRUE(matches(old,frameBytes,std::span(staged).subspan(edges[j],cut)));
        work.decoded+=old.size();
        work.disk+=std::filesystem::file_size(path);
    }

    void draw(Package& before,Package& src,Arm arm,U i,bool equal,const std::string& old,
              Raw& data,Work& work) {
        const bool book=arm==Arm::Book && (!kernels || i<history.size());
        if (arm==Arm::Book && !book) ++work.missed;
        if (!book && arm!=Arm::Decode) {
            ASSERT_NO_FATAL_FAILURE(dense(Input(src,first+i),data));
            ++work.fresh;
            work.readback+=frameBytes;
            return;
        }
        if (kernels) {
            if (book) {
                data=history.get(i);
                ASSERT_EQ(ir::blake3(data),staged.at(i));
                ++work.fromBook;
            } else {
                data.resize(frameBytes);
                std::memcpy(data.data(),old.data()+(i%cut)*frameBytes,frameBytes);
            }
        }
        if (equal) { ++work.same; return; }
        const Input previous(before,first+i), next(src,first+i);
        pq::Change change;
        std::optional<pq::Plan> p;
        if (previous.bg==next.bg)
            p=pq::decide(previous.frame,{},next.frame,d.facts().limits.maxTextureExtent,false,&change);
        work.probes+=change.probes;
        if (!p) {
            ASSERT_NO_FATAL_FAILURE(dense(next,data));
            ++work.fresh;
            work.readback+=frameBytes;
            return;
        }
        if (p->dirty.empty()) { ++work.same; return; }
        ASSERT_EQ(p->route,pq::Route::Local);
        const auto built=pq::fresh(builder,p->selected);
        work.built+=built.stats.segments;
        auto patch=pq::compact(built,p->dirty);
        Held held;
        ASSERT_NO_FATAL_FAILURE(read_picture(d,patch,held,next.bg));
        ASSERT_EQ(held->bytes().size(),384*p->dirty.size());
        if (kernels) patch_rows(width,height,data,p->dirty,held->bytes());
        if (arm==Arm::Decode) decodePatches.push_back(i);
        ++work.local;
        work.readback+=held->bytes().size();
    }

    void deliver(Package& before,Package& src,const Keys& a,const Keys& keys,Arm arm,
                 const std::string& name) {
        SCOPED_TRACE(name);
        Work work;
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
                    const auto pattern=root/folder/(spanEnd==j+1?"0.mkv":"%d.mkv");
                    pipe=encoder(pattern.string(),width,height,error,rate,cut,spanEnd-j);
                    ASSERT_TRUE(pipe) << error;
                }
            }
            std::string old;
            if (kernels && arm==Arm::Decode) ASSERT_NO_FATAL_FAILURE(decode(j,old,work));
            for (U i=edges[j];i<edges[j+1];++i) {
                SCOPED_TRACE(first+i);
                if (last+1==i && keys[i]==keys[last]) {
                    ++work.holds;
                } else {
                    ASSERT_NO_FATAL_FAILURE(draw(before,src,arm,i,a[i]==keys[i],old,data,work));
                }
                last=i;
                ++work.written;
                if (!kernels) continue;
                ASSERT_EQ(data.size(),frameBytes);
                if (seed) {
                    staged.push_back(ir::blake3(data));
                    if (!full) {
                        ++work.attempted;
                        full=!history.append(data);
                    }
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
        ASSERT_EQ(work.parts,seed ? n/cut : n==360 ? 15u : 2u);
        if (arm==Arm::Decode) EXPECT_GT(work.local,0u);
        std::cout << "Flight " << name << " starts=" << work.starts << " parts=" << work.parts << " pipe=" << work.written*frameBytes
                  << " held=" << work.holds << " dense=" << work.fresh << " local=" << work.local
                  << " same=" << work.same << " readback=" << work.readback << " probes=" << work.probes
                  << " localSegments=" << work.built << " book=" << work.fromBook << " miss=" << work.missed
                  << " disk=" << work.disk << " decoded=" << work.decoded;
        if (seed) std::cout << " kept=" << history.size() << " bytes=" << history.bytes()
                            << " attempted=" << work.attempted;
        if (kernels) std::cout << " file=" << std::filesystem::file_size(root/(name+".mkv"));
        std::cout << std::endl;
    }

    void run(Package& before,Package& after) {
        const auto budget=d.frameBudget().used();
        const auto a=before.keys(first,n), b=after.keys(first,n);
        for (U i=0;i<n;++i) {
            const U pos=first+i;
            ASSERT_EQ(a[i]!=b[i],pos>=181 && pos<270) << pos;
            if (pos==181) ASSERT_EQ(b[i].hex(),"736772e0fe58dacfb995699baef7d9571a5a7eb7a86468bc8fd31da9d2cac5fd");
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
                ASSERT_TRUE(changed_locally(staged,fresh,decodePatches)) << "vacuous Flight edit";
            } else {
                ASSERT_EQ(staged,fresh);
            }
            for (auto& name : names) {
                if (edit==(name=="seed")) continue;
                SCOPED_TRACE(name);
                ASSERT_NO_FATAL_FAILURE(verify_flight((root/(name+".mkv")).string(),hashes));
                std::cout << "verified " << name << " positions=" << n << std::endl;
            }
        }
    }
};

TEST(JoinedFile, Flight) {
    const auto name=tk::executor();
    ASSERT_TRUE(name=="trace-apple" || name=="trace-vulkan" || name=="lavapipe");
    PLD_GPU_OPEN(d,tk::options());
    ASSERT_EQ(tk::runsKernels(*d),name=="lavapipe");
    if (tk::runsKernels(*d)) ASSERT_TRUE(d->validationState().api);
    ASSERT_TRUE(std::getenv("PQ_MVT_DIR"));
    const std::filesystem::path dir=std::getenv("PQ_MVT_DIR");
    Package a(dir/"illustration.pldn"),b(dir/"illustration-edit.pldn");
    const bool whole=std::getenv("PQ_FULL_FLIGHT")!=nullptr;
    Film test(*d,whole?0:174,whole?360:18);
    ASSERT_NO_FATAL_FAILURE(test.run(a,b));
    EXPECT_TRUE(tk::noErrors(*d));
}
}
}
