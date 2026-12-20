// A complete 176x296 graph, with four intentionally larger private raster targets.
// This arm is only for the certified geometry window; no sub-frustum camera.
namespace window {
using narrow::require;
using Bytes = std::uint64_t;
using Report = std::array<U,26>;
using orbit_patch::Request;
constexpr auto rect=orbit::area;
constexpr char suffix[]=".window.1920x1080.1296.632.176.296";
static_assert(rect.x==1296 && rect.y==632 && rect.width==176 && rect.height==296);

// INSERT_PINNED_SIZER

Request local(Request q) {
  require(q.width==width && q.height==height &&
          q.box==orbit_patch::Box{rect.x,rect.y,rect.width,rect.height});
  return {rect.width,rect.height,{0,0,rect.width,rect.height},q.linear};
}

// Keep the old render estimates for the full-sized target clears. Actual
// link, edge, queue, row and resolve sizes follow the local raster.
void adapt(Implementation& item) {
  const bool metal=item.classes.at(0)==gpu::DeviceClass::AppleTile;
  auto& x=item.exec;
  require(x.modules.size()==9 && x.pipelines.size()==10);
  namespace sh=window_shader;
  x.modules[1]=metal ? sh::view_requested_build_metal() : sh::view_requested_build();
  x.modules[2]=metal ? sh::view_requested_card_build_metal() : sh::view_requested_card_build();
  x.modules[3]=sh::view_shallow();
  x.modules[5]=sh::view_tail_32();
  x.modules[6]=sh::view_tail_128();
  x.modules[7]=sh::view_tail_512();
  x.modules[8]=sh::view_tail_4096();
  for (U i=1; i<x.pipelines.size(); ++i)
    std::visit([&](auto& p) { p.module=x.modules[i==9 ? 3 : i]; },x.pipelines[i]);
  x.plan=[normal=x.plan](std::span<const NodeShape> nodes,const PlanContext& pc) {
    auto f=normal(nodes,pc);
    for (auto& p : f.passes) if (p.kind==gpu::PassKind::Render) {
      auto& term=p.cost.value().counts.at(0);
      require(term.name=="pixels");
      term.name="parent pixels";
    }
    return f;
  };
  x.sizes=[metal](const SizeContext& c) {
    require(c.width==rect.width && c.height==rect.height);
    auto s=sizes(c,metal);
    if (!s.error.empty()) return s;
    s.extents.resize(c.fragment.slots.size());
    for (U i=0; i<c.fragment.slots.size(); ++i)
      if (c.fragment.slots[i].kind==gpu::SlotKind::Texture) s.extents[i]={width,height};
    s.counts.push_back({"parent pixels",A(width)*height,width});
    return s;
  };
  x.cpu=[normal=x.cpu](const CpuContext& c) {
    normal(c);
    // Preserve the normal path's limited-dispatch stride (size.z) and
    // light count (band.y). No read from potentially write-combined memory.
    const auto step=c.stream[0];
    if (step.empty()) return;
    require(step.size()>=sizeof(StepUniforms));
    auto put=[&](A off,U n) { std::memcpy(step.data()+off,&n,sizeof n); };
    put(offsetof(StepUniforms,size)+3*sizeof(U),rect.width);
    put(offsetof(StepUniforms,band),rect.height);
    put(offsetof(StepUniforms,band)+2*sizeof(U),rect.x);
    put(offsetof(StepUniforms,band)+3*sizeof(U),rect.y);
  };
}

void install(Registry& r,const orbit::Description& source) {
  Registry base=r;
  orbit::install(base,ViewStorage::Recyclable,CountLinks::Requested,orbit::Arm::Strips,source);
  for (const auto& ptr : base.implementations()) {
    if (ptr->kind!="engine.view3d") continue;
    auto item=*ptr;
    item.id+=suffix;
    adapt(item);
    narrow::add(r,item);
  }
}
}  // namespace window
