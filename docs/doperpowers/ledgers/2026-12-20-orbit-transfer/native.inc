using Patch = orbit_patch::Request;

// Controlled denominator for an independent, in-graph comparator. The
// oracle is deliberately dense and has no compact replay or pack kernels.
orbit_patch::Image image_of(const Result& r) { return {r.rgba8,r.linear,r.entity}; }

#ifdef PLD_ORBIT_GATHER
#include "gather.inc"
#endif

void compact_donor(rhi::Device& dev, frame::FrameRenderer& legacy, const Desc& source,
                   const ResourceFn& resources, Patch q, Overlay& y, bool compare) {
  ASSERT_TRUE(q.valid() && q.width==width && q.height==height);
  Bytes8 bytes;
  ASSERT_NO_FATAL_FAILURE(make_donor(source,bytes));
  Capture owner{dev};
#ifdef PLD_ORBIT_GATHER
  Gather gather(dev);
  gather.prepare(q);
  const bool copyRows=compare;
  constexpr U dispatches=1;
#else
  (void)compare;
  constexpr bool copyRows=true;
  constexpr U dispatches=0;
#endif
  if (copyRows) {
    owner.records=dev.createBuffer({q.donor(),rhi::kBufReadback | rhi::kBufCopyDst,"orbit.Y5.rect"});
    ASSERT_TRUE(owner.records);
  }
  U calls=0;
  frame::FrameInput in{bytes,resources,true,[&](rhi::CommandEncoder& e,const frame::StepCapture& c) {
    if (c.step) return;
    if (c.backdrop || !c.overlay || !c.overlay->overlay || !c.overlay->entity ||
        c.overlay->steps!=steps || c.overlay->width!=width || c.overlay->height!=height)
      throw std::runtime_error("wrong overlay source");
#ifdef PLD_ORBIT_GATHER
    gather.record(e,*c.overlay,q);
#endif
    if (copyRows) orbit_patch::rows(q,[&](orbit_patch::Row row) {
      auto* src=row.ids ? c.overlay->entity : c.overlay->overlay;
      e.copyBufferToBuffer(src,row.source,owner.records,row.destination,row.bytes);
      ++calls;
    });
  }};
  // render() = submit + finish. No legacy.read, no borrowed map across
  // owner destruction, no read or second attempt after a failed submission.
  (void)legacy.render(in);
  ASSERT_EQ(calls,copyRows ? (steps+1)*q.box.h : 0u);
  const U* p=nullptr;
  if (copyRows) {
    p=static_cast<const U*>(dev.mapRead(owner.records));
    ASSERT_TRUE(p);
  }
#ifdef PLD_ORBIT_GATHER
  ASSERT_TRUE(gather.bindings);
  const auto* packed=static_cast<const U*>(dev.mapRead(gather.packed));
  ASSERT_TRUE(packed);
  if (copyRows) ASSERT_EQ(std::memcmp(p,packed,q.donor()),0);
  p=packed;
#endif
  ASSERT_TRUE(p);
  const auto words=A(steps)*4*q.pixels();
  y.records.assign(p,p+words);
  y.ids.assign(p+words,p+words+q.pixels());
  ASSERT_EQ(dev.errorCount(),0u);
  std::cout << "orbit Y5 reads=" << q.donor()*(U(copyRows)+dispatches)
            << " copies=" << calls << " gather_dispatches=" << dispatches << '\n';
}

void evaluate(gpu::Device& d,gpu::trace::TraceDevice* trace,const Desc& edit,
              const ResourceFn& resources,TestStore& cache,ShapeCache& shapes,
              const Overlay& y,Arm arm,std::optional<Patch> request,Result& out,bool windowed=false) {
  ASSERT_TRUE(!windowed || arm==Arm::Strips);
  if (arm!=Arm::Full) {
    ASSERT_TRUE(request && arm==Arm::Strips);
    ASSERT_EQ(request->box,(orbit_patch::Box{patch.x,patch.y,patch.width,patch.height}));
  }
  LocalCapacityTable table;
  Cycle c{.enabled=true,.history=&table,.position=changed_frame,.compare_policy=true,
          .candidate=true,.requested=true,.revision=arm,.lowered=true,.transfer=request,.windowed=windowed};
  ASSERT_NO_FATAL_FAILURE(run_graph(d,trace,edit,resources,cache,shapes,y,out,
                                    Fold::Whole,Arithmetic::Pinned,false,false,c));
  ASSERT_FALSE(::testing::Test::HasFailure());
  if (trace) {
    ASSERT_TRUE(request);
    ASSERT_EQ(out.consumed,request->roots());
    return;
  }
  ASSERT_EQ(out.fitted,255u);
  ASSERT_EQ(out.width,request ? request->box.w : width);
  ASSERT_EQ(out.height,request ? request->box.h : height);
  const A n=A(out.width)*out.height;
  ASSERT_EQ(out.rgba8.size(),4*n);
  ASSERT_EQ(out.entity.size(),n);
  ASSERT_EQ(out.linear.size(),(!request || request->linear) ? 4*n : 0);
  for (A i=3; i<out.rgba8.size(); i+=4) if (out.rgba8[i]!=255) FAIL() << i;
  if (request) {
    ASSERT_GE(out.consumed,request->roots());
    ASSERT_LE(out.consumed,request->roots()*out.attempts);
  }
  std::cout << "orbit completed attempts=" << out.attempts << " peak_frame=" << out.charge
            << " copied_roots=" << (request ? out.consumed : A(out.attempts)*24*n)
            << " delivered=" << (request ? request->roots() : 24*n) << '\n';
}

