// Independent evidence for first-use admission. Included in the rolling
// receiver TU so the gate follows the same wide, late-fragment path.
namespace {
using namespace shutter;

// Stock row admission is floor of the transformed control hull, not a
// test for nonzero area. A horizontal edge AT zero can still classify.
int eager_row(const curve::Path& outline,const curve::Affine& m={}) {
  curve::Bounds bb;
  for (auto p:outline.points()) {
    const auto q=m.apply(p);
    bb.add(q.x,q.y);
  }
  if (bb.empty() || bb.y1<0 || bb.y0>=height) return -1;
  return int(std::floor(std::max(0.f,bb.y0)/4));
}

// Check the complete, already stroked contours. Pieces get ±0.01 px
// in the stock sweep; being outside the sampled rectangle isn't enough.
bool side_clear(const Draw& draw) {
  curve::Bounds bb;
  for (auto p:draw.path->points()) {
    const auto q=draw.transform.apply(p);
    bb.add(q.x,q.y);
  }
  return !bb.empty() && (bb.x1<-.02f || bb.x0>=width+.02f);
}

TEST(GateReach, OutlineBeforeCoverage) {
  using namespace curve;
  const StrokeStyle round{4,Cap::Round,Join::Round,4};
  auto probe=[](const Path& path,Affine px,StrokeStyle style,Affine scene={}) {
    std::vector<Point> points;
    for (auto p:path.points()) points.push_back(px.apply(p));
    const auto device=Path::from(path.verbs(),points);
    const auto stock=stroke_draw(path,scene,device,style,kFlattenTolerance);
    const auto actual=eager_row(stock), scheduled=stroke_row(path,px,style);
    if (actual>=0 && scheduled!=-2) {
      EXPECT_GE(scheduled,0);
      EXPECT_LE(scheduled,actual);
    }
    return std::pair{actual,scheduled};
  };
  Path horizontal;
  horizontal.move_to({-20,0}).line_to({20,0});
  auto at=[&](float y) { return probe(horizontal,Affine::translate(80,y),round); };
  EXPECT_EQ(at(-2).first,0); // exactly tangent, no positive area required
  EXPECT_EQ(at(-2).second,0);
  EXPECT_EQ(at(-2.25f).second,0); // conservative one-pixel guard
  EXPECT_EQ(at(float(height)+2.25f).second,int(rows-1));
  EXPECT_EQ(at(-20).second,-1);
  EXPECT_EQ(at(float(height)+20).second,-1);
  // The lower endpoint's round cap is the only part inside the viewport.
  Path cap;
  cap.move_to({0,-12}).line_to({0,-1.5f});
  const auto tip=probe(cap,Affine::translate(16,0),round);
  EXPECT_EQ(tip.first,0);
  EXPECT_EQ(tip.second,0);

  // Half a width cannot bound either a diagonal square cap or an
  // acute miter. The eager outline actually enters row zero in both.
  Path diagonal,corner;
  diagonal.move_to({-16,-21}).line_to({0,-5});
  corner.move_to({-3,-28}).line_to({0,-6}).line_to({3,-28});
  const auto square=probe(diagonal,Affine::translate(20,0),{8,Cap::Square,Join::Round,4});
  const auto spike=probe(corner,Affine::translate(40,0),{4,Cap::Round,Join::Miter,10});
  EXPECT_EQ(square.first,0);
  EXPECT_EQ(spike.first,0);
  EXPECT_EQ(square.second,-2);
  EXPECT_EQ(spike.second,-2);
  EXPECT_EQ(probe(horizontal,{}, {257,Cap::Round,Join::Round,4}).second,-2);
  EXPECT_EQ(probe(horizontal,Affine::translate(70000,0),round).second,-2);

  // A dot, a reversal, a curve with offscreen endpoints, and a seam
  // closed in scene space even though placement moves the endpoints.
  Path dot,back,arch,seam;
  dot.move_to({0,0}).line_to({0,0});
  back.move_to({0,-10}).line_to({0,0}).line_to({0,-10});
  arch.move_to({-8,-6}).cubic_to({-8,7},{8,7},{8,-6});
  seam.move_to({0,0}).line_to({6,2}).line_to({0,.25f});
  for (const auto* p:{&dot,&back,&arch,&seam}) {
    for (float y:{-1.f,4.f,6.f,539.99f,1079.99f,1081.f}) {
      const auto [actual,scheduled]=probe(*p,{-2,.125f,.75f,1,200,y},round,Affine::scale(1e-6f));
      EXPECT_NE(scheduled,-2);
      if (y==539.99f) EXPECT_GE(actual,0);
    }
  }
}

TEST(GateReach, BoundedMiter) {
  using namespace curve;
  const StrokeStyle pen{4,Cap::Butt,Join::Miter,10};
  auto wedge=[](float h) {
    Path p;
    p.move_to({-1,-h}).line_to({0,0}).line_to({1,-h});
    return p;
  };
  auto probe=[](const Path& path,Affine px,StrokeStyle style) {
    std::vector<Point> points;
    for (auto p:path.points()) points.push_back(px.apply(p));
    const auto device=Path::from(path.verbs(),points);
    const auto actual=stroke_draw(path,{},device,style,kFlattenTolerance);
    const int row=eager_row(actual);
    const int scheduled=stroke_row(path,px,style);
    EXPECT_NE(scheduled,-2);
    if (row>=0) {
      EXPECT_GE(scheduled,0);
      EXPECT_LE(scheduled,row);
    }
    return row;
  };
  // The stock tip reaches r*sqrt(1+h*h) at this symmetric turn.
  // At h=9.9 it is the only part reaching the viewport. At h=10
  // a limit of ten bevels it away; never assume a limit forces a tip.
  const auto above=Affine::translate(300,-18);
  EXPECT_EQ(probe(wedge(9.9f),above,pen),0);
  EXPECT_EQ(probe(wedge(10),above,pen),-1);
  EXPECT_EQ(stroke_row(wedge(9.9f),Affine::translate(300,-24),pen),-1);
  const auto apex=wedge(9.9f);
  for (float limit:{.99f,10.01f,std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::quiet_NaN()}) {
    auto unsupported=pen;
    unsupported.miter_limit=limit;
    EXPECT_EQ(stroke_row(apex,above,unsupported),-2);
  }
  // An interior smooth join, exact stationary cubic at t=1/2,
  // and a closed reversal. Check reach against stroke_draw itself,
  // including a reflection and the lower supported limit.
  Path smooth,cusp,back;
  smooth.move_to({-10,-8}).cubic_to({-6,-8},{-4,0},{0,0})
        .cubic_to({4,.0002f},{6,-8},{10,-8});
  cusp.move_to({0,0}).cubic_to({18,20},{-12,20},{30,0});
  back.move_to({-5,0}).line_to({5,0}).close();
  for (const auto* path:{&smooth,&cusp,&back}) {
    for (float limit:{1.f,4.f,10.f}) {
      auto style=pen;
      style.miter_limit=limit;
      EXPECT_GE(probe(*path,{-1,0,0,1,200,443.75f},style),0);
      probe(*path,Affine::translate(220,-1.5f),style);
    }
  }
}

// Compare the complete ordered stream, even under a later opaque reset.
// Header offsets are relative to different storage; compact paint ranks
// can also differ. The opening tag is the original ordinal plus one.
struct StockRows {
  std::array<StripBuffer,steps> stock;
  size_t bytes=0, hits=0, words=0;
  StockRows(const Frame& f,ThreadPool& pool) {
    StripBuilder builder(pool);
    for (Word k=0;k<steps;++k) {
      auto tagged=f[k];
      for (Word i=0;i<tagged.draws.size();++i) tagged.draws[i].entity=i+1;
      auto& b=stock[k];
      builder.build(tagged,{},b);
      bytes+=sizeof(b)+capacity(b.tiles)+capacity(b.commands)+capacity(b.data)
            +capacity(b.paints)+capacity(b.positions)+capacity(b.simple)+capacity(b.complex);
    }
  }

