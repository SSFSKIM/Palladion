// Same-package, same-frame transfer: real ordered post-expansion draws,
// not adjacent pictures or a fabricated owner mask.
#include <gtest/gtest.h>

#include "motion_fold.h"
#include "motion_gate.h"
#include "motion_project.h"
#include "palladion/eval/time.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/frame_program.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>

namespace palladion::pq::motion {
void verify_band(const Frame&,render::tier0::ThreadPool&,const shutter::Background&,int);
void verify_gate(Gate&,const Frame&,render::tier0::ThreadPool&,const shutter::Background&,int);
namespace {
using namespace render::tier0;
using shutter::check;
using RGB=no_view_fold::RGB;
static_assert(width==1920 && height==1080 && steps==8);

// composite.cpp::upload (not a direct use of the encoded scene colour).
RGB uploaded(const scene::Vec3& encoded) {
  RGB bg{};
  for (size_t i=0;i<3;++i) {
    const double v=encoded[i], a=std::abs(v);
    const double linear=a<=.04045 ? a/12.92 : std::pow((a+.055)/1.055,2.4);
    bg[i]=float(_Float16(float(std::copysign(std::min(linear,65504.0),v))));
  }
  return bg;
}
constexpr scene::Vec3 sky{36.f/255,73.f/255,117.f/255};

TEST(Authored, BackdropAndRuns) {
  const auto bg=uploaded(sky);
  shutter::Samples raw{};
  EXPECT_EQ(shutter::reference(raw,0,bg).rgba,0xff754924u);
  raw[1][6]=raw[2][6]=0x3c00; // only the point state changes
  raw[5]=raw[6]={0x3400,0,0x3800,0x3800,0,0,0,0};
  const auto ref=shutter::reference(raw,0,bg);
  EXPECT_EQ(ref.splits,0xaau);
  shutter::Run state;
  for (unsigned k=0;k<8;++k) state.add(k,raw[k],bg);
  const auto got=state.finish(0,bg);
  EXPECT_EQ(got.linear,ref.linear);
  EXPECT_EQ(got.rgba,ref.rgba);
  EXPECT_EQ(got.splits,ref.splits);
}

struct InputCost {
  size_t fetches=0, resource_bytes=0, snapshot_bytes=0, draws=0, strokes=0;
  size_t points=0, stroke_points=0, expanded_bytes=0, worker_bytes=0, memo_bytes=0;
  size_t evaluated=0, made=0, kept=0;
  friend std::ostream& operator<<(std::ostream& out,const InputCost& c) {
    return out<<" eval_steps="<<c.evaluated<<" made="<<c.made<<" kept="<<c.kept
       <<" worker_B="<<c.worker_bytes<<" memo_B="<<c.memo_bytes<<" snapshot_B="<<c.snapshot_bytes
       <<" resource_fetches="<<c.fetches<<" resource_B="<<c.resource_bytes
       <<" draws="<<c.draws<<" strokes="<<c.strokes<<" stroke_points="<<c.stroke_points
       <<" expanded_points="<<c.points<<" expanded_B="<<c.expanded_bytes;
  }
};

class Illustration {
  std::shared_ptr<const scene::OpenedScene> opened;
  std::unique_ptr<scene::Worker> worker;
  std::unique_ptr<OverlayLists> lists;
  Frame frame;
  RGB bg{};
  bool held=false;
 public:
  InputCost cost;
  bool admitted=false;
  size_t projected_resources=0;

  explicit Illustration(const char* path) {
    ir::Diagnostics diag;
    opened=scene::OpenedScene::open_file(path,diag);
    for (const auto& item:diag.items()) std::cerr<<item.message<<'\n';
    check(opened && !opened->package_hash().is_zero(),"expected verified original scene package");
    const auto hash=opened->package_hash().hex();
    if (const auto* expected=std::getenv("PLD_MOTION_HASH"))
      check(hash==expected,"PLD_MOTION_HASH disagrees with package");
    const auto& clock=opened->evaluator().grid();
    check(opened->duration()==360 && clock.num()==60*clock.den(),"not the 60Hz illustration");
    std::cout<<"illustration package="<<hash<<" resident_B="<<opened->counts().resident_scene_bytes<<'\n';
    worker=std::make_unique<scene::Worker>(opened);
  }

