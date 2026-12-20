// Oracle-only retention. Copy actual bytes as soon as they are offered;
// wait until the sweep, source spans and encoder have expired. Decode
// rows in reverse order without a previous row or a palette. Compare
// every field by bits, not pointer, float equality or candidate order.
struct ColdCheck {
  using Bits=std::array<U,7>;
  static_assert(sizeof(Bits)==sizeof(Edge));
  std::vector<uint8_t> bytes;
  std::vector<size_t> ends{0};
  void save(std::span<const uint8_t> packet) {
    bytes.insert(bytes.end(),packet.begin(),packet.end());
    ends.push_back(bytes.size());
  }
  void verify(const Claims& evidence) const {
    check(ends.size()==rows+1,"missing encoded row");
    std::vector<Bits> original,decoded;
    for (U row=rows;row--;) {
      original.clear();
      decoded.clear();
      const auto packet=std::span<const uint8_t>(bytes).subspan(ends[row],ends[row+1]-ends[row]);
      const U address=cut::wire::decode(packet,[&](const Edge& e) {
        decoded.push_back(std::bit_cast<Bits>(e));
      });
      check(address==row,"misdirected cut packet");
      for (U y=4*row;y<4*row+4;++y)
        for (const auto& e:evidence[y]) original.push_back(std::bit_cast<Bits>(e));
      std::sort(original.begin(),original.end());
      std::sort(decoded.begin(),decoded.end());
      check(original==decoded,"cut packet did not preserve the exact edge multiset");
    }
  }
};

// Evidence only. An exact cut describes continuous geometry, not the
// stock half-open, mixed precision point comparator. Never suppress
// the cut, alter a packed record, or choose eligibility from this audit.
struct Tap {
  bool ink,on_grid,active,near,direct;
  double delta; // final stock threshold relative to the pixel column
};

// Canonical top-to-bottom evaluation for the one proved separator.
// At a nonhorizontal edge stock counts a crossing strictly LEFT of
// the sample. Reversing the emitted orientation changes which side
// is painted; it must not change the rounding of the intersection.
Tap point_test(const Edge& e,SamplePosition tap) {
  const bool down=e.y0<e.y1;
  const double determinant=side(e,{tap.x,tap.y});
  const bool inside=determinant>0 ||
      (determinant==0 && (down || (e.y0==e.y1 && e.x1>e.x0)));
  const float yt=down ? e.y0 : e.y1,yb=down ? e.y1 : e.y0;
  const double xt=down ? e.x0 : e.x1,xb=down ? e.x1 : e.x0;
  const float top=std::max(yt,float(e.y)),bottom=std::min(yb,float(e.y+1));
  const float la=top-e.y;
  // Outside this piece's half-open Y range the entire pixel chord at
  // sample height lies on one side, including a horizontal boundary.
  if (tap.y<la || tap.y>=bottom-e.y || yt==yb)
    return {inside,false,false,false,inside,0};
  const double slope=(xb-xt)/(double(yb)-yt);
  const bool from_top=e.y<=.5*(double(yt)+yb);
  const double x0=from_top ? xt+(double(top)-yt)*slope : xb+(double(top)-yb)*slope;
  const bool near=std::abs(x0)<=8192. && std::abs(slope)<=1024.;
  const float direct=float(x0+(double(tap.y)-la)*slope)-tap.x;
  const float actual=near ? (float(x0)+(tap.y-la)*float(slope))-tap.x : direct;
  return {down ? actual>=e.x : actual<e.x,actual==e.x,true,near,
          down ? direct>=e.x : direct<e.x,double(actual)-e.x};
}

// Inspect the materialized op independently, even if it disappeared
// or collapsed to FILL. The compact paint index is not the draw ID.
struct PointAudit {
  std::vector<U> paint;
  size_t sites=0,tests=0,active=0,near=0,grid=0,ties=0,conflicts=0,packed=0;
  size_t disputed=0,near_conflicts=0,owner=0,direct_fails=0;
  size_t rounded_hits=0,rounded_conflicts=0; // stock threshold, excluding exact geometry ties
  size_t direct_total=0,direct_vs_stock=0,rounded_outside=0;
  size_t proximity=0,outside=0,byte_loss=0,point_and_byte=0;
  size_t op[4]{};
  double worst=0;
  explicit PointAudit(const DisplayList& list):paint(list.draws.size(),UINT32_MAX) {
    U rank=0;
    for (U i=0;i<list.draws.size();++i) {
      const auto& d=list.draws[i];
      if (!d.path->empty() && d.color[3]!=0) paint[i]=rank++;
    }
  }
  std::pair<U,U> points(const StripBuffer& b,const Edge& e) const {
    const U x=e.x%64,y=e.y%4;
    const auto* h=b.tiles.data()+4*((e.y/4)*(width/64)+e.x/64);
    for (U i=h[0];i<h[0]+h[1];++i) {
      const U word=b.commands.at(2*i),lo=(word>>4)&63;
      if ((word>>16)!=paint.at(e.ordinal) || x<lo || x>((word>>10)&63)) continue;
      const U kind=word&15,base=h[2]+b.commands.at(2*i+1);
      if (kind==kOpFill) return {kind,15};
      if (kind==kOpAlpha) return {kind,(b.data.at(base+2*(x-lo)+1)>>(4*y))&15};
      check(kind==kOpMask,"unexpected point op");
      U bits=0;
      for (U j=0;j<4;++j) {
        const U bit=(b.sample_bits>>(8*j))&255;
        const U m=b.data.at(base+2*(4*(x-lo)+y)+bit/32);
        bits|=((m>>(bit%32))&1u)<<j;
      }
      return {kind,bits};
    }
    return {0,0};
  }

