using Patch = orbit_patch::Request;

// Controlled denominator for an independent, in-graph comparator. The
// oracle is deliberately dense and has no compact replay or pack kernels.
orbit_patch::Image image_of(const Result& r) { return {r.rgba8,r.linear,r.entity}; }

void compact_donor(rhi::Device& dev, frame::FrameRenderer& legacy, const Desc& source,
                   const ResourceFn& resources, Patch q, Overlay& y) {
  ASSERT_TRUE(q.valid() && q.width==width && q.height==height);
  Bytes8 bytes;
  ASSERT_NO_FATAL_FAILURE(make_donor(source,bytes));
  Capture owner{dev};
  owner.records=dev.createBuffer({q.donor(),rhi::kBufReadback | rhi::kBufCopyDst,"orbit.Y5.rect"});
  ASSERT_TRUE(owner.records);
  U calls=0;
  frame::FrameInput in{bytes,resources,true,[&](rhi::CommandEncoder& e,const frame::StepCapture& c) {
    if (c.step) return;
    if (c.backdrop || !c.overlay || !c.overlay->overlay || !c.overlay->entity ||
        c.overlay->steps!=steps || c.overlay->width!=width || c.overlay->height!=height)
      throw std::runtime_error("wrong overlay source");
    orbit_patch::rows(q,[&](orbit_patch::Row row) {
      auto* src=row.ids ? c.overlay->entity : c.overlay->overlay;
      e.copyBufferToBuffer(src,row.source,owner.records,row.destination,row.bytes);
      ++calls;
    });
  }};
  // render() = submit + finish. No legacy.read, no borrowed map across
  // owner destruction, no read or second attempt after a failed submission.
  (void)legacy.render(in);
  ASSERT_EQ(calls,(steps+1)*q.box.h);
  const auto* p=static_cast<const U*>(dev.mapRead(owner.records));
  ASSERT_TRUE(p);
  const auto words=A(steps)*4*q.pixels();
  y.records.assign(p,p+words);
  y.ids.assign(p+words,p+words+q.pixels());
  ASSERT_EQ(dev.errorCount(),0u);
  std::cout << "orbit Y5 reads=" << q.donor() << " copies=" << calls << '\n';
}

void evaluate(gpu::Device& d,gpu::trace::TraceDevice* trace,const Desc& edit,
              const ResourceFn& resources,TestStore& cache,ShapeCache& shapes,
              const Overlay& y,Arm arm,std::optional<Patch> request,Result& out) {
  if (arm!=Arm::Full) {
    ASSERT_TRUE(request && arm==Arm::Strips);
    ASSERT_EQ(request->box,(orbit_patch::Box{patch.x,patch.y,patch.width,patch.height}));
  }
  LocalCapacityTable table;
  Cycle c{.enabled=true,.history=&table,.position=changed_frame,.compare_policy=true,
          .candidate=true,.requested=true,.revision=arm,.lowered=true,.transfer=request};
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

TEST(OrbitTransferLayout, RootsOnBothDeviceClasses) {
  const perf::w3d::Workload w;
  const ResourceFn resources=[&](const ir::Hash& h)->std::span<const std::uint8_t> {
    return w.resources().at(h);
  };
  ir::Diagnostics diagnostics;
  const auto seed=scene::describe_snapshot(w.snapshot(changed_frame),diagnostics);
  Desc edit;
  ASSERT_NO_FATAL_FAILURE(orbit_label::make_edit(seed,edit));
  for (auto cls : {gpu::DeviceClass::AppleTile,gpu::DeviceClass::VulkanCore}) {
    auto t=gpu::trace::TraceDevice::create(cls);
    {
      TestStore cache(t->device());
      ShapeCache shapes;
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
  ir::Diagnostics diag;
  const auto seed=scene::describe_snapshot(workload.snapshot(changed_frame),diag);
  Desc edit;
  ASSERT_NO_FATAL_FAILURE(orbit_label::make_edit(seed,edit));
  ASSERT_FALSE(::testing::Test::HasFailure());
  frame::FrameRenderer legacy(*dev,settings,{.slots=1,.worker_threads=1});
  auto small=[&](Patch q,Arm arm,Result& got) {
    Overlay y;
    ASSERT_NO_FATAL_FAILURE(compact_donor(*dev,legacy,edit,resources,q,y));
    ASSERT_NO_FATAL_FAILURE(evaluate(*d,nullptr,edit,resources,cache,shapes,y,arm,q,got));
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
TEST(OrbitTransferNative, RegionOnly) { transfer(false); }
TEST(OrbitTransferNative, CompareWithFull) { transfer(true); }
}  // namespace
}  // namespace palladion::render::view3d
