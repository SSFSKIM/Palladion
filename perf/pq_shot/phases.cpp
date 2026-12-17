// Retain phase-specific samples of the primitive, not every quadratic.
// A missing phase rejects the query, it is never rounded into agreement.
#define ENDPOINT_STUDY
#include "rigid.cpp"
namespace cam::rigid {
constexpr U literal=1u<<31,block=16;
struct Prices {
  Cost build;
  L grid=0,irregular=0,shared=0,constant=0,blocks=0,expand=0,steps=0;
  L body=0,capacity=0,rowPeak=0;
};
struct Meter {
  Cost direct;
  L moves=0,queries=0,constant=0,literalReads=0,indirect=0,ambient=0,hold=0;
  Error forced;
};
struct Cursor {
  size_t i=0;
  const Piece* advance(const Curve& c,double x,L& moves) {
    while(i<c.parts.size() && x>=c.parts[i].start) {++i;++moves;}
    if(!i || x>=c.last) return nullptr;
    return &c.parts[i-1];
  }
};
struct Directory {
  vector<U> head,body;
  vector<V> at,held;
  void build(vector<U>& slots,Prices& z) {
    for(U i=0;i<slots.size();i+=block) {
      auto first=slots.begin()+i,end=slots.begin()+min<size_t>(slots.size(),i+block);
      ++z.blocks;
      if(all_of(first,end,[&](U v){return v==*first;}) && !(*first&literal)) {
        head.push_back(*first);
      } else {
        ++z.expand;
        head.push_back(literal|U(body.size()));
        body.insert(body.end(),first,end);
      }
    }
    z.body+=4*(head.size()+body.size())+sizeof(V)*(at.size()+held.size());
    z.capacity+=4*(head.capacity()+body.capacity())+sizeof(V)*(at.capacity()+held.capacity());
  }
  U lookup(U i,Meter& z) const {
    U k=head.at(i/block);
    if(!(k&literal)) return k;
    ++z.indirect;
    return body.at((k^literal)+i%block);
  }
};
struct Linear {double start,width;V prefix,slope;};
static V response(const Piece* p,double x,const V& bg) {
  V v;
  for(int j=0;j<3;++j) v[j]=decode(p?p->q[j].value((x-p->start)/p->width):bg[j]);
  return v;
}
struct Cache {
  int base;
  double first,last;
  V bg,tail;
  Directory phase[2];
  vector<Linear> common;
  static bool accepts(const Motion& m) {
    // Fixed dyadic contract in this experiment. Check once for a view.
    for(auto l:m.legs) for(double t:{l.from,l.to}) {
      double f=ceil(t)-t;
      if(f!=.125 && f!=.625) return false;
      if(l.from==l.to && f!=.125) return false;
    }
    return true;
  }
  Cache(const Curve& c,Prices& z):first(c.parts.empty()?0:c.parts[0].start),last(c.last),tail(c.tail) {
    for(int j=0;j<3;++j) bg[j]=decode(c.bg[j]);
    base=int(floor(first));int n=int(ceil(last))-base;
    assert(n>=0 && n<32768);
    z.grid+=n;
    L begin=z.capacity;
    vector<U> ref(c.parts.size(),UINT32_MAX);
    vector<U> slots(n);
    for(int j=0;j<2;++j) {
      auto& grid=phase[j];
      Cursor it;
      for(int k=0;k<n;++k) {
        double x=base+k+(j?.625:.125);
        auto p=it.advance(c,x,z.steps);
        if(!p) { slots[k]=0;continue; } // outside checked before lookup
        bool flat=all_of(p->q.begin(),p->q.end(),[](Quad t){return !t.b && !t.c;});
        if(flat) {
          U& id=ref[p-c.parts.data()];
          if(id==UINT32_MAX) {
            id=U(common.size());
            common.push_back({p->start,p->width,p->prefix,response(p,x,c.bg)});
          }
          slots[k]=id;++z.constant;
        } else {
          ++z.irregular;
          slots[k]=U(grid.at.size())|literal;
          grid.at.push_back(c.energyAt(x,p,z.build));
          if(!j) grid.held.push_back(response(p,x,c.bg));
        }
      }
      grid.build(slots,z);
    }
    z.shared+=common.size();
    z.body+=common.size()*sizeof(Linear);
    z.capacity+=common.capacity()*sizeof(Linear);
    z.rowPeak=max(z.rowPeak,z.capacity-begin);
  }
  V read(double x,bool hold,Meter& z) const {
    ++z.queries;z.hold+=hold;
    V v{};
    if(x<first || x>=last) {
      ++z.ambient;
      if(hold) return bg;
      for(int j=0;j<3;++j) v[j]=(x>=last?tail[j]:0)+(x-(x>=last?last:first))*bg[j];
      return v;
    }
    int k=int(floor(x));
    auto& table=phase[x-k==.625];
    U code=table.lookup(U(k-base),z);
    if(code&literal) {
      ++z.literalReads;
      return hold?table.held.at(code^literal):table.at.at(code^literal);
    }
    ++z.constant;
    auto& p=common.at(code);
    if(hold) return p.slope;
    double t=clamp((x-p.start)/p.width,0.,1.);
    for(int j=0;j<3;++j) v[j]=p.prefix[j]+p.width*(t*p.slope[j]);
    return v;
  }
};
template<class Lookup> static V evaluate(int x,const Motion& m,Lookup get) {
  V sum{};int next=0;
  for(auto [a,b,t]:m.legs) {
    double lo=x-max(a,b),hi=x-min(a,b);
    if(lo==hi) {
      V v=get(lo,true,next++);
      for(int j=0;j<3;++j) sum[j]+=t*v[j];
    } else {
      V u=get(lo,false,next++);
      V v=get(hi,false,next++);
      for(int j=0;j<3;++j) sum[j]+=t*(v[j]-u[j])/(hi-lo);
    }
  }
  return codes(sum);
}
static void track(const Source& s,const char* name) {
  cout<<"plate="<<name<<endl;
  auto mesh=[&](){Atlas a(s,1);return Planar(a);}();
  auto rows=gather(mesh,s.w,s.h);
  vector<Motion> moves{
    {"short",{{.375,8.875,1}}},
    {"long",{{.375,127.875,1}}},
    {"turn",{{.375,17.875,.25},{17.875,-2.125,.625},{-2.125,-2.125,.125}}},
    {"sameSpeed",{{41.375,49.875,1}}},
    {"newPhase",{{.375+1./1024,8.875+1./1024,1}}}
  };
  vector<Meter> costs(moves.size());
  vector<Pixels> out(moves.size(),Pixels(s.w*s.h));
  V bg{};
  for(int j=0;j<3;++j) bg[j]=double(mesh.bg[j])/one;
  Prices z;Cost cold;
  L verified=0,reused=0,unseen=0;
  for(int y=0;y<s.h;++y) {
    Curve c(bg,rows[y],cold);
    Cache bank(c,z);
    for(size_t i=0;i<moves.size();++i) {
      auto& m=moves[i];auto& t=costs[i];
      bool accept=Cache::accepts(m);
      assert(accept==(i!=4));
      array<Cursor,5> cursor{};
      auto fresh=[&](double u,bool hold,int j){
        auto p=cursor[j].advance(c,u,t.moves);
        return hold?response(p,u,bg):c.energyAt(u,p,t.direct);
      };
      auto warm=[&](double u,bool hold,int){return bank.read(u,hold,t);};
      for(int x=0;x<s.w;++x) {
        V direct=evaluate(x,m,fresh);
        V answer=direct;
        if(accept) {
          answer=evaluate(x,m,warm);
          for(int k=0;k<3;++k) assert(bit_cast<L>(direct[k])==bit_cast<L>(answer[k]));
          ++verified;
        } else {
          // Negative control: pretending the nearest phase was a hit.
          V wrong=evaluate(x,moves.front(),warm);
          t.forced.add(wrong,direct,x);
          ++unseen;
        }
        if(x%127==0) {
          Cost validation;
          assert(expose(c,x,m,validation)==answer);
        }
        U at=y*s.w+x;
        out[i][at]=packed(answer);
        if(i==3 && x>=41) {
          assert(out[0][at-41]==out[i][at]);++reused;
        }
      }
    }
  }
  cout<<name<<" prefix="<<cold.bytes<<" rows="<<s.h<<" rowHeaders="<<s.h*sizeof(Cache)
      <<" k="<<z.grid<<" flat="<<z.constant<<" nonlinear="<<z.irregular<<" descriptors="<<z.shared
      <<" blocks="<<z.blocks<<" mixed="<<z.expand<<" denseB="<<z.grid*3*sizeof(V)
      <<" cacheB="<<z.body<<" capacityB="<<z.capacity<<" peakRowB="<<z.rowPeak
      <<" steps="<<z.steps<<" buildPoints="<<z.build.powers<<" checked="<<verified<<" scroll="<<reused
      <<" misses="<<unseen<<endl;
  for(size_t i=0;i<moves.size();++i) {
    auto& t=costs[i];L hash=0;
    for(U w:out[i]) hash=hash*65537+w;
    cout<<name<<" path="<<moves[i].name<<" served="<<Cache::accepts(moves[i])<<" cursor="<<t.moves
        <<" points="<<t.direct.powers<<" constant="<<t.direct.constant<<" reads="<<t.queries
        <<" background="<<t.ambient<<" hold="<<t.hold<<" common="<<t.constant
        <<" values="<<t.literalReads<<" gather="<<t.indirect<<" bytes="<<out[i].size()*4<<" hash="<<hash;
    if(i==4) t.forced.show("wrongPhase");
    cout<<endl;
  }
}
} // namespace cam::rigid
int main(int argc,char** argv) {
  assert(argc==3);
  for(int arg:{1,2}) {
    cam::Source s(1920,1080);s.prepare(List(argv[arg]),51);
    cam::rigid::track(s,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
