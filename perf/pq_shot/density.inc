// Geometry-only replay: all qualifying addresses for the opening pose,
// not a rescaling of the one-in-128 shutter sample.
namespace cut_check {
void full_density(Subject source,int first) {
  const auto* path=std::getenv(source==Subject::Illustration ?
                              "PLD_MOTION_ILLUSTRATION" : "PLD_MOTION_LINEARITY");
  ASSERT_TRUE(path&&*path);
  AuthoredInput input(path,source);
  const auto& list=input.expand(first,nullptr)[0];
  Trial t;
  t.builder.build(list,{},t.program);
  resolve(t.program,t.pool,t.image);
  cut::wire::Encoder tx;
  std::vector<Edge> sites;
  size_t saturated=0;
  auto work=cut::scan(list,t.pool,[&](const cut::Row& row) {
    auto address=cut::wire::decode(tx.encode(row.y,row.edges),[&](const Edge& e) {
      const Raw word=packed(t.image,e.y*width+e.x);
      if (word[3]==0x3c00) ++saturated;
      else sites.push_back(e);
    });
    check(address==row.y,"density packet address");
  });
  ASSERT_TRUE(work.accepted);
  ASSERT_EQ(sites.size()+saturated,work.eligible);
  auto key=[](const Edge& e){return e.y*width+e.x;};
  std::sort(sites.begin(),sites.end(),[&](auto& a,auto& b){return key(a)<key(b);});
  auto dir=std::getenv("PLD_CUT_EXPORT");
  ASSERT_TRUE(dir&&*dir);
  auto file=std::filesystem::path(dir)/("dense"+std::to_string(first));
  ASSERT_FALSE(std::filesystem::exists(file));
  std::ofstream out(file);
  out<<first<<' '<<sites.size()<<'\n'<<std::setprecision(17);
  for (size_t i=0;i<sites.size();++i) {
    const auto& e=sites[i];
    if (i) check(key(e)>key(sites[i-1]),"duplicate density site");
    out<<e.x<<' '<<e.y<<' '<<double(e.y0)-e.y1<<' '<<double(e.x1)-e.x0<<' '
       <<side(e,{0,0})<<'\n';
  }
  out.close();
  ASSERT_TRUE(out);
  std::cout<<"densityInput first="<<first<<" step=0 eligible="<<work.eligible
           <<" saturated="<<saturated<<" requests="<<sites.size()<<" wire_B="<<tx.cost().bytes
           <<std::endl;
}
TEST(Density, Original) {
  full_density(Subject::Illustration,200);
  full_density(Subject::Linearity,535);
}
} // namespace cut_check
