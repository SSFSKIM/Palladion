// In the anonymous namespace of the generated 1080p test driver, after fixture().
// The regular encoder and full readback remain independent from these callbacks.
namespace narrow {
using orbit_patch::Request;
constexpr char ids[] = "orbit.rect.opening.v1";
constexpr char rgba[] = "orbit.rect.rgba.v1";
constexpr char audit[] = "orbit.rect.rgba-linear.v1";
const char* color(Request r) { return r.linear ? audit : rgba; }
using Layout = std::vector<std::vector<A>>;
struct Push {
  A dst, donor, donor_ids;
  U x, y, w, h, first, rows, frame_width, flags;
  A picture, view_ids, overlay_ids, replay_ids;
};
using Block = transfer_shader::push::orbit_transfer::g;
static_assert(sizeof(Push) == Block::size && sizeof(Push) == 88);
static_assert(offsetof(Push, first) == Block::offset::firstRow);
static_assert(offsetof(Push, picture) == Block::offset::picture);
static_assert(offsetof(Push, replay_ids) == Block::offset::replayIds);
enum class Op { Color, Pick, Donor };

void require(bool ok) {
  if (!ok) throw std::logic_error("orbit transfer layout, binding or lifetime mismatch");
}

void price(PassTemplate& p, const PlanContext& pc, bool donor) {
  // Provisional: charge the original control's full encode slope even
  // on the pick-only gather. No discount for padded dispatches.
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  const auto pixel = Cost::Fs::fs(donor ? 800'000 : apple ? 1'000'000 : 24'000'000);
  p.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull), {},
                {{"transfer pixels",pixel}}};
  p.cut = CutAxis{"transfer rows",1,std::nullopt};
}
void measure(const SizeContext& c, Sizes& s, Request r, Op op) {
  const bool replay = op==Op::Donor;
  const U w = replay ? r.width : r.box.w, h = replay ? r.height : r.box.h;
  const A limit = op==Op::Color ? r.color() : replay ? 4*r.plane() : r.plane();
  if (c.width!=r.width || c.height!=r.height || (c.slot_bytes_limit && limit>c.slot_bytes_limit) ||
      (c.dispatch_limit && (std::max(w,h)+7)/8>c.dispatch_limit))
    s.error = "orbit transfer requires one contiguous output and legal group counts";
  s.counts.push_back({"transfer rows",h,1});
  s.counts.push_back({"transfer pixels",A(w)*h,w});
}

void dispatch(RecordContext& c, Request r, Op op, U pipeline) {
  require(c.width==r.width && c.height==r.height && c.pipelines.size()>pipeline);
  require(c.chunk.begin<c.chunk.end && c.chunk.end<=(op==Op::Donor ? r.height : r.box.h));
  for (U j=0; j<c.uses.size(); ++j) {
    if (op==Op::Pick && j==1 && c.uses[j].empty()) continue;
    require(c.uses[j].size()==1);
  }
  if (op==Op::Color) require(c.uses.size()==2 && c.sizes.output_bytes.at(0).at(0)==r.color());
  if (op==Op::Pick) require(c.uses.size()==3 && c.sizes.output_bytes.at(1).at(0)==r.plane());
  if (op==Op::Donor) require(c.uses.size()==2 || c.uses.size()==4);
  auto* e = c.open();
  if (!e) return;
  auto addr=[&](U i) { return e->address(c.uses[i][0]); };
  auto handle=[&](U i) { return e->handle(c.uses[i][0]); };
  const auto [x,y,w,h]=r.box;
  Push p{0,0,0,x,y,w,h,U(c.chunk.begin),U(c.chunk.end-c.chunk.begin),r.width,U(r.linear),0,0,0,0};
  if (op==Op::Color) {
    p.picture=handle(0);
    p.dst=addr(1);
  } else if (op==Op::Pick) {
    p.view_ids=handle(0);
    const auto& desc=*regions::FrameContext::from(c.frame).description;
    require(c.uses[1].empty()==desc.overlay.at(0)->draws.empty());
    if (!c.uses[1].empty()) {
      p.flags |= 2;
      p.overlay_ids=handle(1);
    }
    p.dst=addr(2);
  } else {
    const bool opening=c.uses.size()==4;
    p.donor=addr(0);
    p.dst=addr(opening ? 2 : 1);
    if (opening) {
      p.flags |= 2;
      p.donor_ids=addr(1);
      p.replay_ids=handle(3);
    }
  }
  e->dispatch(c.pipelines[pipeline],&p,sizeof p,((op==Op::Donor ? r.width : w)+7)/8,(p.rows+7)/8);
  e->end();
}

void add(Registry& r, const Implementation& item) {
  std::string error;
  if (!r.add_implementation(item,&error)) throw std::logic_error(error);
  for (auto cls : item.classes)
    if (!r.prefer(item.kind,cls,{item.id},&error)) throw std::logic_error(error);
}

