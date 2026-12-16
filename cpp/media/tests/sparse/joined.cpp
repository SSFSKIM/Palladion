#include "picture.h"
#include "chunks.h"
#include "previous.h"
#include "palladion/perf/pdl.h"

namespace palladion::sparse {
namespace {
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