  void compare(const Band& band) {
    constexpr Word wides=width/64;
    for (Word k=0;k<steps;++k) {
      const auto& ref=stock[k];
      const auto& stream=band.streams[k];
      check(stream.source && stream.source->tiles.size()==4*wides,"invalid gated row");
      const auto& b=*stream.source;
      check(b.sample_bits==ref.sample_bits && b.wide_w==ref.wide_w,"gated sample layout");
      for (Word x=0;x<wides;++x) {
        const auto* a=ref.tiles.data()+4*(band.y*wides+x);
        const auto* h=b.tiles.data()+4*x;
        const Word p=band.y*4*width+x*64;
        if (a[1]!=h[1] || a[3]!=h[3]) mismatch("gated header",p,k);
        for (Word i=0;i<a[1];++i) {
          const Word r=2*(a[0]+i), q=2*(h[0]+i);
          const Word want=ref.commands.at(r), got=b.commands.at(q);
          const auto& paint=ref.paints.at(want>>16);
          if ((want&65535)!=(got&65535) || (got>>16)>=stream.ordinal.size() ||
              paint.entity!=stream.ordinal[got>>16]+1 || paint!=b.paints.at(got>>16))
            mismatch("gated order",p,k);
          ++hits;
          if ((want&15)==kOpFill) continue;
          const Word n=(1+((want>>10)&63)-((want>>4)&63))*((want&15)==kOpMask ? 8 : 2);
          const Word ar=a[2]+ref.commands.at(r+1), bq=h[2]+b.commands.at(q+1);
          for (Word j=0;j<n;++j)
            if (ref.data.at(ar+j)!=b.data.at(bq+j)) mismatch("gated coverage",p,k);
          words+=n;
        }
      }
    }
  }
};

// Deliberately erase the visual evidence of an admission error. A
// zero-area tangent changes Hybrid class below a final opaque fill.
// Also interleave eager and deferred activations out of rank order.
TEST(GateReach, HiddenContactAndMixedActivation) {
  using namespace tier0_test;
  SnapshotScene source{float(width),float(height)};
  for (Word k=0;k<steps;++k) {
    auto& step=source.step();
    auto add=[&](const Outline& o,float x,float y,float pen,
                 S::LineCap cap=S::LineCap::Round,S::LineJoin join=S::LineJoin::Round) -> S::Draw2DT& {
      auto d=inline_draw(o,{.7f,.4f,.2f,1},1,Word(step.draws.size())+10);
      d->transform=affine2f(1,0,0,-1,x-width*.5f,height*.5f-y);
      if (pen>0) {
        d->stroke=std::make_unique<S::StrokeT>();
        d->stroke->width=pen;
        d->stroke->cap=cap;
        d->stroke->join=join;
        d->stroke->miter_limit=10;
      }
      step.draws.push_back(std::move(d));
      return *step.draws.back();
    };
    const auto line=Outline().move(0,0).line(40,0);
    add(line,12,k%2 ? -2.25f : -2.f,4);
    add(line,12,-40,4); // safely outside, keeps its ordinal
    add(Outline().move(8,.25f).line(56,.25f).line(56,6).line(8,6).close(),0,0,0);
    add(Outline().move(-16,-21).line(0,-5),88,0,8,S::LineCap::Square);
    add(Outline().move(-3,-28).line(0,-6).line(3,-28),112,0,4,
        S::LineCap::Round,S::LineJoin::Miter);
    add(line,140,800,1).opacity=0;
    add(Outline().move(0,0).line(0,0),170,800,4).entity=0;
    auto& seam=add(Outline().move(0,0).line(6,2).line(0,.25f),180,795,4);
    seam.scene_map=affine2f(1e-6f,0,0,1e-6f,0,0);
    add(Outline().move(0,0).cubic(2,14,8,13,10,0),178,790,3);
    add(line,200,float(height)+1.75f,4);
    add(Outline().move(-8,-8).line(68,-8).line(68,10).line(-8,10).close(),0,0,0);
    // Whole closed outlines outside the frame may leave. Left-only
    // pieces of a crossing outline may not: they establish winding.
    const auto vertical=Outline().move(0,0).line(0,50);
    add(Outline().move(0,0).line(20,40).line(0,40).line(20,0).close(),-60,680,4);
    add(vertical,width+16,680,4);
    const float gap=k%2 ? 2.25f : 2.005f;
    add(vertical,-gap,680,4);
    add(vertical,width+gap,680,4);
    const auto slab=Outline().move(0,0).line(20,0).line(20,50).line(0,50).close();
    add(slab,.25f,680,0);
    add(slab,width-20.25f,680,0);
    add(Outline().move(-40,0).line(width+40,0),0,460,8);
    // A tip which ordinary half-width rejection would erase, and
    // the very same shape with a bevel forced by the saved limit.
    const auto apex=Outline().move(-1,-9.9f).line(0,0).line(1,-9.9f);
    add(apex,300,-18,4,S::LineCap::Butt,S::LineJoin::Miter);
    add(apex,320,-18,4,S::LineCap::Butt,S::LineJoin::Miter).stroke->miter_limit=4;
    add(Outline().move(-10,-8).cubic(-6,-8,-4,0,0,0).cubic(4,.0002f,6,-8,10,-8),
        400,230,4,S::LineCap::Butt,S::LineJoin::Miter);
    add(Outline().move(0,0).cubic(18,20,-12,20,30,0),460,230,4,
        S::LineCap::Butt,S::LineJoin::Miter);
    // Also retain a bevel in-view: replacing its saved limit by ten
    // would change the emitted stream even with perfect admission.
    add(apex,510,315,4,S::LineCap::Butt,S::LineJoin::Miter).stroke->miter_limit=4;
  }
  Gate gate;
  OverlayLists full;
  {
    const auto bytes=source.pack();
    const auto& snap=*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
    const PathResource paths=[&](const auto& h) { return source.resource(h); };
    ASSERT_TRUE(gate.open(snap,paths));
    overlay_lists(snap,width,height,paths,kFlattenTolerance,full);
  }
  Frame f;
  ASSERT_EQ(full.steps.size(),steps);
  std::move(full.steps.begin(),full.steps.end(),f.begin());
  ASSERT_EQ(gate.labels().size(),f[0].draws.size());
  for (Word i=0;i<gate.labels().size();++i) EXPECT_EQ(gate.labels()[i],f[0].draws[i].entity);
  for (Word k=0;k<steps;++k) {
    EXPECT_EQ(gate.first_row(k,0),0);
    EXPECT_EQ(gate.first_row(k,1),-1);
    EXPECT_EQ(gate.first_row(k,3),-2);
    EXPECT_EQ(gate.first_row(k,4),-2);
    EXPECT_EQ(gate.first_row(k,11),-1);
    EXPECT_EQ(gate.first_row(k,12),-1);
    for (Word i:{13u,14u,17u}) EXPECT_GE(gate.first_row(k,i),0);
    EXPECT_EQ(gate.first_row(k,18),0);
    EXPECT_EQ(gate.first_row(k,19),-1);
    EXPECT_GE(gate.first_row(k,20),0);
    EXPECT_GE(gate.first_row(k,21),0);
    EXPECT_GE(gate.first_row(k,22),0);
  }
  ThreadPool pool(1);
  StockRows evidence(f,pool);
  for (Word k=0;k<steps;++k) {
    const auto& b=evidence.stock[k];
    const auto* tip=b.tiles.data()+4*(300/64);
    ASSERT_GT(tip[1],0u);
    EXPECT_EQ(b.paints.at(b.commands.at(2*tip[0])>>16).entity,19u);
    ASSERT_EQ((b.tiles.at(3)>>8)&1,1-k%2);
    constexpr Word wides=width/64;
    const Word edge=4*(700/4)*wides;
    EXPECT_EQ(b.tiles.at(edge+3)&1,1-k%2);
    EXPECT_EQ((b.tiles.at(edge+4*(wides-1)+3)>>15)&1,1-k%2);
    const auto* mid=b.tiles.data()+4*((460/4)*wides+wides/2);
    ASSERT_GT(mid[1],0u);
    EXPECT_EQ(b.paints.at(b.commands.at(2*mid[0])>>16).entity,18u);
    // Even the tangent has no command at x=32. Only its pre-cull
    // contact explains why the underlying coverage representation flips.
    for (Word i=0;i<b.tiles[1];++i) {
      const Word word=b.commands.at(2*(b.tiles[0]+i));
      if (((word>>4)&63)<=32 && ((word>>10)&63)>=32)
        EXPECT_NE(b.paints.at(word>>16).entity,1u);
    }
  }
  Word next=0;
  const auto work=gate.roll(pool,[&](const Band& b) {
    check(b.y==next && next<rows,"mixed row order");
    evidence.compare(b);
    ++next;
  });
  EXPECT_TRUE(work.accepted);
  EXPECT_EQ(next,rows);
  EXPECT_EQ(gate.cost().side_culled,2*steps);
}
} // namespace