// Move exactly the three opening ID uses to their own bounded gather.
// Composition retains its original pass indices, pipeline and shutter order.
// Neither the CPU nor the graph binds a dense composite Readback ID buffer.
Implementation composite(const Implementation& base, Request r, const std::string& suffix) {
  auto copy=base;
  require(copy.group.empty() && copy.forms.ids==regions::kPicking && !copy.exec.outputs);
  copy.forms.ids=ids;
  copy.id+=suffix;
  auto& x=copy.exec;
  x.regional=false;  // a compact ID product is not a whole-extent band
  const auto shader=transfer_shader::orbit_transfer();
  x.modules.push_back(shader);
  const U ix=U(x.pipelines.size());
  x.pipelines.push_back(gpu::ComputePipelineDesc{shader,"csPick","orbit.pick"});
  x.outputs=[r](const SizeContext&) -> Layout { return {{},{r.plane()}}; };
  x.plan=[normal=base.exec.plan](std::span<const NodeShape> nodes,const PlanContext& pc) {
    auto f=normal(nodes,pc);
    require(pc.shutter_steps==steps && f.passes.size()==steps);
    if (!nodes.front().ids) return f;  // also possible on a retry carrying IDs
    auto& u=f.passes.front().uses;
    require(u.size()==11 && u[8].slot==SlotRef::input(0,0,0,Port::Ids) &&
            u[9].slot==SlotRef::input(1,0,0,Port::Ids) && u[10].slot==SlotRef::output(Port::Ids));
    PassTemplate pick;
    pick.name="orbit.pick";
    pick.uses.assign(u.begin()+8,u.end());
    u.resize(8);
    price(pick,pc,false);
    f.passes.push_back(std::move(pick));
    return f;
  };
  x.sizes=[normal=base.exec.sizes,r](const SizeContext& c) {
    // The window's projection still uses the parent FrameContext. Only
    // allocate full runs over the graph grid. Whole uses neither the
    // optional active-tile table nor a single-run specialization.
    auto size_fold=[&](SizeContext sc) {
      const auto& parent=regions::FrameContext::from(c.frame);
      if (parent.width()==c.width && parent.height()==c.height) return normal(sc);
      require(!parent.local() && !parent.single_run() && c.width==r.width && c.height==r.height);
      auto settings=parent.settings;
      settings.output_width=r.width;
      settings.output_height=r.height;
      const regions::CompositeFrame local(*parent.description,settings);
      require(local.view()==parent.view() && local.steps()==parent.steps());
      sc.frame=&local;
      return normal(sc);
    };
    if (c.fragment.passes.size()==steps) return size_fold(c);
    // The stock sizer checks pass count == shutter steps. Give it the
    // original declarations so all of its binding and size checks run.
    auto f=c.fragment;
    require(f.passes.size()==steps+1 && f.passes.back().name=="orbit.pick");
    auto& u=f.passes.front().uses;
    const auto& extra=f.passes.back().uses;
    u.insert(u.end(),extra.begin(),extra.end());
    f.passes.pop_back();
    auto s=size_fold({c.nodes,f,c.width,c.height,c.slot_bytes_limit,c.dispatch_limit,
                   c.learned,c.frame,c.dispatch_bound_ps,c.demands});
    if (s.error.empty()) measure(c,s,r,Op::Pick);
    return s;
  };
  x.record=[normal=base.exec.record,ix,r](RecordContext& c) {
    if (c.tmpl.name=="orbit.pick") return dispatch(c,r,Op::Pick,ix);
    return normal(c);
  };
  return copy;
}

