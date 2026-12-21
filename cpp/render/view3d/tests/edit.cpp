// Private, on demand. Share #636's fixture, real view kernels and retry machinery.
#include <chrono>
#include <cmath>
#include "palladion/scene/hashes.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/shaders/pld_edit_shaders.h"
#include "pixels.cpp"

namespace palladion::render::view3d {
namespace {
namespace edit {
using Clock = std::chrono::steady_clock;
using Bytes = std::vector<std::uint8_t>;
using Box = regions::Rect;
using Desc = std::shared_ptr<const scene::FrameDescription>;
// The battery starts a separate process per executor. Only its lavapipe
// process uses #636's software extent; never shrink a hardware run.
const bool software = tk::executor()=="lavapipe";
const U W = software ? width : 3840, H = software ? height : 2160;
const Box all{0, 0, W, H};
constexpr U sphere = 4;
enum class Mutation { None, Donor, Poison };
constexpr char codes[] = "trial.rgb.patch";
constexpr char scratch[] = "trial.linear.local";
A area(Box d) { return d.empty() ? 0 : A(d.x1 - d.x0) * (d.y1 - d.y0); }
Clock::time_point stamp() { return software ? Clock::time_point{} : Clock::now(); }
A ns(Clock::time_point start) {
  return A(std::chrono::duration_cast<std::chrono::nanoseconds>(stamp() - start).count());
}
Box intersect(Box a, Box b) {
  Box r{std::max(a.x0,b.x0), std::max(a.y0,b.y0), std::min(a.x1,b.x1), std::min(a.y1,b.y1)};
  return r.empty() ? Box{} : r;
}
Box enclose(Box a, Box b) {
  if (a.empty()) return b;
  if (b.empty()) return a;
  return {std::min(a.x0,b.x0), std::min(a.y0,b.y0), std::max(a.x1,b.x1), std::max(a.y1,b.y1)};
}

// Shape of the only accepted change: normalize just the edited sphere's
// emission and model. Every other leaf, its order, camera, lighting,
// environment and cards must match. Fixed device/epoch/format/preset
// within this fixture. No overlay, IDs, nonlocal effect or temporal state.
struct Proof {
  ir::Hash view, others, same_geometry;
  Box bounds;
};
std::optional<Proof> dependencies(const scene::FrameDescription& d) {
  if (d.view->steps.size()!=1 ||
      d.overlay.size()!=1 || !d.overlay[0]->draws.empty() || d.scene3->draws.size()<=sphere)
    return std::nullopt;
  auto scene3 = *d.scene3;
  for (const auto& draw : scene3.draws)
    if (draw.kind!=scene::Draw3::Kind::Mesh) return std::nullopt;
  auto& changed = scene3.draws[sphere];
  if (changed.translucent || changed.model.size()!=steps) return std::nullopt;
  changed.material.emission = {};
  const auto geometry=scene::draw3_leaf(changed);
  changed.model.assign(1,scene::Mat4{});
  changed.leaf = scene::draw3_leaf(changed);
  return Proof{d.view->hash, scene::scene3_hash(scene3), geometry, {}};
}
std::optional<Proof> proof(const std::shared_ptr<const FrameData>& data) {
  auto checked=dependencies(*data->source);
  if (!checked || data->steps!=steps || data->width!=W || data->height!=H) return std::nullopt;
  auto p=*checked;
  auto project = footprint(data);
  for (U k=0;k<steps;++k) {
    auto r = project(sphere,k);
    if (!r) return std::nullopt;
    p.bounds = enclose(p.bounds,*r);
  }
  return p;
}
Box damage(const Proof& a, const std::optional<Proof>& b) {
  if (!b || a.view!=b->view || a.others!=b->others) return all;
  const Box d = enclose(a.bounds,b->bounds);
  if (d.empty()) return {};
  // Outward to one whole resolve group (also whole 4:2:0 blocks).
  return {d.x0/8*8,d.y0/8*8,std::min(W,(d.x1+7)/8*8),std::min(H,(d.y1+7)/8*8)};
}
Desc make(const perf::w3d::Workload& workload, float scale, bool revised, bool away=false) {
  auto bytes = snapshot(workload,Shot::Movers,317);
  std::unique_ptr<schema::FrameSnapshotT> s(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  auto& object = *s->tier1->draws.at(sphere);
  if (revised) object.material->emission = std::make_unique<schema::Vec3f>(.125f,1.5f,6.f);
  for (auto& m : object.model) {
    float v[16];
    for (U j=0;j<16;++j) v[j]=m.m()->Get(j);
    for (U j : {0u,5u,10u}) v[j]*=scale; // W-3d sphere: pure translation.
    if (away) {
      const auto* camera = s->view->steps.front()->view_from_world->m();
      for (U j=0;j<3;++j) v[12+j]+=100.f*camera->Get(4*j);
    }
    m = schema::Mat4f(flatbuffers::span<const float,16>(v));
  }
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb,s.get()));
  ir::Diagnostics diag;
  auto frame = scene::describe_snapshot(std::span<const std::uint8_t>(fb.GetBufferPointer(),fb.GetSize()),diag);
  if (!frame || scene::validate_description(*frame,steps).has_errors()) throw std::logic_error("edit fixture invalid");
  return frame;
}

// Host RGB24, no pitch or alpha. Unchanged pixels go straight to the host
// RGBA8 sink; there is no reason to cross PCIe twice to get them there.
// The accepted patch already occupies D. No alias with the donor.
Bytes pack(const Bytes& rgba) {
  Bytes rgb(3ull*W*H);
  for (size_t i=0;i<W*H;++i) std::memcpy(&rgb[3*i],&rgba[4*i],3);
  return rgb;
}
void exterior(Bytes& dst,Box d,const Bytes& rgb,Mutation mutation=Mutation::None) {
  if (rgb.size()!=3ull*W*H || dst.size()!=4ull*W*H) throw std::logic_error("edit sizes");
  for (U y=0;y<H;++y) {
    auto outside = [&](U x0,U x1) {
      for (U x=x0;x<x1;++x) {
        const U i = y*W+x;
        std::memcpy(&dst[4*i],&rgb[3*i],3);
        dst[4*i+3]=255;
      }
    };
    if (y<d.y0 || y>=d.y1) { outside(0,W); continue; }
    // Mutant: treat the first patched column as part of the donor span.
    outside(0,d.x0+(mutation==Mutation::Donor));
    outside(d.x1,W);
  }
}

struct Push {
  A bytes;
  U width, row0, rows, x, y, pad;
  A picture;
};
using Block = edit_shaders::push::edit_codes::gEdit;
static_assert(sizeof(Push)==Block::size && offsetof(Push,picture)==Block::offset::picture);

// Same #625 threshold search and row-major output words, compact rectangle
// only on repair. Neither trial product is shared or a frame-cache entry.
void terminal(Registry& r,Box d,bool repair) {
  Component rgba;
  rgba.name="patch";
  rgba.kind=gpu::SlotKind::Bytes;
  rgba.memory=gpu::Memory::Readback;
  rgba.record_bytes=4;
  ASSERT_TRUE(r.add_form({codes,{rgba},"exact"}));
  Implementation i;
  i.kind=output_kind_id(OutputKind::Rgba8);
  i.id="edit.codes";
  i.classes={gpu::DeviceClass::VulkanCore,gpu::DeviceClass::AppleTile};
  i.forms={codes,"",{{repair?scratch:regions::kPicture}}};
  auto m=edit_shaders::edit_codes();
  i.exec.modules={m};
  i.exec.pipelines={gpu::ComputePipelineDesc{m,"csCodes",i.id}};
  i.exec.plan=[](std::span<const NodeShape>,const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name="edit.codes";
    p.uses={{SlotRef::input(0),gpu::Access::Read,gpu::kStageCompute},
            {SlotRef::output(),gpu::Access::Write,gpu::kStageCompute}};
    p.cut=CutAxis{"rows",1,std::nullopt};
    p.cost=Cost{Cost::Fs::fs(8'000'000'000ull),{},{{"pixels",Cost::Fs::fs(6'000'000)}}};
    f.passes.push_back(p);
    return f;
  };
  i.exec.outputs=[d](const SizeContext&) { return std::vector<std::vector<A>>{{area(d)*4},{}}; };
  i.exec.sizes=[d](const SizeContext&) {
    Sizes s;
    s.counts={{"rows",d.y1-d.y0,1},{"pixels",area(d),d.x1-d.x0}};
    return s;
  };
  i.exec.record=[d](RecordContext& c) {
    auto* e=c.open();
    if (!e) return;
    Push p{e->address(c.uses[1][0]),d.x1-d.x0,U(c.chunk.begin),U(c.chunk.end-c.chunk.begin),
           d.x0,d.y0,0,e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines.front(),&p,sizeof p,(p.width+7)/8,(p.rows+7)/8);
    e->end();
  };
  std::string why;
  ASSERT_TRUE(r.add_implementation(i,&why)) << why;
  for (auto cls:i.classes) ASSERT_TRUE(r.prefer(i.kind,cls,{i.id},&why)) << why;
}

// No ID root. #636 only grants these rectangles to private recyclable
// views. The clone of compose.slang rejects exterior pixels before reading
// Y10, including the last pass, writing a defined sentinel there. Its
// compact middle lists visit only f.middle_bounds(). Never publish it.
Box need(const regions::CompositeFrame& f,Box d,U k,Mutation mutation) {
  // Mutant: underdeclare the last view by one column. Both raster and
  // exterior poison follow the grant, but the actual fold still reads D.
  if (mutation==Mutation::Poison && k+1==steps) ++d.x0;
  return k && k+1<steps ? intersect(d,f.middle_bounds()) : d;
}
void consumer(Registry& r,Box d,Mutation mutation) {
  Registry source=r;
  regions::register_composite(source,regions::ViewReads::ActiveTiles);
  std::string why;
  auto form=*source.form(regions::kPicture);
  form.id=scratch;
  ASSERT_TRUE(r.add_form(form,&why)) << why;
  for (const char* name : {regions::kOverlay,regions::kPicking}) {
    ASSERT_TRUE(r.add_form(*source.form(name),&why)) << why;
  }
  auto i=*source.implementation("engine.composite","motion.composite");
  i.id="edit.local";
  i.forms.main=scratch;
  auto& e=i.exec;
  auto module=edit_shaders::edit_fold();
  e.modules={module};
  for (auto& p:e.pipelines) std::get<gpu::ComputePipelineDesc>(p).module=module;
  e.input_region=[d,mutation](const SizeContext& c,U port,U k)->std::optional<graph::Region> {
    if (port) return std::nullopt;
    const auto& f=regions::FrameContext::from(c.frame);
    auto b=need(f,d,k,mutation);
    return graph::Region{b.x0,b.y0,b.x1-b.x0,b.y1-b.y0};
  };
  e.sizes=[sizes=e.sizes](const SizeContext& c) {
    auto s=sizes(c);
    if (s.error.empty()) s.slots.at(0)+=16;
    return s;
  };
  e.cpu=[upload=e.cpu,d](const CpuContext& c) {
    upload(c);
    auto bytes=c.stream[0];
    if (bytes.size()<32 || bytes.size()%4 || bytes.size()/4>=1u<<24)
      throw std::logic_error("edit table");
    const float index=float(bytes.size()/4-4);
    const float box[4]={float(d.x0),float(d.y0),float(d.x1),float(d.y1)};
    std::memcpy(bytes.data()+12,&index,4); // reserved fourth background component
    std::memcpy(bytes.data()+bytes.size()-16,box,16);
  };
  ASSERT_TRUE(r.add_implementation(i,&why)) << why;
  for (auto cls:i.classes) ASSERT_TRUE(r.prefer(i.kind,cls,{i.id},&why)) << why;
}

// #636's poison module; supply the actual grants, including the ends.
void poison_views(Registry& r,Box d,Mutation mutation) {
  Registry source=r;
  register_view3d(source,ViewStorage::Recyclable);
  for (const auto& impl:source.implementations()) {
    if (impl->kind!="engine.view3d") continue;
    auto i=*impl;
    i.id+=".edit-poison";
    testing::poison_exterior(i,false);
    i.exec.cpu=[prepare=impl->exec.cpu,d,mutation](const CpuContext& c) {
      prepare(c);
      auto b=need(regions::FrameContext::from(c.frame),d,c.nodes.front()->params[2].u,mutation);
      StepUniforms step;
      if (c.stream[0].size()!=sizeof step) throw std::logic_error("step layout");
      std::memcpy(&step,c.stream[0].data(),sizeof step);
      step.band[0]=b.x0; step.band[2]=b.y0; step.band[3]=b.x1; step.size[3]=b.y1;
      std::memcpy(c.stream[0].data(),&step,sizeof step);
    };
    std::string why;
    ASSERT_TRUE(r.add_implementation(i,&why)) << why;
    for (auto cls:i.classes) ASSERT_TRUE(r.prefer(i.kind,cls,{i.id},&why)) << why;
  }
}

// Test-only raster entries from bd484c570 view.cpp. Preserve the native
// clears, attachments, counters, pipeline and original draw numbers. Never
// delete a draw from the description (that would renumber depth ties).
// Check all poses against the full patch; cards and unsafe bounds stay.
void culled_raster(RecordContext& c,Box d) {
  const auto& data=regions::FrameContext::from(c.frame).producers.view;
  const auto& v=data->view3d;
  const auto project=footprint(data);
  const bool build=c.tmpl.name=="build";
  const auto& r=c.needed;
  const Box grant{r.x,r.y,r.x+r.width,r.y+r.height};
  if (intersect(d,grant)!=grant)
    throw std::logic_error("edit cull requires a grant within damage");
  const gpu::RenderArea area{r.x,r.y,r.width,r.height};
  const gpu::Attachment extent{.use=10,.discard=true,.store=false};
  const gpu::Attachment targets[]={{.use=2},{.use=3},{.use=4}};
  auto* e=build?c.list.render(c.pass,{&extent,1},area):c.list.render(c.pass,targets,area);
  if (!e) return;
  auto addr=[&](U i){return e->address(c.uses[i][0]);};
  abi::Raster push{};
  push.step=addr(0);
  push.draws=addr(1);
  if (build) {
    push.opaque_depth=e->handle(c.uses[5][0]);
    push.opaque_draw=e->handle(c.uses[6][0]);
    push.heads=addr(7);
    push.counter=addr(8);
    push.nodes=addr(9);
    constexpr U nodes=14; // #636 Slot::Nodes
    e->bump({8,0,U(c.sizes.slots.at(nodes)/4),8,0,gpu::BumpForm::Guarded});
  }
  auto* counts=regions::CounterScope::current();
  if (counts && !build) {
    counts->view_raster_pixels+=A(r.width)*r.height;
    ++counts->restricted_views;
  }
  auto emit=[&](U pipeline,U vertices) {
    e->draw(c.pipelines[pipeline],&push,sizeof push,vertices);
    if (counts) {
      ++counts->view_draws;
      counts->view_triangles+=vertices/3;
    }
  };
  for (U draw:build?v.translucent:v.opaque) {
    bool miss=true;
    for (U k=0;k<steps;++k) {
      const auto b=project(draw,k);
      if (!b || !intersect(*b,d).empty()) { miss=false; break; }
    }
    if (miss) continue;
    const auto& mesh=data->mesh(draw);
    const auto pin=mesh.entry->pin(c);
    if (!pin.ok()) return;
    push.vertices=pin.address;
    push.indices=pin.address+mesh.index_offset;
    push.draw=draw;
    push.double_sided=v.double_sided[draw];
    emit(build?1:0,mesh.index_count);
  }
  if (build && !v.glyphs.empty()) {
    push.glyphs=addr(2);
    push.curves=addr(3);
    push.words=addr(4);
    push.draw=0;
    emit(2,U(v.glyphs.size()*6));
  }
  e->end();
}
void cull_views(Registry& r,Box d) {
  Registry source=r;
  register_view3d(source,ViewStorage::Recyclable);
  for (const auto& impl:source.implementations()) {
    if (impl->kind!="engine.view3d") continue;
    auto i=*impl;
    i.id+=".edit-cull";
    i.exec.record=[record=i.exec.record,d](RecordContext& c) {
      if (c.needed.width && c.needed.height && (c.tmpl.name=="opaque" || c.tmpl.name=="build"))
        culled_raster(c,d);
      else record(c);
    };
    std::string why;
    ASSERT_TRUE(r.add_implementation(i,&why)) << why;
    for (auto cls:i.classes) ASSERT_TRUE(r.prefer(i.kind,cls,{i.id},&why)) << why;
  }
}

enum class Arm { Clean, Today, Repair, Cull, Poison };
struct Route {
  Arm arm;
  Box box;
  Mutation mutation;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pipelines;
  std::optional<ResolvedPreset> preset;
  LocalCapacityTable hints;
  bool patch() const { return arm==Arm::Repair || arm==Arm::Cull || arm==Arm::Poison; }
  std::string implementation(gpu::Device& dev) const {
    std::string id=view_implementation(dev.deviceClass(),CountLinks::Granted);
    if (arm==Arm::Cull) id+=".edit-cull";
    if (arm==Arm::Poison) id+=".edit-poison";
    return id;
  }
  explicit Route(Arm a,Box b=all,Mutation m=Mutation::None):arm(a),box(b),mutation(m) {}
  void borrow_hints(gpu::Device& dev,const Route& baseline) {
    const auto impl=baseline.implementation(dev);
    for (auto role:{"nodes","edges","tail32","tail128","tail512","tail4096"}) {
      if (auto n=baseline.hints.get({"engine.view3d",impl,role,baseline.preset->key}))
        hints.learn({"engine.view3d",implementation(dev),role,preset->key},*n);
    }
  }
  void setup(gpu::Device& dev) {
    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    if (arm==Arm::Poison) { ASSERT_NO_FATAL_FAILURE(poison_views(r,box,mutation)); }
    else if (arm==Arm::Cull) { ASSERT_NO_FATAL_FAILURE(cull_views(r,box)); }
    else register_view3d(r,ViewStorage::Recyclable);
    if (patch()) { ASSERT_NO_FATAL_FAILURE(consumer(r,box,mutation)); }
    else regions::register_composite(r,arm==Arm::Clean?regions::ViewReads::Whole:regions::ViewReads::ActiveTiles);
    ASSERT_NO_FATAL_FAILURE(terminal(r,box,patch()));
    reg=r.freeze();
    auto base=builtin_preset("preview",*reg);
    ASSERT_TRUE(base);
    auto& s=*base->settings;
    s.output_width=W; s.output_height=H;
    s.shutter_steps=steps; s.samples_3d=4;
    s.view_transform="AgX"; s.output_transform="sRGB";
    std::string why;
    preset=resolve_preset(*base,*reg,dev.deviceClass(),dev.facts(),&why);
    ASSERT_TRUE(preset) << why;
    pipelines=Pipelines::warm(*reg,dev,nullptr,&why);
    ASSERT_TRUE(pipelines) << why;
  }
};

struct Sample {
  A wall=0, gpu=0, merge=0, charge=0, raster=0;
  A draws=0, triangles=0;
  U attempts=0;
};
struct Source {
  gpu::Device& dev;
  ResourceFn resources;
  TestStore meshes;
  ShapeCache shapes;
  Source(gpu::Device& d,const perf::w3d::Workload& w)
    :dev(d),resources([&w](const ir::Hash& h)->std::span<const std::uint8_t>{return w.resources().at(h);}),meshes(d) {}
  std::shared_ptr<const FrameData> prepare_data(const Desc& desc,const Route& route) {
    regions::WorkerScope lease(nullptr,&shapes);
    return std::make_shared<const FrameData>(desc,*route.preset->table.settings,resources,meshes);
  }
};
struct Donor { Proof proof; Bytes rgb; };

// A fully drained private unit. Capture into preallocated memory only.
// Do not consume a byte of a rejected attempt. The store has no hits on
// this material change (all view keys change, overlay absent).
void submit(gpu::Device& dev,const InstanceContext& ctx,const Instance& inst,
            const std::shared_ptr<gpu::Frame>& frame,Box d,Bytes& dst,UnitOutcome& out,Sample& sample) {
  ASSERT_EQ(dst.size(),4*area(all));
  ASSERT_FALSE(d.empty());
  ASSERT_EQ(intersect(d,all),d);
  const auto& u=inst.units.front();
  ASSERT_EQ(u.recycling.views,steps);
  ASSERT_EQ(u.judged.size(),steps);
  U grants=0;
  for (const auto& n:u.needed)
    grants+=n.verdict==NeededInput::Verdict::Granted;
  regions::ProducerCounts work;
  regions::CounterScope charge(&work);
  std::string why;
  ASSERT_TRUE(prepare(inst,0,*frame,ctx,&why)) << why;
  auto rec=dev.record(frame,u.graph,u.bindings,u.labels);
  ASSERT_TRUE(record(inst,0,*rec,dev,ctx,&why)) << why;
  ASSERT_EQ(work.restricted_views,grants);
  out.assign(u.graph.segments.size(),{false,gpu::Outcome::Completed,{}});
  bool copied=false;
  rec->onSegment([&](gpu::SegmentEvent& event) {
    U k=event.segment();
    out[k]={true,event.completion().outcome,{}};
    if (out[k].outcome!=gpu::Outcome::Completed) return;
    out[k].verdict=judge(inst,0,k,*rec);
    for (U i=0;i<u.slots.size();++i) {
      const auto& slot=u.slots[i];
      if (slot.role!=SlotSite::Role::Product || slot.last_segment!=std::int32_t(k) ||
          ctx.plan->products[slot.index].form!=codes) continue;
      const auto bytes=rec->readback(i);
      if (bytes.size()!=4*area(d)) continue;
      // Tentative until the entire shutter fits. Every retry replaces
      // every row, including any bytes from a rejected attempt.
      if (d==all) std::memcpy(dst.data(),bytes.data(),bytes.size());
      else {
        const U row=4*(d.x1-d.x0);
        for (U y=d.y0;y<d.y1;++y)
          std::memcpy(&dst[4*(y*W+d.x0)],bytes.data()+(y-d.y0)*row,row);
      }
      copied=true;
    }
  });
  std::vector<gpu::SegmentRef> refs;
  for (U k=0;k<out.size();++k) refs.push_back({rec,k});
  auto serial=dev.submit(refs);
  ASSERT_NE(serial,0u) << rec->refusal();
  auto done=dev.wait(serial);
  ASSERT_EQ(done.outcome,gpu::Outcome::Completed) << done.what;
  ASSERT_EQ(dev.errorCount(),0u);
  for (const auto& s:out) {
    ASSERT_TRUE(s.submitted);
    ASSERT_EQ(s.outcome,gpu::Outcome::Completed);
    ASSERT_FALSE(s.verdict.reject);
  }
  ASSERT_TRUE(copied);
  sample.raster+=work.view_raster_pixels;
  sample.draws+=work.view_draws;
  sample.triangles+=work.view_triangles;
  sample.charge=std::max<A>(sample.charge,frame->reserved());
  if (std::getenv("PALLADION_VIEW_TIMING")) { ASSERT_GT(done.gpuEndNs,done.gpuStartNs); }
  if (done.gpuEndNs>done.gpuStartNs) sample.gpu+=done.gpuEndNs-done.gpuStartNs;
  ++sample.attempts;
}

// All arms start at validated descriptions with warm pipelines and resident
// resources. Timer includes preparation/proof, graph, any restart, GPU,
// readback and moving all host bytes to a complete fresh RGBA8 destination.
void render(Source& source,Route& route,const Desc& desc,const Donor* donor,
            Bytes& dst,Sample& metrics,bool force=false,Donor* seed=nullptr) {
  metrics={};
  auto start=stamp();
  auto& dev=source.dev;
  const auto& s=*route.preset->table.settings;
  ASSERT_EQ(s.view_transform,"AgX");
  ASSERT_EQ(s.output_transform,"sRGB");
  ASSERT_EQ(s.output_width,W);
  ASSERT_EQ(s.output_height,H);
  ASSERT_EQ(s.shutter_steps,steps);
  ASSERT_EQ(s.samples_3d,4u);
  if (donor && donor->proof.bounds.empty()) {
    // Same transforms and mesh, proven offscreen at all poses: no view
    // preparation, mesh request, graph or GPU submission on this edit.
    auto check=dependencies(*desc);
    if (check && check->same_geometry==donor->proof.same_geometry && damage(donor->proof,check).empty()) {
      const auto t=stamp();
      exterior(dst,{},donor->rgb);
      metrics.merge=ns(t);
      metrics.wall=ns(start);
      return;
    }
  }
  auto data=source.prepare_data(desc,route);
  if (seed) {
    auto key=proof(data);
    ASSERT_TRUE(key);
    seed->proof=*key;
  }
  if (donor) {
    const Box d=damage(donor->proof,proof(data));
    if (d.empty()) {
      const auto t=stamp();
      exterior(dst,d,donor->rgb);
      metrics.merge=ns(t);
      metrics.wall=ns(start);
      return;
    }
    // No opportunistic half-repair. Broad / refused runs use Today.
    if (d==all) { ASSERT_EQ(route.arm,Arm::Today); }
    ASSERT_EQ(d,route.box);
  }
  ASSERT_EQ(route.patch(),donor!=nullptr && route.box!=all);
  regions::Producers producers;
  producers.view=data;
  regions::FrameContext frame(desc,s,source.resources,producers,footprint(data),route.arm!=Arm::Clean);
  if (route.patch()) { ASSERT_TRUE(frame.local()); }
  const auto built=build_today(*desc,*route.reg,TodayRoots{{OutputKind::Rgba8},false,false});
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon=canonical(*built.graph);
  const auto plan=lower(canon.shape,*route.preset,*route.reg);
  ASSERT_TRUE(plan.plan) << plan.error;
  LocalResolver resolver(dev,dev.derivedBudget());
  resolver.policy=[](const ProductRequest&){return Answer::Keep;};
  InstanceContext ctx;
  ctx.graph=&*built.graph;
  ctx.canonical=&canon;
  ctx.registry=route.reg;
  ctx.plan=plan.plan.get();
  ctx.resolver=&resolver;
  ctx.capacities=&route.hints;
  ctx.frame=frame.context();
  ctx.preset=&*route.preset;
  ctx.pipelines=route.pipelines;
  ctx.device=&dev;
  if (force) {
    const auto impl=route.implementation(dev);
    ctx.demands[{"engine.view3d",impl,"nodes",route.preset->key}]=1;
    ctx.demands[{"engine.view3d",impl,"edges",route.preset->key}]=1;
  }
  for (;;) {
    auto made=instantiate(ctx);
    ASSERT_TRUE(made.instance) << made.error;
    ASSERT_EQ(made.instance->units.size(),1u);
    const auto& u=made.instance->units.front();
    auto a=testing::serial_admit(dev,u.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    UnitOutcome out;
    ASSERT_NO_FATAL_FAILURE(submit(dev,ctx,*made.instance,a.frame,route.box,dst,out,metrics));
    a.frame->release();
    if (!cutoff(out)) break;
    // The failed attempt was Keep-only, with no published product. Restart
    // the whole shutter from its real reported demand, never consume a prefix.
    ASSERT_LT(metrics.attempts,10u);
    auto next=retry(*made.instance,std::span(&out,1),ctx);
    ASSERT_TRUE(next.instance) << next.error;
    ctx.demands=next.instance->demands;
    ASSERT_FALSE(ctx.demands.empty());
    a.frame.reset();
    ASSERT_TRUE(dev.reclaim());
  }
  if (force) { ASSERT_GT(metrics.attempts,1u); }
  for (const auto& [key,n]:ctx.demands) route.hints.learn(key,n);
  const auto transfer=stamp();
  if (route.patch()) exterior(dst,route.box,donor->rgb,route.mutation);
  if (seed) seed->rgb=pack(dst);
  metrics.merge=ns(transfer);
  metrics.wall=ns(start);
  A target=route.arm==Arm::Clean?steps*area(all):
      2*area(route.box)+(steps-2)*area(intersect(route.box,frame.middle_bounds()));
  if (route.mutation==Mutation::Poison) target-=route.box.y1-route.box.y0;
  ASSERT_EQ(metrics.raster,target*metrics.attempts);
}

// Pick the object size, never a crop of the result. The only difference
// between A and B at a given size is the same emission edit.
float scale_for(Source& src,const Route& ref,const perf::w3d::Workload& w,double target) {
  if (!target) return 1;
  float lo=1,hi=14;
  for (int k=0;k<12;++k) {
    const float mid=(lo+hi)*.5f;
    auto p=proof(src.prepare_data(make(w,mid,false),ref));
    if (p && double(area(p->bounds))/area(all)<target) lo=mid;
    else hi=mid;
  }
  return lo;
}

void same_output(const Bytes& x,const Bytes& y) {
  ASSERT_EQ(x.size(),4*area(all));
  ASSERT_EQ(x.size(),y.size());
  auto diff=std::mismatch(x.begin(),x.end(),y.begin());
  ASSERT_TRUE(diff.first==x.end()) << "first differing byte " << diff.first-x.begin();
}
void print_sample(const char* arm,int run,Box d,const Sample& s) {
  if (software) return;
  std::cout<<"edit arm="<<arm<<" run="<<run<<" damage="<<area(d)<<" frac="<<double(area(d))/area(all)
           <<" raster="<<s.raster<<" attempts="<<s.attempts<<" charge_B="<<s.charge
           <<" draws="<<s.draws<<" triangles="<<s.triangles
           <<" gpu_ns="<<s.gpu<<" host_merge_ns="<<s.merge<<" wall_ns="<<s.wall<<'\n';
}
double median(std::vector<double> v) {
  std::sort(v.begin(),v.end());
  return v.at(v.size()/2);
}
struct Blocks {
  double delta=0,mad=0,base_gpu=0,candidate_gpu=0,packing=0;
};
// One observation = mean of two opposite-order differences. Neither
// comparison nor printing sits between turns. Swap sink buffers by
// position too. Restore the chosen learned state outside each timer.
void balanced(Source& src,Box d,const Desc& desc,const Bytes& expected,const Donor* donor,
              Route& base,const LocalCapacityTable& base_state,Route& candidate,
              const LocalCapacityTable& candidate_state,const char* label,Blocks& stats) {
  std::vector<double> differences,base_gpu,candidate_gpu,packing;
  Bytes sink[2]={Bytes(expected.size()),Bytes(expected.size())};
  for (int block=0;block<5;++block) {
    double diff=0,left=0,right=0,pack_ns=0;
    for (int order=0;order<2;++order) {
      const int first=(block+order)%2;
      Sample samples[2];
      Donor trial;
      for (auto& dest:sink) std::fill(dest.begin(),dest.end(),0xa5);
      for (int turn=0;turn<2;++turn) {
        const int arm=first^turn;
        auto& route=arm?candidate:base;
        route.hints=arm?candidate_state:base_state;
        ASSERT_NO_FATAL_FAILURE(render(src,route,desc,arm?donor:nullptr,sink[turn],samples[arm],
                                       false,arm && !donor?&trial:nullptr));
      }
      for (const auto& dest:sink) { ASSERT_NO_FATAL_FAILURE(same_output(expected,dest)); }
      const auto& a=samples[0];
      const auto& b=samples[1];
      ASSERT_GT(a.gpu,0u);
      if (donor && d.empty()) {
        ASSERT_EQ(b.attempts,0u);
        ASSERT_EQ(b.gpu,0u);
      } else { ASSERT_GT(b.gpu,0u); }
      std::cout<<"edit pair="<<label<<" block="<<block<<" first="<<first<<'\n';
      print_sample(donor?"today":"seed_base",2*block+order,d,a);
      print_sample(label,2*block+order,d,b);
      diff+=(double(a.wall)-double(b.wall))/2;
      left+=double(a.gpu)/2;
      right+=double(b.gpu)/2;
      pack_ns+=double(b.merge)/2;
    }
    differences.push_back(donor?diff:-diff);
    base_gpu.push_back(left);
    candidate_gpu.push_back(right);
    packing.push_back(pack_ns);
  }
  stats.delta=median(differences);
  for (auto& x:differences) x=std::abs(x-stats.delta);
  stats.mad=median(differences);
  stats.base_gpu=median(base_gpu);
  stats.candidate_gpu=median(candidate_gpu);
  stats.packing=median(packing);
}

void decision(Box d,const char* arm,const Blocks& seed,const Blocks& first,const Blocks& trained) {
  const double extra=std::max(seed.packing,seed.delta);
  const double net=first.delta+5*trained.delta-extra;
  const double noise=first.mad+5*trained.mad+seed.mad;
  std::cout<<"edit decision arm="<<arm<<" damage="<<area(d)<<" frac="<<double(area(d))/area(all)
           <<" seed_ns="<<extra<<" seed_mad_ns="<<seed.mad
           <<" first_saved_ns="<<first.delta<<" first_mad_ns="<<first.mad
           <<" first_today_gpu_ns="<<first.base_gpu<<" first_gpu_ns="<<first.candidate_gpu
           <<" trained_saved_ns="<<trained.delta<<" trained_mad_ns="<<trained.mad
           <<" trained_today_gpu_ns="<<trained.base_gpu<<" trained_gpu_ns="<<trained.candidate_gpu
           <<" first_net_ns="<<first.delta-extra<<" six_net_ns="<<net
           <<" keep6="<<(net>2*noise)<<std::endl;
}
// A negative run must fail the ordinary byte comparison. Identify it only
// if the bad column has the expected source and every other byte matches.
void witness(const Bytes& oracle,const Bytes& out,const Donor& bad,Box d,Mutation mutation) {
  if (mutation==Mutation::None || oracle==out) return;
  Bytes expected=oracle;
  for (U y=d.y0;y<d.y1;++y) {
    const U i=y*W+d.x0;
    if (mutation==Mutation::Donor) std::memcpy(&expected[4*i],&bad.rgb[3*i],3);
    else std::fill_n(&expected[4*i],3,255); // poison OW=32 even at weight 1/8
  }
  ASSERT_TRUE(out==expected) << "unexpected mutation signature";
  std::cout<<"edit witness="<<(mutation==Mutation::Donor?"donor":"poison")
           <<" column="<<d.x0<<std::endl;
}
void experiment(gpu::Device& dev,bool timed,Mutation mutation=Mutation::None) {
  const perf::w3d::Workload workload({.frames=417});
  Source src(dev,workload);
  Route clean(Arm::Clean),today(Arm::Today);
  ASSERT_NO_FATAL_FAILURE(clean.setup(dev));
  ASSERT_NO_FATAL_FAILURE(today.setup(dev));
  Bytes oracle(4*area(all)),original(oracle.size()),out(oracle.size());
  for (double target : {0.,.001,.25,.5,-1.}) {
    if (software && target>0.) continue; // sizes for break-even are hardware only
    const bool away=target<0;
    const bool tiny=target==.001;
    const float scale=away ? 1.f : tiny ? .08f : scale_for(src,clean,workload,target);
    auto a=make(workload,scale,false,away),b=make(workload,scale,true,away);
    ASSERT_NE(a->scene3->hash,b->scene3->hash);
    Donor donor;
    Sample seed,ref,now,patched,culled;
    // Keep A independent of B, including B at any previous size.
    clean.hints=LocalCapacityTable{};
    today.hints=LocalCapacityTable{};
    ASSERT_NO_FATAL_FAILURE(render(src,clean,a,nullptr,original,ref));
    ASSERT_NO_FATAL_FAILURE(render(src,clean,b,nullptr,oracle,ref));
    ASSERT_NO_FATAL_FAILURE(render(src,today,a,nullptr,out,seed,false,&donor));
    ASSERT_NO_FATAL_FAILURE(same_output(original,out));
    ASSERT_TRUE(pack(original)==donor.rgb);
    const auto today_a=today.hints;
    auto key=proof(src.prepare_data(b,today));
    ASSERT_TRUE(key);
    const Box d=damage(donor.proof,key);
    ASSERT_EQ(d.empty(),away);
    if (software) { ASSERT_LT(area(d),area(all)); }
    else if (tiny) { ASSERT_LT(double(area(d))/area(all),.01); }
    else { ASSERT_LT(std::abs(double(area(d))/area(all)-std::max(0.,target)),.08); }
    // The same colour can occur under a new ID. This trial has no ID
    // root and never infers coverage from colour or opening picks.
    A changes=0;
    for (size_t i=0;i<area(all);++i) {
      if (oracle[4*i+3]!=255u || out[4*i+3]!=255u) FAIL()<<"unwritten pixel "<<i;
      if (std::memcmp(&oracle[4*i],&out[4*i],4)) {
        ++changes;
        const U x=U(i%W),y=U(i/W);
        ASSERT_TRUE(x>=d.x0 && x<d.x1 && y>=d.y0 && y<d.y1);
      }
    }
    ASSERT_EQ(changes==0,away);
    ASSERT_EQ(damage(donor.proof,std::nullopt),all);
    auto stale=*key;
    stale.others=ir::Hash{};
    ASSERT_EQ(damage(donor.proof,stale),all);
    std::cout<<"edit scale="<<scale<<" target="<<target<<" changed="<<changes
             <<" donor_B="<<donor.rgb.size()<<" proof_B="<<sizeof(Proof)<<'\n';
    print_sample("clean", -1,d,ref);
    Route repair(Arm::Repair,d),cull(Arm::Cull,d);
    if (!away) {
      ASSERT_NO_FATAL_FAILURE(repair.setup(dev));
      ASSERT_NO_FATAL_FAILURE(cull.setup(dev));
      repair.borrow_hints(dev,today);
      cull.borrow_hints(dev,today);
    }
    const auto repair_a=repair.hints,cull_a=cull.hints;
    // Disposable B warm-ups. Snapshot only for the B-trained comparison.
    ASSERT_NO_FATAL_FAILURE(render(src,today,b,nullptr,out,now));
    ASSERT_NO_FATAL_FAILURE(same_output(oracle,out));
    print_sample("today",-1,d,now);
    const auto today_b=today.hints;
    auto& path=away?today:repair;
    std::fill(out.begin(),out.end(),0xa5);
    ASSERT_NO_FATAL_FAILURE(render(src,path,b,&donor,out,patched));
    ASSERT_NO_FATAL_FAILURE(same_output(oracle,out));
    print_sample("repair",-1,d,patched);
    ASSERT_EQ(patched.attempts==0,away);
    if (!away) {
      std::fill(out.begin(),out.end(),0x5a);
      ASSERT_NO_FATAL_FAILURE(render(src,cull,b,&donor,out,culled));
      ASSERT_NO_FATAL_FAILURE(same_output(oracle,out));
      print_sample("cull",-1,d,culled);
      ASSERT_LE(culled.draws*patched.attempts,patched.draws*culled.attempts);
      ASSERT_LE(culled.triangles*patched.attempts,patched.triangles*culled.attempts);
    }
    const auto repair_b=repair.hints,cull_b=cull.hints;
    if (!timed && !away) {
      ASSERT_GT(d.x1-d.x0,1u);
      Route poison(Arm::Poison,d,mutation);
      ASSERT_NO_FATAL_FAILURE(poison.setup(dev));
      Donor bad=donor;
      for (U y=d.y0;y<d.y1;++y) for (U x=d.x0;x<d.x1;++x) {
        const U i=y*W+x;
        bad.rgb[3*i]^=255;
        if (bad.rgb[3*i]==oracle[4*i]) bad.rgb[3*i]^=1;
      }
      std::fill(out.begin(),out.end(),0x5a);
      ASSERT_NO_FATAL_FAILURE(render(src,poison,b,&bad,out,patched,true));
      std::cout<<"edit poison retry attempts="<<patched.attempts<<'\n';
      ASSERT_NO_FATAL_FAILURE(witness(oracle,out,bad,d,mutation));
      ASSERT_NO_FATAL_FAILURE(same_output(oracle,out));
      if (target==0.) {
        // Remove the sphere from view. No new footprint: using only the
        // new box would send the untouched donor and leave a ghost.
        auto gone=make(workload,1.f,true,true);
        auto g=proof(src.prepare_data(gone,today));
        ASSERT_TRUE(g && g->bounds.empty());
        ASSERT_EQ(damage(donor.proof,g),d);
        Bytes expect(out.size());
        Sample extra;
        ASSERT_NO_FATAL_FAILURE(render(src,clean,gone,nullptr,expect,extra));
        ASSERT_NO_FATAL_FAILURE(render(src,repair,gone,&donor,out,extra));
        ASSERT_NO_FATAL_FAILURE(same_output(expect,out));
        ASSERT_TRUE(pack(expect)!=donor.rgb);
      }
    }
    if (!timed) continue;

    Blocks overhead,first,trained;
    ASSERT_NO_FATAL_FAILURE(balanced(src,d,a,original,nullptr,today,today_a,today,today_a,"seed_rgb",overhead));
    ASSERT_NO_FATAL_FAILURE(balanced(src,d,b,oracle,&donor,today,today_a,path,away?today_a:repair_a,
                                     "repair_first",first));
    ASSERT_NO_FATAL_FAILURE(balanced(src,d,b,oracle,&donor,today,today_b,path,away?today_b:repair_b,
                                     "repair_trained",trained));
    decision(d,"repair",overhead,first,trained);
    if (!away) {
      ASSERT_NO_FATAL_FAILURE(balanced(src,d,b,oracle,&donor,today,today_a,cull,cull_a,"cull_first",first));
      ASSERT_NO_FATAL_FAILURE(balanced(src,d,b,oracle,&donor,today,today_b,cull,cull_b,"cull_trained",trained));
      decision(d,"cull",overhead,first,trained);
    }
  }
}
TEST(EditDelivery, Software) {
  ASSERT_TRUE(software);
  ASSERT_EQ(std::getenv("PALLADION_VIEW_TIMING"),nullptr);
  Mutation mutation=Mutation::None;
  if (const char* arg=std::getenv("PALLADION_EDIT_MUTATION")) {
    const std::string_view mode(arg);
    if (mode=="donor") mutation=Mutation::Donor;
    else if (mode=="poison") mutation=Mutation::Poison;
    else { ASSERT_EQ(mode,"none"); }
  }
  auto options=tk::options();
  options.reclaimThread=false;
  options.submissionTiming=false;
  PLD_GPU_OPEN(d,options);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(experiment(*d,false,mutation));
  EXPECT_TRUE(tk::noErrors(*d));
}
TEST(EditDelivery, Validate) {
  ASSERT_FALSE(software);
  auto options=tk::options();
  options.reclaimThread=false;
  PLD_GPU_OPEN(d,options);
  ASSERT_EQ(d->facts().executor,gpu::Executor::Hardware);
  ASSERT_TRUE(d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(experiment(*d,false));
  EXPECT_TRUE(tk::noErrors(*d));
}
TEST(EditDelivery, Pairs) {
  ASSERT_FALSE(software);
  ASSERT_NE(std::getenv("PALLADION_VIEW_TIMING"),nullptr);
  auto options=tk::options();
  options.reclaimThread=false;
  options.submissionTiming=true;
  PLD_GPU_OPEN(d,options);
  ASSERT_EQ(d->facts().executor,gpu::Executor::Hardware);
  ASSERT_FALSE(d->validationState().api || d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(experiment(*d,true));
  EXPECT_TRUE(tk::noErrors(*d));
}
} // namespace edit
} // namespace
} // namespace palladion::render::view3d