std::array<Patch,4> windows() {
  using orbit_patch::clip;
  return {clip(width,height,1296,632,176,296).value(),
          clip(width,height,1296,632,176,296,true).value(),
          clip(width,height,1907,1075,64,12,true).value(),
          clip(width,height,-3,39,54,11).value()};
}

// Absence of commands is stronger than a zero centre-sample or zero
// opening ID. It proves that no Y5 channel can be changed in this box.
// Only this local supplier is permitted to discard the screen sections.
Desc clear_supplier(const Desc& source, const ResourceFn& resources, Patch q) {
  narrow::require(q.valid() && q.width==width && q.height==height);
  Bytes8 data=scene::to_snapshot(*source);
  const auto* snap=flatbuffers::GetRoot<schema::FrameSnapshot>(data.data());
  tier0::OverlayLists lists;
  tier0::overlay_lists(*snap,width,height,[&](const schema::Hash256& hash) {
    ir::Hash key;
    std::memcpy(key.bytes.data(),hash.bytes()->data(),key.bytes.size());
    return resources(key);
  },tier0::kFlattenTolerance,lists);
  narrow::require(lists.steps.size()==steps);
  tier0::ThreadPool pool(1);
  tier0::StripBuilder builder(pool);
  tier0::StripBuffer sb;
  const auto b=q.box;
  U tested=0;
  for (const auto& list : lists.steps) {
    builder.build(list,tier0::Config{},sb);
    narrow::require(sb.width==int(width) && sb.height==int(height) && sb.wide_w==64 &&
                    sb.mode==tier0::Mode::Hybrid64 && !sb.stats.gap_violations);
    for (U j=b.y/4; j<=(b.y+b.h-1)/4; ++j)
      for (U i=b.x/64; i<=(b.x+b.w-1)/64; ++i) {
        ++tested;
        if (sb.tiles.at((j*U(sb.tiles_x)+i)*tier0::kTileWords+1)!=0) return {};
      }
  }
  scene::DescriptionBuilder out;
  out.view(*source->view);
  const auto& s=*source->scene3;
  out.environment(s.environment);
  for (const auto& l : s.lights) out.light(l);
  for (const auto& d : s.draws) out.draw3(d);
  for (const auto& c : s.cards) out.card(c.plane,c.domain,c.content->draws,c.entity);
  out.overlay_step({});
  auto result=out.finish();
  narrow::require(!scene::validate_description(*result,steps).has_errors() &&
                  result->scene3->hash==s.hash && result->view->hash==source->view->hash &&
                  result->digest!=source->digest);
  std::cout << "orbit empty Y5 tile-poses=" << tested << " original=" << source->digest.hex()
            << " local=" << result->digest.hex() << " donor_reads=0\n";
  return result;
}