Implementation terminal(Request r, const std::string& suffix, const scene::FrameDescription& desc,
                        const Overlay& y, bool donor) {
  using enum gpu::Access;
  Implementation i;
  i.kind=donor ? "engine.overlay2d" : output_kind_id(OutputKind::Rgba8);
  i.id=(donor ? "orbit.donor" : "orbit.encode")+suffix;
  i.classes={gpu::DeviceClass::AppleTile,gpu::DeviceClass::VulkanCore};
  if (donor) i.forms={regions::kOverlay,kIds,{}};
  else i.forms={color(r),"",{{regions::kPicture}}};
  auto& x=i.exec;
  const auto shader=transfer_shader::orbit_transfer();
  x.modules={shader};
  x.pipelines={gpu::ComputePipelineDesc{shader,donor ? "csDonor" : "csColor",i.id}};
  if (!donor) x.outputs=[r](const SizeContext&) -> Layout { return {{r.color()},{}}; };
  x.plan=[donor](std::span<const NodeShape> nodes,const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name=donor ? "orbit.replay" : "orbit.pack";
    price(p,pc,donor);
    const auto stage=gpu::kStageCompute;
    if (donor) {
      f.cpu=true;
      f.slots={{"Y5.rect",gpu::SlotKind::Bytes,gpu::Memory::Stream}};
      p.uses.push_back({SlotRef::own(0),Read,stage});
      if (nodes.front().ids) {
        f.slots.push_back({"id.rect",gpu::SlotKind::Bytes,gpu::Memory::Stream});
        p.uses.push_back({SlotRef::own(1),Read,stage});
      }
    } else {
      require(!nodes.front().ids);
      p.uses.push_back({SlotRef::input(0),Read,stage});
    }
    p.uses.push_back({SlotRef::output(),Write,stage});
    if (nodes.front().ids) p.uses.push_back({SlotRef::output(Port::Ids),Write,stage});
    f.passes.push_back(p);
    return f;
  };
  x.sizes=[r,donor](const SizeContext& c) {
    Sizes s;
    if (donor) {
      s.slots={4*r.plane()};
      if (c.fragment.slots.size()==2) s.slots.push_back(r.plane());
    }
    measure(c,s,r,donor ? Op::Donor : Op::Color);
    return s;
  };
  if (donor) x.cpu=[r,&desc,&y](const CpuContext& c) {
    const auto key=c.nodes.front()->params[0].hash;
    for (U k=0; k<desc.overlay.size(); ++k) {
      if (desc.overlay[k]->hash!=key) continue;
      require(y.records.size()==A(steps)*4*r.pixels() && y.ids.size()==r.pixels());
      std::memcpy(c.stream[0].data(),y.records.data()+A(k)*4*r.pixels(),4*r.plane());
      if (c.stream.size()==2) {
        if (!k) std::memcpy(c.stream[1].data(),y.ids.data(),r.plane());
        else std::memset(c.stream[1].data(),0xff,r.plane());
      }
      return;
    }
    throw std::logic_error("missing compact overlay step");
  };
  x.record=[r,donor](RecordContext& c) { dispatch(c,r,donor ? Op::Donor : Op::Color,0); };
  return i;
}

void install(Registry& r, Request q, const scene::FrameDescription& desc, const Overlay& y) {
  const bool clear=desc.overlay.size()==1 && desc.overlay.front()->draws.empty();
  const bool window=q.width==176 && q.height==296 && q.box==orbit_patch::Box{0,0,176,296};
  require(q.valid() && (window || (q.width==width && q.height==height)) && (clear || desc.overlay.size()==steps));
  if (clear) require(y.records.empty() && y.ids.empty() &&
                     (window || q.box==orbit_patch::Box{1296,632,176,296}));
  const auto b=q.box;
  const auto suffix=std::string(window ? ".window.1920x1080.1296.632" : "")+(clear ? ".clear" : ".donor")+(q.linear ? ".audit." : ".lean.")+std::to_string(b.x)+"."+
                    std::to_string(b.y)+"."+std::to_string(b.w)+"."+std::to_string(b.h);
  Registry base=r;
  regions::register_composite(base);
  for (const char* name : {regions::kOverlay,regions::kPicture})
    require(base.form(name) && r.add_form(*base.form(name)));
  Component root;
  root.name="tight";
  root.kind=gpu::SlotKind::Bytes;
  root.memory=gpu::Memory::Readback;
  root.record_bytes=4;
  require(r.add_form({ids,{root},"exact"}));
  require(r.add_form({color(q),{root},"exact"}));
  const auto* item=base.implementation("engine.composite","motion.composite");
  require(item!=nullptr);
  add(r,composite(*item,q,suffix));
  add(r,terminal(q,suffix,desc,y,true));
  add(r,terminal(q,suffix,desc,y,false));
}

// Inspect the actual instantiated slots, not the requested byte lengths.
// Roots in this Keep-only graph are kept by the frame, so the consumer
// must finish using each mapped span in its last writer's segment hook.
void layout(const Unit& u, const Plan& plan, Request q, bool carry) {
  A reports=0, products=0;
  U colors=0, openings=0;
  for (U i=0; i<u.slots.size(); ++i) {
    const auto& site=u.slots[i];
    const auto& d=u.graph.slots[i];
    if (d.kind!=gpu::SlotKind::Bytes || d.memory!=gpu::Memory::Readback) continue;
    require(d.own==gpu::Ownership::FrameLocal);
    if (site.role==SlotSite::Role::Own) {
      require(d.bytes==26*sizeof(U));
      reports+=d.bytes;
      continue;
    }
    const auto& product=plan.products.at(site.index);
    require(product.root && d.kept && !site.shadow && site.parts==1 && site.part==0 && site.component==0);
    const bool picking=product.form==ids;
    require(picking || product.form==color(q));
    require(d.bytes==(picking ? q.plane() : q.color()));
    require(d.carried==(picking && carry));
    if (!d.carried) require(site.last_segment>=0 && U(site.last_segment)<u.graph.segments.size());
    ++(picking ? openings : colors);
    products+=d.bytes;
  }
  require(colors==1 && openings==1 && products==q.roots());
  std::cout << "orbit transfer roots=" << products << " reports=" << reports
            << " readback_reservation=" << u.reservation.readback << " carry=" << carry << '\n';
}
}  // namespace narrow
