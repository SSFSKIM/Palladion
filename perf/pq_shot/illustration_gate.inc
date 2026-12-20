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
} // namespace

void verify_gate(Gate& gate,const Frame& f,render::tier0::ThreadPool& pool,
                 const shutter::Background& bg,int position) {
  using namespace shutter;
  const auto labels=gate.labels();
  ASSERT_EQ(labels.size(),f[0].draws.size());
  size_t eligible=0, rejected=0, touched=0, early=0;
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
      if (scheduled < -1 || scheduled>=int(rows) ||
          (actual>=0 && (scheduled<0 || scheduled>actual)))
        FAIL()<<"unsafe stroke k="<<k<<" ordinal="<<i<<" scheduled="<<scheduled<<" actual="<<actual;
      rejected+=scheduled<0;
      if (actual>=0) {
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
           <<" with_index_IO_B="<<producer.proof_bytes()+receiver.input_bytes()+receiver.index_bytes()
           <<" gate_roll_B="<<c.retained_bytes+c.temporary_bytes+producer.peak_bytes+
                                receiver.scratch_bytes+sizeof(Packet)
           <<" "<<c<<" "<<producer<<std::endl;
  EXPECT_EQ(receiver.streams,producer.representatives);
  EXPECT_EQ(receiver.sites+15*receiver.one_pose+16*receiver.adjacent,steps*pixels);
  EXPECT_EQ(2*evidence.hits,producer.command_words);
  EXPECT_EQ(eligible,c.eligible);
  EXPECT_EQ(rejected,c.culled);
  EXPECT_GT(touched,0u);
  EXPECT_GT(rejected,0u);
}