TEST(OrbitTransferLayout, RootsOnBothDeviceClasses) {
  const perf::w3d::Workload w;
  const ResourceFn resources=[&](const ir::Hash& h)->std::span<const std::uint8_t> {
    return w.resources().at(h);
  };
  ir::Diagnostics diagnostics;
  const auto seed=scene::describe_snapshot(w.snapshot(changed_frame),diagnostics);
  Desc edit;
  ASSERT_NO_FATAL_FAILURE(orbit_label::make_edit(seed,edit));
  const auto clear=clear_supplier(edit,resources,windows()[0]);
  ASSERT_TRUE(clear);
  ASSERT_FALSE(clear_supplier(edit,resources,windows()[3])) << "screen panel was dropped";
  // A zero opening ID is insufficient: move the panel only on step 7.
  const auto bytes=scene::to_snapshot(*edit);
  std::unique_ptr<schema::FrameSnapshotT> late(
      flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  const float moved[6]={1,0,0,1,1260,-600};
  late->overlay->steps.at(7)->draws.at(0)->transform=
      std::make_unique<schema::Affine2f>(flatbuffers::span<const float,6>(moved));
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb,late.get()));
  const auto last=scene::describe_snapshot(
      std::span<const std::uint8_t>(fb.GetBufferPointer(),fb.GetSize()),diagnostics);
  ASSERT_TRUE(last);
  ASSERT_FALSE(scene::validate_description(*last,steps).has_errors());
  ASSERT_EQ(last->overlay.front()->hash,edit->overlay.front()->hash);
  ASSERT_NE(last->overlay.back()->hash,edit->overlay.back()->hash);
  ASSERT_FALSE(clear_supplier(last,resources,windows()[0])) << "late panel was dropped";
  for (auto cls : {gpu::DeviceClass::AppleTile,gpu::DeviceClass::VulkanCore}) {
    auto t=gpu::trace::TraceDevice::create(cls);
    {
      TestStore cache(t->device());
      ShapeCache shapes;
      Result clean;
      ASSERT_NO_FATAL_FAILURE(evaluate(t->device(),t.get(),clear,resources,cache,shapes,{},
                                       Arm::Strips,windows()[0],clean));
#ifdef PLD_ORBIT_WINDOW
      ASSERT_NO_FATAL_FAILURE(evaluate(t->device(),t.get(),clear,resources,cache,shapes,{},
                                       Arm::Strips,windows()[0],clean,true));
      ASSERT_NO_FATAL_FAILURE(evaluate(t->device(),t.get(),edit,resources,cache,shapes,{},
                                       Arm::Strips,windows()[1],clean,true));
#endif
      for (auto q : windows()) {
        Result out;
        const auto arm=q.box.x==patch.x ? Arm::Strips : Arm::Full;
        ASSERT_NO_FATAL_FAILURE(evaluate(t->device(),t.get(),edit,resources,cache,shapes,{},arm,q,out));
        ASSERT_TRUE(out.rgba8.empty() && out.entity.empty());
      }
    }
    ASSERT_EQ(t->device().errorCount(),0u);
    ASSERT_EQ(t->lifetimeViolations(),0u);
  }
}