  bool collapsed() const { return held; }
  const RGB& background() const { return bg; }

  PathResource resources() {
    return [this](const schema::Hash256& h) {
      ir::Hash key;
      std::memcpy(key.bytes.data(),h.bytes()->data(),key.bytes.size());
      const auto data=opened->evaluator().resource(key).value();
      projected_resources+=data.size_bytes();
      return data;
    };
  }

  const Frame& expand(int position,Projector* direct,Gate* gate=nullptr) {
    // End all old borrows. Identity may not depend on the old lists.
    frame={};
    lists.reset();
    cost={};
    const auto& eval=opened->evaluator();
    const auto times=eval.step_times(position,steps);
    check(times.size()==steps,"wrong shutter");
    for (int64_t k=0;k<8;++k)
      check(times[k]==(8*position+k)*(palladion::eval::kFlicksPerSecond/480),"not a within-frame pose");
    ir::Diagnostics diag;
    const auto before=worker->counts();
    const auto d=worker->describe(position,steps,diag);
    for (const auto& item:diag.items()) std::cerr<<item.message<<'\n';
    check(d && d->view && d->view->steps.size()==1 && d->view->background==sky &&
          d->scene3 && d->scene3->draws.empty() && d->scene3->cards.empty() &&
          d->scene3->lights.empty() && d->scene3->environment==scene::Vec3{},"not plain illustration");
    bg=uploaded(d->view->background);
    held=d->overlay.size()==1;
    check(held || d->overlay.size()==steps,"unexpected authored step count");
    const auto after=worker->counts();
    cost.worker_bytes=worker->state_bytes();
    cost.memo_bytes=after.geometry.bytes+after.narrow.bytes+after.cut.bytes+after.lattice.bytes;
    cost.evaluated=after.steps_run-before.steps_run;
    cost.made=after.records_made-before.records_made;
    cost.kept=after.records_kept-before.records_kept;
    // Direct builds first, even on a collapsed step (revoke the donor).
    // The complete snapshot and expanded lists below are evidence only
    // on admission, ordinary production on refusal.
    projected_resources=0;
    admitted=direct && direct->build(*d);
    lists=std::make_unique<OverlayLists>();
    const auto bytes=scene::to_snapshot(*d);
    cost.snapshot_bytes=bytes.size();
    if (gate) {
      // Gate sees neither stock expansion nor any donor. The snapshot
      // and resolver callback expire before rolling can start.
      check(gate->open(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()),resources()),
            "refused authored gate");
    }
    {
      // Oracle only: full fresh evaluation includes labels. No donor or
      // candidate membership is discovered from the reference.
      const auto fresh=eval.snapshot(position,steps,diag);
      check(fresh && *fresh==bytes,"fresh snapshot differs from Worker");
    }
    overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()),width,height,
      [&](const schema::Hash256& h) {
        ir::Hash key;
        std::memcpy(key.bytes.data(),h.bytes()->data(),key.bytes.size());
        const auto data=eval.resource(key).value();
        ++cost.fetches;
        cost.resource_bytes+=data.size_bytes();
        return data;
      },kFlattenTolerance,*lists);
    check(lists->steps.size()==d->overlay.size(),"bridge changed steps");
    cost.expanded_bytes=sizeof(Frame)+sizeof(OverlayLists)+shutter::capacity(lists->steps);
    for (const auto& path:lists->paths) {
      cost.points+=path.points().size();
      cost.expanded_bytes+=sizeof(path)+shutter::capacity(path.points())+shutter::capacity(path.verbs());
    }
    for (size_t k=0;k<lists->steps.size();++k) {
      frame[k]=std::move(lists->steps[k]);
      const auto* step=d->overlay[k].get();
      const auto& draws=frame[k].draws;
      check(step && draws.size()==2217 && step->draws.size()==draws.size(),"unexpected authored ranks");
      cost.draws+=draws.size();
      cost.expanded_bytes+=shutter::capacity(draws);
      for (size_t i=0;i<draws.size();++i) if (step->draws[i]->stroke) {
        ++cost.strokes;
        cost.stroke_points+=draws[i].path->points().size();
      }
    }
    check(cost.strokes && cost.stroke_points,"missing expanded stroke inputs");
    return frame;
  }
};