  void visit(const Edge& e,const StripBuffer& b,const Raw& got,bool area_drift,int frame,int k) {
    ++sites;
    const auto [kind,bits]=points(b,e);
    const double length=std::hypot(double(e.x1)-e.x0,double(e.y1)-e.y0);
    bool dispute=false,close=false;
    for (U j=0;j<4;++j) {
      ++tests;
      const auto tap=standard_4x()[j];
      const auto p=point_test(e,tap);
      const bool actual=(bits>>j)&1;
      active+=p.active;
      near+=p.near;
      grid+=p.on_grid;
      const auto alpha=[&](bool in) { return half(in ? 1.f-(1.f-e.opacity) : 0.f); };
      if (p.ink!=actual) fail("stock tap replay",e);
      if (alpha(actual)!=got[4+j]) fail("stock tap materialization",e);
      const double v=side(e,{tap.x,tap.y});
      const double distance=std::abs(v)/length;
      close|=distance<=1./1024;
      direct_vs_stock+=p.direct!=actual; // arithmetic comparison needs no geometric tie rule
      if (!v) { ++ties; continue; }
      direct_total+=p.direct!=(v>0);
      rounded_hits+=p.on_grid;
      if ((v>0)==actual) continue;
      dispute=true;
      rounded_outside+=v>0;
      ++conflicts;
      packed+=alpha(v>0)!=got[4+j];
      near_conflicts+=p.near;
      rounded_conflicts+=p.on_grid;
      direct_fails+=p.direct!=(v>0);
      owner+=j==0;
      ++op[kind];
      worst=std::max(worst,distance);
      if (frame>=0) std::cout<<"cut_tap frame="<<frame<<" k="<<k
        <<" x="<<e.x<<" y="<<e.y<<" ordinal="<<e.ordinal<<" j="<<j
        <<" op="<<kind<<" near="<<p.near<<" exact_inside="<<(v>0)<<" stock_inside="<<actual
        <<" direct_inside="<<p.direct<<" distance_px="<<distance<<" stock_delta="<<p.delta<<'\n';
    }
    disputed+=dispute;
    proximity+=close;
    outside+=dispute && !close;
    byte_loss+=area_drift;
    point_and_byte+=dispute && area_drift;
  }
  void report(int frame,int k,size_t drift) const {
    check(packed==drift,"point census changed");
    if (frame<0) return;
    std::cout<<"cut_points frame="<<frame<<" k="<<k<<" sites="<<sites
      <<" taps="<<tests<<" on_piece="<<active<<" near="<<near<<" float_ties="<<grid
      <<" exact_ties="<<ties<<" disputes="<<disputed<<" conflicting_taps="<<conflicts
      <<" packed_drift="<<packed<<" near_conflicts="<<near_conflicts
      <<" rounded_hits="<<rounded_hits<<" rounded_ties="<<rounded_conflicts<<" rounded_outside="<<rounded_outside
      <<" still_wrong_direct="<<direct_fails<<" all_direct_drift="<<direct_total
      <<" direct_vs_stock="<<direct_vs_stock
      <<" lane0="<<owner<<" empty="<<op[0]<<" fill="<<op[kOpFill]
      <<" mask="<<op[kOpMask]<<" alpha="<<op[kOpAlpha]<<" max_distance_px="<<worst
      <<" if_proximity_drop="<<proximity<<" proximity_misses="<<outside
      <<" if_q8_or_point_drop="<<byte_loss+disputed-point_and_byte<<std::endl;
  }
};

TEST(Cut, PointAuditThresholds) {
  // The opening tap (.375,.125) is the midpoint of this edge. The near
  // intersection rounds below .375; double then narrow lands exactly on it.
  curve::Path path;
  path.move_to({-20,-.1875f}).line_to({20.75f,.4375f})
      .line_to({20.75f,4}).line_to({-20,4}).close();
  // Three more opening taps land on the stock threshold. Move the top
  // endpoint one ulp either way to put the tap strictly outside or inside.
  for (int move:{-1,0,1}) {
    const float at=float(X)+64.f*move+.375f;
    path.move_to({std::nextafter(at,at+move),-1}).line_to({at,1})
        .line_to({at-32,1}).line_to({at-32,-1}).close();
  }
  DisplayList list{int(width),int(height),{{&path,{},{0,0,0,1},FillRule::NonZero,73}}};
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer full;
  builder.build(list,{},full);
  Overlay image;
  resolve(full,pool,image);
  PointAudit audit(list);
  const auto cost=cut::scan(list,pool,[&](const cut::Row& row) {
    if (row.y) return;
    for (const auto& e:row.edges) {
      if (e.y || (e.x!=0 && e.x!=X-64 && e.x!=X && e.x!=X+64)) continue;
      SCOPED_TRACE(e.x);
      const auto got=packed(image,e.x);
      EXPECT_EQ(got[4],e.x==0 ? 0u : 0x3c00u);
      EXPECT_TRUE(point_test(e,standard_4x()[0]).direct);
      audit.visit(e,full,got,false,-1,0);
    }
  });
  ASSERT_TRUE(cost.accepted);
  ASSERT_EQ(audit.sites,4u);
  EXPECT_EQ(audit.ties,2u);
  EXPECT_EQ(audit.direct_vs_stock,1u); // exact midpoint, not a geometric dispute
  EXPECT_EQ(audit.direct_total,1u);    // only the strictly outside tap
  EXPECT_EQ(audit.grid,3u);
  EXPECT_EQ(audit.rounded_hits,2u);    // both one-ulp perturbations
  EXPECT_EQ(audit.rounded_conflicts,1u);
}
