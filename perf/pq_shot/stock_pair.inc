// Transient test input, not a file format. Choose coordinates independently
// of all backdrop values, retaining every step at a selected site.
namespace cut_check {
struct Export {
  struct Record {
    Raw raw{};
    U label=0;
    std::optional<Edge> edge;
  };
  using Address=std::pair<U,U>;
  std::map<Address,std::array<Record,16>> rows;

  void sample() {
    // One deterministic position per consecutive 128 display pixels.
    U seed=15485863;
    for (U p=0;p<width*height;p+=128) {
      seed=1664525u*seed+1013904223u;
      const U at=p+(seed>>25);
      rows.try_emplace(Address{at%width,at/width});
    }
  }
  void emit(int start) const {
    auto keep=[](const auto& row) {
      return std::any_of(row.begin(),row.end(),[](const auto& r){return r.edge.has_value();});
    };
    const auto count=std::count_if(rows.begin(),rows.end(),[&](const auto& kv){return keep(kv.second);});
    check(count>0,"no selected geometric cuts");
    auto dir=std::getenv("PLD_CUT_EXPORT");
    check(dir&&*dir,"need private scratch for paired export");
    auto path=std::filesystem::path(dir)/("poses"+std::to_string(start));
    check(!std::filesystem::exists(path),"would overwrite paired export");
    std::ofstream out(path);
    out<<"Y5x16 "<<start<<' '<<count<<'\n'<<std::setprecision(17);
    size_t cuts=0;
    for (const auto& [p,row]:rows) {
      if (!keep(row)) continue;
      out<<p.first<<' '<<p.second<<'\n';
      for (U k=0;k<row.size();++k) {
        const auto& r=row[k];
        out<<start+int(k/8)<<' '<<k%8<<' '<<r.label;
        for (auto h:r.raw) out<<' '<<unsigned(h);
        out<<' '<<r.edge.has_value();
        if (r.edge) {
          ++cuts;
          auto& e=*r.edge;
          check(e.x==p.first&&e.y==p.second,"edge address");
          out<<' '<<e.x0<<' '<<e.y0<<' '<<e.x1<<' '<<e.y1<<' '<<e.opacity<<' '<<ink(e).area();
        }
        out<<'\n';
      }
    }
    out.close();
    check(bool(out),"paired export write");
    std::cout<<"stockExport first="<<start<<" sampled="<<rows.size()<<" sites="<<count
             <<" cuts="<<cuts<<" bytes="<<std::filesystem::file_size(path)<<std::endl;
  }
};

TEST(StockPair, Alias) {
  Export out;
  auto& row=out.rows[{X,Y}];
  Trial t;
  for (int k=0;k<16;++k) {
    Fixture f;
    if (k<2||k==15) Fixture::slice(f.draw(),k==1 ? 2 : 1,k==15 ? 1.f/32 : 1.5f);
    else Fixture::box(f.draw());
    t.run(f.list);
    row[k]={t.raw,t.pick,t.target};
  }
  out.emit(0);
}

void exposure_pair(Subject subject,int start) {
  const char* path=std::getenv(subject==Subject::Illustration ?
                               "PLD_MOTION_ILLUSTRATION" : "PLD_MOTION_LINEARITY");
  ASSERT_TRUE(path&&*path);
  AuthoredInput input(path,subject);
  Export out;
  out.sample();
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer program;
  Overlay image;
  for (U f=0;f<2;++f) {
    const auto& frame=input.expand(start+int(f),nullptr);
    ASSERT_FALSE(input.collapsed());
    for (U j=0;j<steps;++j) {
      auto& list=frame[j];
      builder.build(list,{},program);
      resolve(program,pool,image);
      for (auto& [p,row]:out.rows) {
        const auto i=p.second*width+p.first;
        row[f*8+j]={packed(image,i),image.entity[i],std::nullopt};
      }
      RowCheck audit{program};
      cut::wire::Encoder tx;
      auto cost=cut::scan(list,pool,[&](const auto& row){
        audit.accept(row);
        size_t i=0;
        auto address=cut::wire::decode(tx.encode(row.y,row.edges),[&](const Edge& e) {
          check(i<row.edges.size() && std::bit_cast<std::array<unsigned char,sizeof(Edge)>>(e)==
                std::bit_cast<std::array<unsigned char,sizeof(Edge)>>(row.edges[i]),"stock wire loss");
          ++i;
          auto it=out.rows.find({e.x,e.y});
          if (it!=out.rows.end()) it->second[f*8+j].edge=e;
        });
        check(i==row.edges.size() && address==row.y,"stock wire addressing");
      });
      audit.finish(cost);
      geometry(list,audit.evidence);
      std::cout<<"stockPose frame="<<start+f<<" j="<<j<<" wire_B="<<tx.cost().bytes<<' '<<cost<<std::endl;
    }
  }
  out.emit(start);
}
TEST(StockPair, Flight) { exposure_pair(Subject::Illustration,200); }
TEST(StockPair, Zoom) { exposure_pair(Subject::Linearity,535); }
} // namespace cut_check