#include "illustration_patch.inc"

void transfer(Producer::Repair policy,bool direct=false) {
  const auto* path=std::getenv("PLD_MOTION_ILLUSTRATION");
  ASSERT_TRUE(path && *path)<<"supply original C11 illustration scene.pldn";
  Illustration input(path);
  ThreadPool pool(1);
  std::optional<Projector> projection;
  std::optional<Producer> full;
  if (direct) projection.emplace(input.resources(),pool,policy);
  else full.emplace(pool,policy);
  const auto& producer=direct ? projection->producer() : *full;
  Witness reference;
  // The settle, a seek and exact revisit, a broad flight cut, a
  // return and the held closing. Frames select tests, never movers.
  size_t paired=0;
  for (int position:{274,275,295,310,274,200,290,330}) {
    SCOPED_TRACE(position);
    const size_t donor=direct ? projection->signatures+producer.cost().retained : 0;
    const auto& f=input.expand(position,direct ? &*projection : nullptr);
    const bool held=input.collapsed();
    if (held && full) full->reset();
    const bool accepted=direct ? input.admitted : !held && full->build(f);
    const auto& w=producer.cost();
    Exposure e{};
    if (accepted) e=producer.exposure();
    else EXPECT_THROW((void)producer.exposure(),std::logic_error);
    const auto c=reference.compare(f,accepted ? &e : nullptr,pool,input.background(),held);
    // A refusal releases the donor before the dense fallback. Report
    // admission and replay separately, excluding allocator and oracle.
    const auto common=input.cost.worker_bytes+input.cost.memo_bytes+c.receiver_bytes;
    const auto bridge=direct && accepted ? projection->signatures : input.cost.expanded_bytes;
    const auto live=common+bridge+(accepted ? w.retained+w.exposure : 0);
    size_t build=common+w.retained+w.exposure+w.workspace;
    if (direct) {
      const auto& q=*projection;
      // Named buffer sums, not allocator peaks. The visibility lists
      // and subset wire die before the strip workspace is needed.
      const size_t paths=q.stationary_bytes+q.active_bytes;
      const auto selection=common+std::max(donor,q.signatures)
                          +paths+q.visible_bytes+q.peak_subset;
      build=std::max(selection,build+paths+q.signatures);
      std::cout<<"projected frame="<<position<<" admitted="<<accepted
               <<" donor_B="<<donor<<" signatures_B="<<q.signatures
               <<" visible_B="<<q.visible_bytes<<" subset_peak_B="<<q.peak_subset
               <<" subset_wire_B="<<q.wire<<" temp_expanded_B="<<paths
               <<" submitted="<<q.submitted<<" expanded_strokes="<<q.strokes
               <<" subset_fetches="<<q.fetches<<" subset_resource_B="<<input.projected_resources
               <<" movers="<<q.movers<<" aliases="<<q.aliases<<" encoded_B="<<q.encoded
               <<" compared_B="<<q.compared<<" tag_B="<<sizeof(uint32_t)*q.label_writes
               <<" dense_reference_only="<<accepted<<'\n';
    } else build+=bridge;
    std::cout<<"illustration policy="<<(direct ? "projected" :
                                        policy==Producer::Repair::OnDemand ? "union" : "rows")
             <<" frame="<<position<<" collapsed="<<held<<input.cost<<' '<<w<<' '<<c
             <<" named_live_B="<<live<<" named_build_B="<<build
             <<" named_replay_B="<<live+c.scratch_bytes
             <<" named_spatial_B="<<live+(accepted ? c.interior.scratch_bytes : c.scratch_bytes)
             <<" oracle_arrays_B="<<c.oracle_bytes<<std::endl;
    EXPECT_EQ(held,position==330);
    if (held) {
      EXPECT_FALSE(accepted);
      EXPECT_EQ(c.sites,size_t(width)*height);
      continue;
    }
    if (position==200) {
      EXPECT_FALSE(accepted);
      if (direct) {
        EXPECT_EQ(projection->submitted,0u);
      } else {
        EXPECT_TRUE(w.route==Route::Broad || w.route==Route::Mismatch);
      }
      EXPECT_EQ(c.sites,size_t(width)*height*steps);
      continue;
    }
    ASSERT_TRUE(accepted);
    if (direct) {
      // Successful direct replay must never rediscover the movers from
      // all expanded slots. Only a repair can still copy out a sublist.
      EXPECT_EQ(w.discovery_pairs,0u);
      EXPECT_EQ(w.sublist_bytes,w.selected*sizeof(Draw));
      EXPECT_LT(w.slots,input.cost.draws);
      EXPECT_EQ(w.slots,projection->submitted);
      EXPECT_EQ(w.cold,projection->cold);
      EXPECT_EQ(projection->frame_bytes,0u);
      EXPECT_LT(projection->strokes,input.cost.strokes);
    }
    EXPECT_EQ(w.cold,position==290 || paired==0);
    EXPECT_GT(direct ? projection->movers : w.movers,0u);
    EXPECT_LT(w.tracked,f.front().draws.size());
    EXPECT_EQ(c.reclassified,w.flips);
    EXPECT_EQ(c.emitted,w.cold ? size_t(cols)*rows : w.dirty);
    EXPECT_EQ(c.restored,w.restore);
    EXPECT_LT(c.sites,size_t(width)*height*steps);
    ++paired;
  }
  EXPECT_EQ(paired,6u);
}

