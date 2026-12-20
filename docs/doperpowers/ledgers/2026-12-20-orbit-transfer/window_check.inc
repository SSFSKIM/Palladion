// Guard the two competing failure modes: reducing the raster attachment
// changes coverage, retaining full products just hides work from readback.
namespace window {
void check(const Instance& inst, const Plan& plan, orbit_patch::Request q, bool inspect_step=false) {
  const auto& u=inst.units.at(0);
  const auto b=q.box;
  const A n=q.pixels();
  U run=0, outputs=0, heads=0, picture=0;
  A compose=0, resolve=0;
  for (U i=0; i<u.slots.size(); ++i) {
    const auto& site=u.slots[i];
    const auto& slot=u.graph.slots.at(i);
    if (site.role==SlotSite::Role::Product) {
      if (slot.kind==gpu::SlotKind::Texture) {
        narrow::require(slot.texture.width==b.w && slot.texture.height==b.h);
        const auto& form=plan.products.at(site.index).form;
        if (form==kY10) ++outputs;
        if (form==regions::kPicture) ++picture;
      }
    } else if (inst.works.at(site.index).node==plan.picture &&
               inst.works.at(site.index).fragment->slots.at(site.component).role=="runs") {
      narrow::require(slot.bytes==64*n);
      ++run;
    }
  }
  for (const auto& j : u.judged) {
    const auto& w=inst.works.at(j.work);
    narrow::require(w.width==b.w && w.height==b.h);
    A tickets=0;
    for (U k=0; k<4; ++k) tickets+=w.sizes.counts.at(k).total;
    U targets=0;
    for (U t=0; t<w.fragment->slots.size(); ++t) {
      const auto& slot=w.fragment->slots[t];
      if (slot.kind==gpu::SlotKind::Texture) {
        const auto ext=w.sizes.extents.at(t);
        narrow::require(ext[0]==q.width && ext[1]==q.height && slot.samples==4);
        ++targets;
      } else if (slot.role=="heads") {
        narrow::require(w.sizes.slots.at(t)==4*(std::max<A>(2*n,20480)+2*tickets));
        ++heads;
      }
    }
    narrow::require(targets==4);
    if (inspect_step) {
      // Trace only. Run the real upload callback with only the step
      // stream requested. The camera, lights and full raster must
      // survive unchanged even though list dimensions have shrunk.
      std::array<std::byte,sizeof(StepUniforms)> bytes{};
      std::vector<std::span<std::byte>> stream(w.fragment->slots.size());
      stream.at(0)=std::span(bytes);
      w.exec->cpu({w.nodes,w.sizes,stream,w.frame});
      const auto& parent=regions::FrameContext::from(w.frame);
      const auto step=w.nodes.front()->params.at(2).u;
      auto expected=parent.producers.view->view3d.steps.at(step);
      narrow::require(expected.size[0]==q.width && expected.size[1]==q.height);
      const U limit=U(w.sizes.counts.at(4).total);
      if (limit<(q.width+7)/8 || limit<q.height) expected.size[2]=limit;
      expected.size[3]=176;
      expected.band[0]=296;
      expected.band[2]=1296;
      expected.band[3]=632;
      narrow::require(!std::memcmp(&expected,bytes.data(),sizeof expected));
    }
  }
  for (const auto& p : u.passes) {
    if (p.kind!=PassSite::Kind::Work) continue;
    const auto& w=inst.works.at(p.work);
    const auto& name=w.fragment->passes.at(p.tmpl).name;
    if (name=="resolve") {
      narrow::require(p.chunk.end<=b.h && p.chunk.begin<p.chunk.end);
      resolve+=A(w.width)*(p.chunk.end-p.chunk.begin);
    }
    if (name.starts_with("compose.")) compose+=A(p.region.width)*p.region.height;
  }
  narrow::require(outputs==4 && picture==1 && run==1 && heads==steps);
  narrow::require(compose==steps*n && resolve==steps*n);
  std::cout << "window resolve_pixels=" << resolve << " compose_pixels=" << compose
            << " run_B=" << 64*n << " full_msaa=" << q.width << "x" << q.height << '\n';
}
}  // namespace window
