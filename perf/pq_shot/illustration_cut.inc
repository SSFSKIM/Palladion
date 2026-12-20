// Geometry is extra evidence, never a replacement for the quantized Y5
// record. All independent work here is oracle-only, after the sweep.
namespace cut_check {
using cut::Edge;
using shutter::Raw;
using U=uint32_t;
using Seg=curve::Segment;
constexpr U X=962,Y=500;
[[noreturn]] void fail(const char* why,const Edge& e) {
  throw std::runtime_error(std::string(why)+" x="+std::to_string(e.x)+" y="+std::to_string(e.y)
                           +" rank="+std::to_string(e.ordinal));
}
struct P { double x,y; };
struct Polygon {
  P v[10];
  int n=0;
  void add(P p) {
    check(n<10,"unexpected clip complexity");
    v[n++]=p;
  }
  Polygon clip(auto side) const {
    Polygon out{};
    for (int i=0;i<n;++i) {
      const auto a=v[i],b=v[(i+1)%n];
      const double u=side(a),w=side(b);
      if (u>=0) out.add(a);
      if ((u>0 && w<0) || (u<0 && w>0)) {
        const double t=u/(u-w);
        out.add({a.x+t*(b.x-a.x),a.y+t*(b.y-a.y)});
      }
    }
    return out;
  }
  double area() const {
    double sum=0;
    for (int i=1;i+1<n;++i)
      sum+=(v[i].x-v[0].x)*(v[i+1].y-v[0].y)-(v[i].y-v[0].y)*(v[i+1].x-v[0].x);
    return std::abs(sum)*.5;
  }
  P interior() const {
    P p{};
    for (int i=0;i<n;++i) { p.x+=v[i].x; p.y+=v[i].y; }
    return {p.x/n,p.y/n};
  }
};
constexpr Polygon square{{{0,0},{1,0},{1,1},{0,1}},4};
double side(const Edge& e,P p) {
  return (double(e.x1)-e.x0)*(p.y+(double(e.y)-e.y0))-
         (double(e.y1)-e.y0)*(p.x+(double(e.x)-e.x0));
}
Polygon ink(const Edge& e) { return square.clip([&](P p){ return side(e,p); }); }

// Clip individual stock segments to the OPEN pixel. An edge grazing
// its boundary does not divide it. Endpoints are checked separately.
bool crosses(const Seg& s,U x,U y) {
  double lo=0,hi=1;
  auto axis=[&](double a,double b,double p) {
    if (a==b) return p<a && a<p+1;
    double t=(p-a)/(b-a),u=(p+1-a)/(b-a);
    lo=std::max(lo,std::min(t,u));
    hi=std::min(hi,std::max(t,u));
    return lo<hi;
  };
  return axis(s.x0,s.x1,x) && axis(s.y0,s.y1,y);
}

// A horizontal ray in double precision, without stock tile deltas,
// coverage bits or the producer's winding inference.
bool contains(const std::vector<Seg>& row,const Edge& e,P p,FillRule rule) {
  const double x=e.x+p.x,y=e.y+p.y;
  int winding=0;
  for (const auto& s:row) {
    if ((s.y0>y)==(s.y1>y)) continue;
    const double cut=s.x0+(y-s.y0)*(double(s.x1)-s.x0)/(double(s.y1)-s.y0);
    if (cut>x) winding+=s.y1>s.y0 ? 1 : -1;
  }
  return rule==FillRule::EvenOdd ? (winding%2)!=0 : winding!=0;
}

using Claims=std::vector<std::vector<Edge>>;
void geometry(const DisplayList& list,const Claims& claims) {
  const curve::Bounds view{-1,-1,float(width+1),float(height+1)};
  std::vector<Seg> segments;
  std::vector<std::vector<Seg>> bins(height);
  size_t expected=0,found=0;
  for (const auto& row:claims) expected+=row.size();
  const auto row_of=[](float y) { return U(std::clamp(y,0.f,float(height-1))); };
  for (U ordinal=0;ordinal<list.draws.size();++ordinal) {
    const auto& d=list.draws[ordinal];
    if (d.color[3]==0 || d.path->empty()) continue;
    segments.clear();
    curve::Bounds box;
    curve::flatten(*d.path,d.transform,kFlattenTolerance,segments,{&box,&view,nullptr});
    if (segments.empty() || box.y1<0 || box.y0>=height) continue;
    U first=height,last=0;
    for (const auto& s:segments) {
      const U a=row_of(std::min(s.y0,s.y1)),b=row_of(std::max(s.y0,s.y1));
      first=std::min(first,a);
      last=std::max(last,b);
      for (U y=a;y<=b;++y) bins[y].push_back(s);
    }
    for (U y=first;y<=last;++y) {
      auto& bin=bins[y];
      if (bin.empty()) continue;
      const auto& row=claims[y];
      auto it=std::lower_bound(row.begin(),row.end(),box.x0,
                               [](const Edge& e,float x){return float(e.x+1)<x;});
      for (;it!=row.end() && it->x<=box.x1;++it) {
        const auto& e=*it;
        const bool own=ordinal==e.ordinal;
        int hits=0;
        for (const auto& s:bin) {
          if (!crosses(s,e.x,e.y)) continue;
          if (!own) fail("second draw boundary",e);
          if (++hits!=1) fail("multiple open-pixel segments",e);
          auto inside=[&](float x,float y) {
            return x>e.x && x<e.x+1 && y>e.y && y<e.y+1;
          };
          if (inside(s.x0,s.y0) || inside(s.x1,s.y1)) fail("internal endpoint",e);
          const bool forward=s.x0==e.x0 && s.y0==e.y0 && s.x1==e.x1 && s.y1==e.y1;
          const bool reverse=s.x0==e.x1 && s.y0==e.y1 && s.x1==e.x0 && s.y1==e.y0;
          if (!forward && !reverse) fail("not an original flattened segment",e);
        }
        if (!own) {
          if (contains(bin,e,{.5,.5},d.rule)) fail("second draw interior",e);
          continue;
        }
        if (hits!=1 || e.opacity!=d.color[3]) fail("paint or segment",e);
        const auto a=ink(e),b=square.clip([&](P p){ return -side(e,p); });
        if (!(a.area()>0 && b.area()>0) || !contains(bin,e,a.interior(),d.rule)
            || contains(bin,e,b.interior(),d.rule)) fail("orientation or non-cut",e);
        ++found;
      }
      bin.clear();
    }
  }
  check(found==expected,"edge has no stock draw");
}

// Size control only. Sort exact oriented float *bits* (including
// signed zero), not an approximate slope or a lossy line code. Charge
// an address and dictionary index per cut plus two counts per packet.
struct Keys {
  using Key=std::array<U,6>;
  std::vector<Key> items;
  size_t strip_keys=0;
  void add(std::span<const Edge> edges) {
    const auto start=items.size();
    for (const auto& e:edges)
      items.push_back({e.ordinal,std::bit_cast<U>(e.x0),std::bit_cast<U>(e.y0),
                       std::bit_cast<U>(e.x1),std::bit_cast<U>(e.y1),std::bit_cast<U>(e.opacity)});
    strip_keys+=unique(start);
  }
  size_t unique(size_t start) {
    std::sort(items.begin()+start,items.end());
    size_t n=0;
    for (size_t i=start;i<items.size();++i) n+=i==start || items[i]!=items[i-1];
    return n;
  }
};

// Compare the entire generated strip stream, independent of sparse
// coverage. Rebase row addresses, but not the command order, opacity,
// palette, classification or a single payload bit.
struct RowCheck {
  const StripBuffer& stock;
  Claims evidence=Claims(height);
  size_t next=0,cmd=0,data=0,seen=0;
  void accept(const cut::Row& row) {
    const auto& b=row.stock;
    constexpr U n=width/64;
    check(row.y==next && next<rows && b.tiles.size()==4*n,"cut strip layout");
    check(stock.wide_w==b.wide_w && stock.sample_bits==b.sample_bits &&
          stock.positions==b.positions && stock.paints==b.paints,"cut palette");
    for (U t=0;t<n;++t) {
      const auto* a=stock.tiles.data()+4*(row.y*n+t);
      const auto* h=b.tiles.data()+4*t;
      check(a[1]==h[1] && a[3]==h[3],"cut header class/count");
      if (h[1]) check(2*a[0]==cmd+2*h[0] && a[2]==data+h[2],"cut base offsets");
    }
    auto match=[](const auto& full,const auto& part,size_t& cursor) {
      check(cursor+part.size()<=full.size() &&
            std::equal(part.begin(),part.end(),full.begin()+cursor),"cut operand");
      cursor+=part.size();
    };
    match(stock.commands,b.commands,cmd);
    match(stock.data,b.data,data);
    for (const auto& e:row.edges) {
      check(e.x<width && e.y/4==row.y,"cut address");
      evidence[e.y].push_back(e); // borrowed only here; evidence not charged to producer
      ++seen;
    }
    ++next;
  }
  void finish(const cut::Cost& c) {
    check(c.accepted && next==rows && cmd==stock.commands.size() && data==stock.data.size(),
          "incomplete cut scan");
    check(seen==c.eligible && c.payload_bytes==seen*sizeof(Edge),"cut payload accounting");
    check(c.candidates==seen+c.overlap+c.multiple+c.endpoint+c.grazing+c.winding+c.uncertain,
          "incomplete decline accounting");
    for (auto& row:evidence) {
      std::sort(row.begin(),row.end(),[](auto& a,auto& b){return a.x<b.x;});
      for (size_t i=1;i<row.size();++i) if (row[i-1].x==row[i].x) fail("duplicate",row[i]);
    }
  }
};

uint16_t half(float f) { return std::bit_cast<uint16_t>(_Float16(f)); }
Raw packed(const Overlay& image,U p) {
  Raw r;
  for (U c=0;c<4;++c) {
    r[c]=half(image.rgba[4*p+c]);
    r[4+c]=half(image.alpha_at[4*p+c]);
  }
  return r;
}

#include "illustration_points.inc"

struct Trial {
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer program;
  Overlay image;
  std::optional<Edge> target;
  Raw raw{};
  U pick=0;