void verify_gate(Gate& gate,const Frame& f,render::tier0::ThreadPool& pool,
                 const shutter::Background& bg,int position,bool held_out) {
  using namespace shutter;
  const auto labels=gate.labels();
  ASSERT_EQ(labels.size(),f[0].draws.size());
  size_t eligible=0, rejected=0, touched=0, early=0, horizontal=0;
  for (Word k=0;k<steps;++k) {
    const auto list=gate.draws(k);
    ASSERT_EQ(list.size(),f[k].draws.size());
    for (Word i=0;i<list.size();++i) {
      const auto& ref=f[k].draws[i];
      if (list[i].entity!=ref.entity || list[i].color!=ref.color || (!k && labels[i]!=ref.entity))
        FAIL()<<"gated metadata k="<<k<<" ordinal="<<i;
      if (!gate.eligible(k,i)) continue;
      ++eligible;
      const int scheduled=gate.first_row(k,i), actual=eager_row(*ref.path,ref.transform);
      const bool side=scheduled==-1 && actual>=0;
      if (scheduled < -1 || scheduled>=int(rows) || (side && !side_clear(ref)) ||
          (actual>=0 && scheduled>actual))
        FAIL()<<"unsafe stroke k="<<k<<" ordinal="<<i<<" scheduled="<<scheduled<<" actual="<<actual;
      rejected+=scheduled<0;
      horizontal+=side;
      if (actual>=0 && !side) {
        ++touched;
        early+=actual-scheduled;
      }
    }
  }
  Truth truth;
  Result stock;
  truth.build(f,pool,stock,bg,steps);
  StockRows evidence(f,pool);
  Cost receiver;
  Word next=0;
  const auto producer=gate.roll(pool,[&](const Band& band) {
    check(band.y==next && next<rows,"gated row order");
    for (const auto& m:band.needed) check(m.size()==cols/16,"gated carry mask");
    evidence.compare(band);
    consume<Replay::Wide,true>(band,f,truth,bg,receiver,labels);
    ++next;
  },BandProof::Wide);
  ASSERT_TRUE(producer.accepted);
  ASSERT_EQ(next,rows);
  const auto& c=gate.cost();
  receiver.report(position,"gated",labels.size_bytes());
  std::cout<<"gate frame="<<position<<" checked_commands="<<evidence.hits
           <<" checked_words="<<evidence.words<<" stock_row_B="<<evidence.bytes
           <<" oracle_B="<<stock.oracle_bytes<<" reaches="<<touched<<" early_rows="<<early
           <<" side_with_stock_rows="<<horizontal
           <<" with_index_IO_B="<<producer.proof_bytes()+receiver.input_bytes()+receiver.index_bytes()
           <<" gate_roll_B="<<c.retained_bytes+c.temporary_bytes+producer.peak_bytes+
                                receiver.scratch_bytes+sizeof(Packet)
           <<" "<<c<<" "<<producer<<std::endl;
  EXPECT_EQ(receiver.streams,producer.representatives);
  EXPECT_EQ(receiver.sites+15*receiver.one_pose+16*receiver.adjacent,steps*pixels);
  EXPECT_EQ(2*evidence.hits,producer.command_words);
  EXPECT_EQ(eligible,c.eligible);
  EXPECT_EQ(rejected,c.culled);
  EXPECT_LE(horizontal,c.side_culled);
  EXPECT_LE(c.side_culled,c.culled);
  if (!held_out) {
    EXPECT_LT(c.item_slots,producer.active);
    EXPECT_GT(touched,0u);
    EXPECT_GT(rejected,0u);
    return;
  }
  // No requirement on sharing, style, cell density or item reduction
  // in the held-out scene. Keep the full bridge as an actual control,
  // with and without temporal reuse, even if Gate admitted no strokes.
  Cost eager,spatial;
  next=0;
  const auto baseline=roll(f,pool,[&](const Band& band) {
    check(band.y==next && next<rows,"held-out row order");
    for (const auto& m:band.needed) check(m.size()==cols/16,"held-out carry mask");
    evidence.compare(band);
    consume<Replay::Wide,true>(band,f,truth,bg,eager);
    consume<Replay::IndexedSpatial,true>(band,f,truth,bg,spatial);
    ++next;
  },BandProof::Wide);
  ASSERT_TRUE(baseline.accepted);
  ASSERT_EQ(next,rows);
  EXPECT_EQ(eager.equal,receiver.equal);
  EXPECT_EQ(spatial.equal,receiver.equal);
  EXPECT_EQ(eager.streams,baseline.representatives);
  EXPECT_EQ(spatial.streams,cells*steps);
  eager.report(position,"linearity_eager",labels.size_bytes());
  spatial.report(position,"linearity_spatial",labels.size_bytes());
  std::cout<<"linearity baseline frame="<<position
           <<" fresh_sites="<<pixels*steps<<" fresh_segments="<<stock.fresh_segments
           <<" fresh_B="<<stock.fresh_bytes<<" fresh_peak_B="<<stock.fresh_peak
           <<" spatial_source_index_B="<<spatial.input_bytes()+spatial.index_bytes()
           <<" with_index_IO_B="<<baseline.proof_bytes()+eager.input_bytes()+eager.index_bytes()
           <<" eager_roll_without_bridge_B="<<baseline.peak_bytes+eager.scratch_bytes+sizeof(Packet)
           <<" "<<baseline<<std::endl;
}