void transfer(bool compare) {
  // INSERT_NATIVE_SETUP
  ASSERT_EQ(workload.options().frames,positions);
  ASSERT_EQ(settings.table.settings->tier0_mode,schema::Tier0Mode::Hybrid64);
  ir::Diagnostics diag;
  const auto seed=scene::describe_snapshot(workload.snapshot(changed_frame),diag);
  Desc edit;
  ASSERT_NO_FATAL_FAILURE(orbit_label::make_edit(seed,edit));
  ASSERT_FALSE(::testing::Test::HasFailure());
  frame::FrameRenderer legacy(*dev,settings,{.slots=1,.worker_threads=1});
  auto small=[&](Patch q,Arm arm,Result& got) {
    Overlay y;
    ASSERT_NO_FATAL_FAILURE(compact_donor(*dev,legacy,edit,resources,q,y,compare));
    ASSERT_NO_FATAL_FAILURE(evaluate(*d,nullptr,edit,resources,cache,shapes,y,arm,q,got));
#ifdef PLD_ORBIT_WINDOW
    // Same donor, same primitives, same opening. A wrong local ticket,
    // missing MSAA origin or card-space change must not hide behind RGBA8.
    if (compare && arm==Arm::Strips) {
      Result local;
      ASSERT_NO_FATAL_FAILURE(evaluate(*d,nullptr,edit,resources,cache,shapes,y,arm,q,local,true));
      ASSERT_EQ(got.rgba8,local.rgba8);
      ASSERT_EQ(got.linear,local.linear);
      ASSERT_EQ(got.entity,local.entity);
      ASSERT_EQ(got.accepted,local.accepted);
    }
#endif
    const auto ids=std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t*>(got.entity.data()),got.entity.size()*sizeof(U));
    std::cout << "orbit request " << q.box.x << "," << q.box.y << " "
              << q.box.w << "x" << q.box.h << " linear=" << q.linear
              << " rgba=" << ir::blake3(got.rgba8).hex() << " opening=" << ir::blake3(ids).hex() << '\n';
  };
  const auto trials=windows();
  Result lean;
  ASSERT_NO_FATAL_FAILURE(small(trials.front(),Arm::Strips,lean));
  if (compare) {
    Result oracle;
    {
      Overlay dense;
      ASSERT_NO_FATAL_FAILURE(overlay_for(*dev,legacy,edit,resources,dense));
      ASSERT_NO_FATAL_FAILURE(evaluate(*d,nullptr,edit,resources,cache,shapes,dense,Arm::Full,{},oracle));
    }
    ASSERT_TRUE(orbit_patch::matches(trials[0],image_of(oracle),image_of(lean)));
    ASSERT_TRUE(std::ranges::any_of(lean.entity,[](U id){return id!=0;}));
    const auto clear=clear_supplier(edit,resources,trials[0]);
    ASSERT_TRUE(clear);
    for (U i : {0u,1u}) {
      Result got;
      ASSERT_NO_FATAL_FAILURE(evaluate(*d,nullptr,clear,resources,cache,shapes,{},Arm::Strips,trials[i],got));
      ASSERT_TRUE(orbit_patch::matches(trials[i],image_of(oracle),image_of(got)));
      ASSERT_EQ(got.accepted,lean.accepted);
#ifdef PLD_ORBIT_WINDOW
      Result local;
      ASSERT_NO_FATAL_FAILURE(evaluate(*d,nullptr,clear,resources,cache,shapes,{},Arm::Strips,trials[i],local,true));
      ASSERT_TRUE(orbit_patch::matches(trials[i],image_of(oracle),image_of(local)));
      ASSERT_EQ(local.accepted,lean.accepted);
      ASSERT_GT(local.demand[2]+local.demand[3]+local.demand[4]+local.demand[5],0u);
#endif
    }
    for (U i=1; i<trials.size(); ++i) {
      Result got;
      const Patch q=trials[i];
      ASSERT_NO_FATAL_FAILURE(small(q,i==1 ? Arm::Strips : Arm::Full,got));
      ASSERT_TRUE(orbit_patch::matches(q,image_of(oracle),image_of(got)));
      if (i==1) {
        ASSERT_EQ(lean.rgba8,got.rgba8);
        ASSERT_EQ(lean.entity,got.entity);
        ASSERT_EQ(lean.accepted,got.accepted);
      }
      // The left-clipped box intersects the opening screen panel (entity
      // after 13 meshes and 9 cards), not just the empty screen exterior.
      if (i==3) ASSERT_TRUE(std::ranges::any_of(got.entity,[](U id){return id>22;}));
      got.entity.back() ^= 1;
      ASSERT_FALSE(orbit_patch::matches(q,image_of(oracle),image_of(got)));
    }
  }
  ASSERT_EQ(dev->errorCount(),0u);
  ASSERT_TRUE(tk::noErrors(*d));
}
// No legacy device or overlay capture on this independent arm.
void certified(bool windowed) {
#ifdef __APPLE__
  ASSERT_EQ(tk::executor(),"metal");
#else
  ASSERT_EQ(tk::executor(),"vulkan");
#endif
  auto opts=tk::options();
  opts.reclaimThread=false;
  PLD_GPU_OPEN(d,opts);
  ASSERT_EQ(d->facts().executor,gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  if (d->facts().backend==gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  const perf::w3d::Workload w;
  const auto preset=w.preset(width,height,"AgX");
  ASSERT_EQ(flatbuffers::GetRoot<schema::Preset>(preset.data())->settings()->tier0_mode(),
            schema::Tier0Mode::Hybrid64);
  const ResourceFn resources=[&](const ir::Hash& h)->std::span<const std::uint8_t> {
    return w.resources().at(h);
  };
  ir::Diagnostics diag;
  Desc edit;
  ASSERT_NO_FATAL_FAILURE(orbit_label::make_edit(scene::describe_snapshot(w.snapshot(changed_frame),diag),edit));
  const auto q=windows()[0];
  const auto clear=clear_supplier(edit,resources,q);
  ASSERT_TRUE(clear);
  TestStore cache(*d);
  ShapeCache shapes;
  Result got;
  ASSERT_NO_FATAL_FAILURE(evaluate(*d,nullptr,clear,resources,cache,shapes,{},Arm::Strips,q,got,windowed));
  const auto ids=std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t*>(got.entity.data()),got.entity.size()*sizeof(U));
  ASSERT_TRUE(tk::noErrors(*d));
  std::cout << "certified window=" << windowed << " rgba=" << ir::blake3(got.rgba8).hex() << " opening=" << ir::blake3(ids).hex() << '\n';
}
TEST(OrbitTransferNative, CertifiedOnly) { certified(false); }
#ifdef PLD_ORBIT_WINDOW
TEST(OrbitTransferNative, WindowOnly) { certified(true); }
#endif
TEST(OrbitTransferNative, RegionOnly) { transfer(false); }
TEST(OrbitTransferNative, CompareWithFull) { transfer(true); }
}  // namespace
}  // namespace palladion::render::view3d
