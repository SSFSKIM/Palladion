#pragma once
// REPEAT1. Cache a scalar light response, not a normal distribution.
// UV windows on eight repeats of one chart. Input stream includes
// the surviving windows; no credit for culling or visibility.
namespace repeat_test {
constexpr int repeats=8,cols=8,stride=8,width=cols*repeats,frames=48;
constexpr double span=.36;
const V base=V{.08,.09,.11}*(.18*.96+.04);
V direction(double y){return normalize({sin(.94),y,cos(.94)});}
V shadeAt(V s,V l,V v){return shade(mat(.35),normal(s),v,l).total();}
struct Table {
    Area<1,float> plane;
    long positive=0;
    void build(const Map& m,V l,V v){
        plane.previous={};positive=0;
        for(int y=0;y<N;y++)for(int x=0;x<N;x++){
            positive+=dot(normal(m.s[y*N+x]),l)>0;
            V c=shadeAt(m.s[y*N+x],l,v);
            // .18 grey dielectric, single light. Its directional
            // contribution has the lamp chromaticity at every texel.
            double p=(c.x-base.x)/E.x;
            assert(peak(c-(base+E*p))<1e-10);
            plane.push(x,y,{p});
        }
    }
    double get(Box b)const{return plane.mean(b)[0];}
};
struct Score {
    long n=0,err=0,risky=0,temporal=0;
    double top=0,energy=0,jumps=0;
    array<V,width*stride> previous{};
    void add(V a,V b,int key,int frame){
        V x=film(a),y=film(b),d=y-x;energy+=dot2(d);
        double p=peak(quant(x)-quant(y));
        err+=p>0;risky+=p>1;top=max(top,peak(d));++n;
        if(frame){jumps+=dot2(previous[key]-d);++temporal;}
        previous[key]=d;
    }
    void print(const char* label)const{
        cout<<label<<" n "<<n<<" rms "<<sqrt(energy/(3*n))<<" peak "<<top
            <<" adjacent "<<sqrt(jumps/(3*temporal))<<" wrong "<<err<<" gt1 "<<risky<<endl;
    }
};
template<class F> void overlaps(Box b,F f){
    double sum=0;
    for(int y=int(b.y);y<b.y+b.h;y++)for(int x=int(b.x);x<b.x+b.w;x++){
        double a=(min(b.x+b.w,x+1.)-max(b.x,double(x)))
                *(min(b.y+b.h,y+1.)-max(b.y,double(y)))/(b.w*b.h);
        f(y*N+x,a);sum+=a;
    }
    assert(abs(sum-1)<1e-12);
}
struct Work {
    long sites=0,tests=0,unique=0,lit=0,unionLit=0,bakedLit=0;
    Score shared,fan,point,tableCheck,power,stale;
};
void run(const Map& m,bool sparse,bool varies){
    Work w;
    auto middle=direction(0);
    Table one,prior;
    array<Table,5> fan;
    // Cache per (column-view, texel); count discoveries by first touch
    // in each fresh pose. Here columns are contiguous, so recycle a
    // single table at view boundaries instead of retaining all views.
    vector<int> stamps(N*N,-1);
    vector<V> saved(N*N);
    double minNV=1;
    for(int t=0;t<frames;t++){
        double p=tau*t/frames;
        V h=normal(slope(2*sin(p))),lamp=h*(2*dot(h,middle))-middle;
        assert(lamp.z>0);
        if(t)prior=one;
        one.build(m,lamp,middle);
        w.bakedLit+=one.positive;
        if(varies)for(int j=0;j<5;j++)fan[j].build(m,lamp,direction(span*(j*.5-1)));
        for(int col=0;col<width;col++){
            int rep=col/cols;
            double u=(col+.5)/width;
            V v=varies?direction(span*(2*u-1)):middle;
            int version=t*width+(varies?col:0);
            for(int row=0;row<stride;row++){
                if(sparse&&(col%cols!=((rep*5)%cols)||row!=(rep*3)%stride))continue;
                ++w.sites;
                int index=col*stride+row;
                Box b{2.5+1.5*sin(p+1.3*rep)+7.3*(col%cols),
                      2.5+1.5*cos(2*p-1.7*rep)+7.3*row,7.3,7.3};
                V goal{},reuse{};
                overlaps(b,[&](int k,double a){
                    V s=m.s[k];V n=normal(s);minNV=min(minNV,dot(n,v));
                    ++w.tests;w.lit+=dot(n,lamp)>0;
                    V c=shadeAt(s,lamp,v);
                    goal=goal+c*a;
                    if(stamps[k]!=version){
                        stamps[k]=version;++w.unique;w.unionLit+=dot(n,lamp)>0;
                        saved[k]=c;
                    }
                    reuse=reuse+saved[k]*a;
                });
                assert(!peak(reuse-goal));
                double y=one.get(b);
                V common=base+E*y;
                w.shared.add(goal,common,index,t);
                // Separate precision and invalidation controls use the
                // reference at the central view on this very footprint.
                V truth{};
                if(!varies)truth=goal;
                else overlaps(b,[&](int k,double a){truth=truth+shadeAt(m.s[k],lamp,middle)*a;});
                w.tableCheck.add(truth,common,index,t);
                w.power.add(base+(truth-base)*2,base+E*(2*y),index,t);
                if(t)w.stale.add(truth,base+E*prior.get(b),index,t-1);
                if(varies){
                    double q=4*u;
                    int j=int(q);double frac=q-j;
                    double est=(1-frac)*fan[j].get(b)+frac*fan[j+1].get(b);
                    w.fan.add(goal,base+E*est,index,t);
                }
                V naive{};
                for(int k=0;k<8;k++){
                    int rev=((k&1)<<2)|(k&2)|((k&4)>>2);
                    int x=int(b.x+b.w*((k+.5)/8)),y0=int(b.y+b.h*((rev+.5)/8));
                    naive=naive+shadeAt(m.s[y0*N+x],lamp,v)/8;
                }
                w.point.add(goal,naive,index,t);
            }
        }
    }
    assert(minNV>0&&w.tableCheck.top<.01);
    cout<<"sparse "<<sparse<<" fan "<<varies<<" sites "<<w.sites<<" minNV "<<minNV
        <<" direct "<<w.tests<<" positive "<<w.lit<<" union "<<w.unique<<" unionPositive "<<w.unionLit
        <<" bake "<<frames*N*N<<" bakePositive "<<w.bakedLit<<" fanBake "<<5*frames*N*N
        <<" point "<<w.sites*8<<endl;
    w.shared.print("single");
    if(varies)w.fan.print("interpolated");
    w.point.print("points8");w.tableCheck.print("precision");
    w.power.print("gain2");w.stale.print("stale");
}
}
void repeatStudy(){
    cout<<setprecision(9);
    Map map(true);
    for(bool sparse:{false,true})for(bool fan:{false,true})repeat_test::run(map,sparse,fan);
}