  cut::Cost run(const DisplayList& list,int position=-1,int k=0) {
    builder.build(list,{},program);
    RowCheck rows{program};
    Keys keys;
    ColdCheck tape;
    cut::Cost cost;
    {
      cut::wire::Encoder tx;
      cost=cut::scan(list,pool,[&](const auto& row) {
        rows.accept(row);
        tape.save(tx.encode(row.y,row.edges));
        if (position>=0) keys.add(row.edges);
      });
      check(tx.cost().bytes==tape.bytes.size() && tx.cost().edges==rows.seen,"cut wire accounting");
      tx.report(position,k,4*(program.commands.size()+program.tiles.size()+program.data.size()));
    }
    rows.finish(cost);
    tape.verify(rows.evidence);
    geometry(list,rows.evidence);
    resolve(program,pool,image);
    raw=packed(image,Y*width+X);
    pick=image.entity[Y*width+X];
    target.reset();

    // Geometric area and stock coverage need not agree, even after
    // byte rounding (float integration or a MASK). Report the drift;
    // never use it to change an emitted edge or reconstruct its line.
    size_t qdiff=0,pointdiff=0,ties=0,clear=0,full=0,partial=0,covered=0;
    PointAudit audit(list);
    double worst=0;
    for (size_t p=0;p<shutter::pixels;++p) {
      const float a=image.rgba[4*p+3];
      partial+=a>0 && a<1;
    }
    for (const auto& row:rows.evidence) for (const auto& e:row) {
      if (e.x==X && e.y==Y) target=e;
      const U p=width*e.y+e.x;
      const auto got=packed(image,p);
      const auto& d=list.draws.at(e.ordinal);
      const double area=ink(e).area();
      const float q=float(std::lround(area*255))*(1.f/255);
      bool different=false;
      for (U j=0;j<4;++j) {
        different|=got[j]!=half(q*d.color[j]);
        const auto tap=standard_4x()[j];
        const double v=side(e,{tap.x,tap.y});
        if (!v) { ++ties; continue; }
        const float a=v>0 ? 1.f-(1.f-e.opacity) : 0;
        pointdiff+=got[4+j]!=half(a);
      }
      qdiff+=different;
      audit.visit(e,program,got,different,position,k);
      const float alpha=image.rgba[4*p+3];
      covered+=alpha>0 && alpha<1;
      clear+=alpha==0;
      full+=alpha==1;
      worst=std::max(worst,std::abs(area*e.opacity-alpha));
      // Only one draw can be present. Stock picking uses the first
      // sample, not the integrated area or a recomputed line tie.
      if (e.opacity>=.0001f && image.entity[p]!=(got[4] ? d.entity : 0u))
        fail("stock point owner",e);
    }
    audit.report(position,k,pointdiff);
    if (position>=0) {
      const size_t unique=keys.unique(0);
      const size_t indices=2*sizeof(U)*cost.eligible;
      std::cout<<"cut frame="<<position<<" k="<<k<<" draws="<<list.draws.size()
               <<" step_keys="<<unique<<" strip_keys="<<keys.strip_keys
               <<" if_step_dict_B="<<indices+8+sizeof(Keys::Key)*unique
               <<" if_strip_dict_B="<<indices+8*motion::rows+sizeof(Keys::Key)*keys.strip_keys
               <<" stock_partial="<<partial<<" eligible_partial="<<covered
               <<" area_zero="<<clear<<" area_one="<<full<<" max_abs_alpha="<<worst
               <<" ideal_byte_drift="<<qdiff<<" point_drift="<<pointdiff<<" point_ties="<<ties
               <<" stock_B="<<4*(program.commands.size()+program.tiles.size()+program.data.size())
               <<" "<<cost<<std::endl;
    }
    return cost;
  }
};

// Separate spatial and stock evidence. Only the descriptor and the
// independently known white half-plane enter the conditional integral.
double open_white(const Edge& e) {
  const auto paint=ink(e);
  const double total=1-e.opacity*paint.area();
  check(total>0,"no transmitted area");
  const double blocked=paint.clip([](P p){return p.x-p.y;}).area();
  return (.5-e.opacity*blocked)/total;
}
int code(const Raw& r,double white) {
  namespace f=no_view_fold::detail;
  return int(std::lround(255*f::encode(f::light(r,0,float(white),1))));
}

struct Fixture {
  std::deque<curve::Path> paths;
  DisplayList list{int(width),int(height),{}};
  curve::Path& draw(float opacity=1,FillRule rule=FillRule::NonZero,U entity=73) {
    auto& path=paths.emplace_back();
    list.draws.push_back({&path,{},{0,0,0,opacity},rule,entity});
    return path;
  }
  static void box(curve::Path& p) {
    p.move_to({X-80.f,Y-32.f}).line_to({X+80.f,Y-32.f})
     .line_to({X+80.f,Y+32.f}).line_to({X-80.f,Y+32.f}).close();
  }
  static void slice(curve::Path& p,int a,float h,bool complement=false,bool reversed=false) {
    const int b=3-a;
    auto point=[&](float v) { return curve::Point{X+(h-b*v)/a,Y+v}; };
    const float far=complement ? X+64.f : X-64.f;
    const float t=reversed ? 16.f : -16.f;
    p.move_to(point(t)).line_to(point(-t)).line_to({far,Y-t}).line_to({far,Y+t}).close();
  }
};

TEST(Cut, RoundedPointOwner) {
  // A real 1080p sample: perturb only the first endpoint, one ulp in
  // either direction. In exact geometry the opening tap changes sides.
  // In stock arithmetic both intersections round ONTO the tap before
  // the strict compare. They have the same owner and packed record.
  const float at=float(X)+.375f;
  Trial t;
  Raw previous{};
  for (int move:{-1,0,1}) {
    Fixture f;
    const float start=std::nextafter(at,at+move);
    f.draw().move_to({start,Y-1.f}).line_to({at,Y+1.f})
            .line_to({X-32.f,Y+1.f}).line_to({X-32.f,Y-1.f}).close();
    t.run(f.list);
    ASSERT_TRUE(t.target);
    const double v=side(*t.target,{.375,.125});
    EXPECT_EQ(int(v>0)-int(v<0),move);
    EXPECT_EQ(t.pick,73u);
    EXPECT_EQ(t.raw[4],0x3c00u);
    if (move!=-1) {
      EXPECT_EQ(t.raw,previous);
    }
    previous=t.raw;
    const auto replay=point_test(*t.target,standard_4x()[0]);
    EXPECT_TRUE(replay.ink);
    EXPECT_TRUE(replay.on_grid);
  }
}

TEST(Cut, ConservativeGuardLosesAHairline) {
  // A one-pixel rule translated a fraction of a pixel, as in a
  // zooming diagram. Both sides are within the proposed geometric
  // guard for an entire frame, yet all stock point decisions agree.
  const float at=float(X)+.375f;
  const float left=std::nextafter(std::nextafter(at,at+1),at+1);
  Fixture f;
  f.draw().move_to({left,-4}).line_to({left+1,-4})
          .line_to({left+1,height+4.f}).line_to({left,height+4.f}).close();
  Trial t;
  const auto cost=t.run(f.list);
  ASSERT_EQ(cost.eligible,2*height);
  size_t lost=0,errors=0;
  for (U y=0;y<height;++y) for (U x:{X,X+1}) {
    bool close=false;
    const auto raw=packed(t.image,y*width+x);
    for (U j=0;j<4;++j) {
      const double sample=x+double(standard_4x()[j].x);
      const bool in=left<sample && sample<left+1;
      close|=std::min(std::abs(sample-left),std::abs(sample-(left+1)))<=1./1024;
      errors+=in!=bool(raw[4+j]);
    }
    lost+=close;
  }
  EXPECT_EQ(errors,0u);
  EXPECT_EQ(lost,cost.eligible);
  std::cout<<"cut_hairline eligible="<<cost.eligible<<" point_errors="<<errors
           <<" if_proximity_drop="<<lost<<std::endl;
}

TEST(Cut, EqualRecordReturn) {
  Trial t;
  Raw first{};
  std::array<int,3> conditional{};
  for (U k=0;k<3;++k) {
    Fixture f;
    f.draw(0); // inactive original ordinal before the emitted ink
    Fixture::slice(f.draw(),k==1 ? 2 : 1,1.5f,false,k==2);
    t.run(f.list);
    ASSERT_TRUE(t.target)<<k;
    const auto& e=*t.target;
    EXPECT_EQ(e.ordinal,1u);
    EXPECT_EQ(t.pick,73u);
    EXPECT_DOUBLE_EQ(ink(e).area(),.5);
    if (!k) first=t.raw;
    EXPECT_EQ(first,t.raw);
    int white=0,visible=0;
    for (U j=0;j<4;++j) if (!t.raw[j+4]) {
      const auto tap=standard_4x()[j];
      white+=tap.x>tap.y;
      ++visible;
    }
    ASSERT_EQ(visible,2);
    EXPECT_EQ(code(t.raw,double(white)/visible),93);
    const auto open=open_white(e);
    EXPECT_DOUBLE_EQ(open,k==1 ? .625 : .375);
    conditional[k]=code(t.raw,open);
  }
  EXPECT_EQ(conditional,(std::array<int,3>{82,103,82}));
  std::cout<<"cut return stock=93,93,93 conditional="<<conditional[0]<<','<<conditional[1]
           <<','<<conditional[2]<<" packed_splits=0 geometric_changes=2"<<std::endl;
}

TEST(Cut, VanishingCornerAndOppositeInk) {
  Trial t;
  for (bool complement:{false,true}) {
    Fixture f;
    Fixture::slice(f.draw(),1,1.f/32,complement);
    t.run(f.list);
    ASSERT_TRUE(t.target);
    EXPECT_DOUBLE_EQ(ink(*t.target).area(),complement ? 4095./4096 : 1./4096);
    EXPECT_EQ(t.raw[3],complement ? 0x3c00 : 0);
    EXPECT_EQ(t.pick,complement ? 73u : 0u);
  }
  Fixture translucent;
  Fixture::slice(translucent.draw(.5f),2,1.5f,true,true);
  t.run(translucent.list);
  ASSERT_TRUE(t.target);
  EXPECT_EQ(t.target->opacity,.5f);
  EXPECT_NEAR(open_white(*t.target),(.5-.5*.3125)/.75,1e-12);
  EXPECT_EQ(t.raw[4],0u);
  EXPECT_EQ(t.raw[5],0x3800u);
  EXPECT_EQ(t.pick,0u);
}

TEST(Cut, WindingHookAndOtherPaint) {
  Trial t;
  for (auto rule:{FillRule::NonZero,FillRule::EvenOdd}) {
    Fixture f;
    auto& p=f.draw(1,rule);
    Fixture::box(p);
    Fixture::slice(p,1,1.5f);
    t.run(f.list);
    if (rule==FillRule::EvenOdd) {
      ASSERT_TRUE(t.target);
      EXPECT_DOUBLE_EQ(open_white(*t.target),.625);
    } else {
      EXPECT_FALSE(t.target); // winding 1 -> 2 is not an edge
      EXPECT_EQ(t.raw[3],0x3c00);
    }
  }
  Fixture hook;
  hook.draw().move_to({X-10.f,Y+.125f}).line_to({X+.75f,Y+.125f})
             .line_to({X+.75f,Y+.875f}).line_to({X-10.f,Y+.875f}).close();
  t.run(hook.list);
  EXPECT_FALSE(t.target); // one draw, one contour, several legs
  Fixture island;
  island.draw().move_to({X+.2f,Y+.2f}).line_to({X+.8f,Y+.2f})
               .line_to({X+.5f,Y+.7f}).close();
  t.run(island.list);
  EXPECT_FALSE(t.target);
  for (int order:{0,1,2}) {
    Fixture f;
    if (!order) Fixture::box(f.draw(.5f));
    Fixture::slice(f.draw(),1,1.5f);
    if (order==1) Fixture::box(f.draw()); // fully occluding later fill
    if (order==2) Fixture::slice(f.draw(.5f),2,1.5f);
    t.run(f.list);
    EXPECT_FALSE(t.target)<<order;
  }
}

void census(Subject subject,std::initializer_list<int> visits) {
  const auto* path=std::getenv(subject==Subject::Illustration ?
                              "PLD_MOTION_ILLUSTRATION" : "PLD_MOTION_LINEARITY");
  ASSERT_TRUE(path && *path);
  AuthoredInput input(path,subject);
  Trial t;
  for (int position:visits) {
    SCOPED_TRACE(position);
    const auto& f=input.expand(position,nullptr);
    const U poses=input.collapsed() ? 1 : steps;
    std::cout<<"cut_input frame="<<position<<" poses="<<poses<<input.cost<<std::endl;
    for (U k=0;k<poses;++k) {
      SCOPED_TRACE(k);
      t.run(f[k],position,int(k));
    }
  }
}
TEST(Cut, Illustration) { census(Subject::Illustration,{200,274}); }
TEST(Cut, Linearity) { census(Subject::Linearity,{535,575,605,978,1010}); }
} // namespace cut_check