TEST(Authored, ResidentRows) { transfer(Producer::Repair::ResidentRows); }
TEST(Authored, RankUnion) { transfer(Producer::Repair::OnDemand); }
TEST(Authored, Projected) { transfer(Producer::Repair::OnDemand,true); }

TEST(Authored, Flight) {
  const auto* path=std::getenv("PLD_MOTION_ILLUSTRATION");
  ASSERT_TRUE(path && *path);
  Illustration input(path);
  ThreadPool pool(1);
  for (const int position:{200,274}) {
    SCOPED_TRACE(position);
    const auto& f=input.expand(position,nullptr);
    ASSERT_FALSE(input.collapsed());
    std::cout<<"flight full_bridge frame="<<position<<input.cost<<std::endl;
    verify_band(f,pool,input.background(),position);
  }
}

TEST(Authored, GatedFlight) {
  const auto* path=std::getenv("PLD_MOTION_ILLUSTRATION");
  ASSERT_TRUE(path && *path);
  Illustration input(path);
  ThreadPool pool(1);
  for (const int position:{200,274}) {
    SCOPED_TRACE(position);
    Gate gate;
    const auto& f=input.expand(position,nullptr,&gate);
    ASSERT_FALSE(input.collapsed());
    std::cout<<"gate full_bridge frame="<<position<<input.cost
             <<" candidate_resource_B="<<input.projected_resources<<std::endl;
    verify_gate(gate,f,pool,input.background(),position);
    const auto& c=gate.cost();
    EXPECT_EQ(c.strokes,input.cost.strokes);
    EXPECT_EQ(c.expanded+c.culled,c.strokes);
    EXPECT_LT(c.expanded,input.cost.strokes);
    EXPECT_LT(c.points,input.cost.stroke_points);
  }
}

} // namespace
} // namespace palladion::pq::motion
