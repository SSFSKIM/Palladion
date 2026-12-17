// Standalone CPU accounting. No GPU includes, store, graph or device.
namespace admit {
using Digest=std::array<uint8_t,32>;
static_assert(std::endian::native==std::endian::little);
struct Key {
  Digest content{};
  std::string layout="pq.opening.static-coverage";
  U version=1,usage=0;
  bool operator==(const Key&) const=default;
};
Key describe(const DisplayList& d,const std::vector<U>& track,N& bytes) {
  check(d.draws.size()==track.size() && track.size()<=65536,"ordinal domain");
  blake3_hasher h;
  blake3_hasher_init(&h);
  auto add=[&](const void* p,size_t n) {
    blake3_hasher_update(&h,p,n);
    bytes+=n;
  };
  auto put=[&](U v){ add(&v,sizeof v); };
  auto real=[&](float v){ put(std::bit_cast<U>(v)); };
  constexpr char domain[]="pq.track.static.v1";
  add(domain,sizeof domain);
  put(U(d.width)); put(U(d.height)); put(64); real(kFlattenTolerance);
  // The version fixes the compiler, stock rule, two modes, standard
  // pattern and representation. Encode all active static inputs in
  // order, not object addresses, track names or frame labels.
  for(U i=0;i<track.size();++i) {
    auto& r=d.draws[i];
    if(track[i]!=0 || r.color[3]==0 || r.path->empty()) continue;
    put(i); put(U(r.rule));
    auto m=r.transform;
    for(float x:{m.a,m.b,m.c,m.d,m.e,m.f}) real(x);
    auto& v=r.path->verbs();
    auto& p=r.path->points();
    check(v.size()<UINT32_MAX && p.size()<UINT32_MAX,"source length");
    put(U(v.size())); add(v.data(),v.size());
    put(U(p.size()));
    for(auto q:p) { real(q.x); real(q.y); }
  }
  Key k;
  blake3_hasher_finalize(&h,k.content.data(),k.content.size());
  return k;
}
struct Image {
  std::array<U,16> meta{};
  std::vector<U> words;
  bool operator==(const Image&) const=default;
  N bytes() const { return 4*words.size(); }
  N charge() const { return (bytes()+255)&~N(255); }
};
Image cold(const DisplayList& d,const std::vector<U>& track) {
  Mix m;
  Price c;
  m.build(m.parts[0],d,track,0,c);
  Pages p;
  p.bind(m.parts,true);
  Image r;
  for(auto src:{static_cast<const std::vector<U>*>(&p.prefix),p.data[0],p.data[1]}) {
    r.words.insert(r.words.end(),src->begin(),src->end());
  }
  r.meta={U(p.prefix.size()/2),p.base[1],p.base[2]};
  return r;
}
// Distinguish mandatory rejection from a premature grant while an
// older generation is held. This is arithmetic, not a store policy.
struct Answer { bool ok; const char* reason; N peak; };
Answer room(N budget,N held,const Image& miss,bool staged) {
  check(held<=budget,"inconsistent trace");
  const N n=miss.charge();
  if(!n || n>budget-held) return {false,"range",held};
  if(staged && n>budget-held-n) return {false,"staging",held+n};
  return {true,"published",held+n+(staged?n:0)};
}
void run() {
  const sheet::Program s;
  const auto& track=s.track;
  auto orig=s.bind(sheet::at(0,false,false),false);
  N keyBytes=0;
  auto key=describe(orig,track,keyBytes);
  auto a=cold(orig,track);
  check(a.bytes()>0 && sizeof(a.meta)==64,"bad extent");
  N all=0;
  for(bool edit:{false,true}) for(U j=0;j<sheet::panels;++j) {
    U i=edit?(7*j+1)%sheet::panels:j;
    auto d=s.bind(sheet::at(i,edit,false),false);
    check(describe(d,track,all)==key,"unnecessary miss");
    check(cold(d,track)==a,"same key rebuilt different bytes");
  }
  auto repaint=orig;
  repaint.draws[1].color={0,.25f,0,.25f};
  repaint.draws[1].entity=0;
  N probes=0;
  check(describe(repaint,track,probes)==key && cold(repaint,track)==a,"paint leaked into geometry");
  auto moved=orig;
  moved.draws[1].transform.e+=.5f;
  auto b=cold(moved,track);
  check(describe(moved,track,probes)!=key && b!=a,"stale static transform");
  auto disabled=orig;
  disabled.draws[1].color={};
  check(describe(disabled,track,probes)!=key && cold(disabled,track)!=a,"stale activation");
  auto path=orig;
  auto newShape=rect(38.25f,379.125f,33.f,38.25f);
  path.draws[1].path=&newShape;
  check(describe(path,track,probes)!=key && cold(path,track)!=a,"stale path");
  auto placement=track;
  placement[1]=1;
  check(describe(orig,placement,probes)!=key && cold(orig,placement)!=a,"stale membership");
  auto other=key;
  ++other.version; check(other!=key,"version");
  other=key; ++other.usage; check(other!=key,"usage");
  other=key; other.layout+=".test"; check(other!=key,"layout");

  for(bool staged:{false,true}) {
    N need=b.charge()*(1+N(staged));
    auto ok=room(need,0,b,staged),shortage=room(need-1,0,b,staged);
    auto held=room(need,a.charge(),b,staged);
    auto together=room(need+a.charge(),a.charge(),b,staged);
    check(!held.ok && ok.ok && together.ok && together.peak==need+a.charge(),"ignored held generation");
    check(!shortage.ok && !std::strcmp(shortage.reason,staged?"staging":"range"),"wrong refusal boundary");
    std::cout<<(staged?"staged":"mapped")<<'\t'<<keyBytes<<'\t'<<all<<'\t'<<a.meta[0]
             <<'\t'<<a.meta[1]<<'\t'<<a.meta[2]-a.meta[1]<<'\t'<<a.bytes()<<'\t'<<a.charge()
             <<'\t'<<b.bytes()<<'\t'<<b.charge()<<'\t'<<ok.peak<<'\t'<<together.peak
             <<'\t'<<shortage.reason<<'\t'<<held.reason<<std::endl;
  }
}
}
