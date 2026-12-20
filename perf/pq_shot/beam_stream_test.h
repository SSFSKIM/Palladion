#pragma once
// Independent of files and evaluators. Exact BPR1, not just equivalent
// pictures. Include from beam_stream.h in the post-seal control process.
namespace pqbeam {
inline void streamControls() {
  using U=uint32_t;
  using repair::Rows;
  auto check=[](const Rows& rows) {
    repair::Bytes bytes;
    stream_detail::Weave w(bytes);
    for (U f=0;f<2;++f) {
      for (const Site& s:rows[f]) w.xy[f].push_back({s.x,s.y});
      for (U j=0;j<8;++j) {
        w.begin(f,j);
        for (size_t i=0;i<rows[f].size();++i)
          w.put(f,j,i,Record(rows[f][i].steps[8*f+j]));
        w.end(f,j);
      }
    }
    w.close();
    demand(bytes==repair::encodeRows(rows,false));
  };
  check({});
  Rows rows;
  auto add=[&](U f,int x) {
    auto& s=rows[f].emplace_back();
    s.x=x; s.y=344;
    for (U j=0;j<8;++j) {
      auto& r=s.steps[8*f+j];
      r.owner=(j&1) ? UINT32_MAX : U(17+x);
      r.raw[(j+f)%8]=j==6 ? 0x8000 : 0x3800;
      if (j==4) r.type=Type::Zero;
      if (j==1 || j==5) {
        r.type=Type::Boundary;
        r.edges={{{1,-0.},{1,1},.5},{{1,1},{0,1},-.25}};
      }
    }
    s.steps[8*f+7]={}; // erasure at the live final pose
  };
  add(0,1); add(0,4); add(0,12);
  check(rows);
  add(1,0); add(1,4); add(1,9);
  check(rows);
  rows[0].clear();
  check(rows);
  // Literal fan tails cross several page boundaries and include an
  // extended count. Repeated empty records are still replacements.
  for (int x=20;x<260;++x) add(0,x);
  rows[0][0].steps[1].edges.resize(219,{{1,0},{1,1},1});
  rows[0][1].steps={};
  check(rows);

  // Compare actual transposed row assembly with the original local
  // path, including a vacated exposure and an off-window tile.
  namespace t=palladion::render::tier0;
  t::ThreadPool pool{1};
  t::lift::LocalRows local(pool);
  t::Overlay dense;
  palladion::curve::Path shape;
  shape.move_to({892,343}).line_to({942.25f,343}).line_to({942.75f,350})
       .line_to({892,350}).close();
  t::DisplayList list{1920,1080,{}};
  list.draws.push_back({&shape,{},{0,.5f,0,.5f},t::FillRule::NonZero,123});
  const std::vector<U> dirty{86*30+13,86*30+14,87*30+14};
  for (U active:{0u,1u,2u}) {
    repair::Bytes bytes;
    StreamHistory stream(History::Grid::Window,bytes);
    History ref(History::Grid::Window);
    Lanes lanes;
    for (U f=0;f<2;++f) {
      if (active!=f) { stream.empty(f); ref.empty(f); continue; }
      for (U j=0;j<8;++j) {
        list.draws.front().color[3]=j==7 ? 0.f : .5f;
        list.draws.front().color[1]=list.draws.front().color[3];
        t::lift::Rows stats;
        const auto fb=local.assemble(list,dirty,stats);
        t::resolve(fb,pool,dense);
        ref.local(f,j,list,dirty,dense,local);
        demand(lanes.add(stream,f,j,list,dirty,fb,local)==512);
      }
    }
    stream.finish();
    demand(bytes==repair::encodeRows(ref.sparse(),false));
  }
  std::cout<<"streamControls empty=1 one_sided=2 overlap=1 erased=1 page_split=1 exact=1\n";
}
} // namespace pqbeam
