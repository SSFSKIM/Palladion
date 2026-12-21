#pragma once
// Post-seal. Every call compares the actual emitted outline with the
// linked stock stroke_draw, including non-hit and fallback branches.
namespace palladion::pq::cubic {
inline void controls() {
  auto check=[](bool ok){if (!ok) throw std::runtime_error("stroke replay control");};
  Tape tape;
  StrokeStyle style{3,Cap::Round,Join::Round,4};
  constexpr float tol=render::tier0::kFlattenTolerance;
  Path leaf;
  leaf.move_to({0,0}).cubic_to({6,1},{15,10},{20,10});
  auto placed=[&](Affine m) {
    auto p=leaf.points();
    for (auto& q:p) q=m.apply(q);
    return Path::from(leaf.verbs(),p);
  };
  const auto shifted=placed(Affine::translate(512.5f,320.25f));
  auto a=audited(tape,leaf,{},leaf,style,tol);
  auto b=audited(tape,leaf,{},shifted,style,tol);
  check(tape.bill.hits==1 && tape.bill.replayed>1 && tape.bill.avoided_nodes>0 &&
        a.points().size()==b.points().size() && a.points().front()!=b.points().front());

  // A translation of the same object can change a rounded device leg.
  // Change one control by one ULP, still inside the admitted lattice.
  auto p=shifted.points();
  p[1].x=std::nextafter(p[1].x,600.f);
  audited(tape,leaf,{},Path::from(leaf.verbs(),p),style,tol);
  audited(tape,leaf,{},shifted,style,tol/2);
  style.width=4;
  audited(tape,leaf,{},shifted,style,tol);
  check(tape.bill.hits==1);
  style.width=3;
  // Nonlinear work and final narrowing must see today's geometry.
  // Style downstream of centre sampling is intentionally not cached.
  style.cap=Cap::Square;
  audited(tape,leaf,{},placed(Affine::translate(-100,70)),style,tol);
  check(tape.bill.hits==2);

  // A cusp and a very near reversal. Only the second needs deep
  // subdivision; neither may publish a plan.
  Path cusp,bend;
  cusp.move_to({64,64}).cubic_to({100,64},{100,64},{64,64});
  bend.move_to({64,64}).cubic_to({100,64},{100,64+1.f/256},{64,64+1.f/256});
  for (int i=0;i<2;++i) {
    audited(tape,cusp,{},cusp,style,tol);
    audited(tape,bend,{},bend,style,tol);
  }
  check(tape.bill.cusps>=2 && tape.bill.deep>=2 && tape.bill.hits==2);
  audited(tape,leaf,{},placed(Affine::translate(4096,0)),style,tol);
  audited(tape,leaf,{},placed(Affine::translate(0x1p-20f,0)),style,tol);
  check(tape.bill.domain>=2);

  // Coincident in scene units, mismatched in device units. Moving
  // across a 24.8 boundary changes the last-handle and seam decisions.
  Path seam;
  seam.move_to({0,0}).cubic_to({6,1},{0x1p-10f,0},{0x1p-12f,0});
  for (float dx:{0.f,3.f/2048,1.f/512}) {
    auto q=seam.points();
    for (auto& v:q) v.x+=dx;
    audited(tape,seam,Affine::scale(0x1p-11f),Path::from(seam.verbs(),q),style,tol);
  }
  // The audit must reject a single changed bit, even at numerical zero.
  auto changed=leaf.points();
  changed[0].x=-0.f;
  bool refused=false;
  try { requireSame(leaf,Path::from(leaf.verbs(),changed)); }
  catch (const std::runtime_error&) { refused=true; }
  check(refused);
  std::cout<<"strokeReplayControls translated=1 changed_leg=1 width=1 tolerance=1 cusp=1"
             " deep=1 domain=1 seam=1 signed_zero=1 exact=1\n";
}
} // namespace palladion::pq::cubic
