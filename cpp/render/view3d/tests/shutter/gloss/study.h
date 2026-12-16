#pragma once
#include "variants.h"

struct Site { int w,x,y;const char* name; };
const Site sites[]={
    {320,160,90,"center"},{320,61,72,"band"},{320,114,126,"interior"},
    {320,212,56,"rim"},{320,134,63,"flash"},{320,175,105,"shared"},
    {320,136,113,"lamp"},{1920,960,540,"hdcenter"},{1920,720,447,"hdband"},
    {1920,1286,359,"hdrim"},{1920,806,379,"hdflash"},{1920,820,362,"hdselect"}
};
struct Layered {
    array<Film,28> layer;
    Film total() const {
        Film a;
        for(auto x:layer) a.add(x,1);
        return a;
    }
    // Use sparse post-order visible masses with dense mean radiance
    // per draw and facing. If a bin has no dense support, attribute
    // that entire appearance to visibility rather than fabricating a mean.
    Film transfer(const Layered& dense) const {
        Film a;
        for(int j=0;j<28;j++){
            auto b=dense.layer[j];
            if(b.w>0) a.add(b,layer[j].w/b.w);
            else a.add(layer[j],1);
        }
        return a;
    }
};
using Pair=array<Layered,2>;
Pair reference(const Camera& cam,Site s,const vector<Face>& faces,int n,int shift=0){
    Stack stack;
    Pair out{};
    auto sample=[&](double x,double y,double wt){
        auto ray=cam.ray(s.x+x,s.y+y);
        stackAt(faces,ray,true,stack);
        V v=normalize(ray)*(-1);
        double trans=1;
        for(auto h:stack){
            auto& f=faces[h.at];
            double alpha=f.draw->m.opacity;
            for(int k=0;k<2;k++){
                auto l=shade(material(f,k),h.normal,v);
                out[k].layer[2*h.draw+f.front].add({l.total(),1},trans*alpha*wt);
            }
            trans*=1-alpha;
            if(!trans) break;
        }
    };
    if(!n) for(int i=0;i<4;i++) sample(dx[i],dy[i],.25);
    else if(n<0){
        // Fibonacci lattices decorrelate axis-aligned edges from the
        // midpoint grid. Keep phases identical for equal physical times.
        n=-n;
        int stride=n==1597?987:n==4181?2584:n==17711?10946:n==46368?28657:0;
        assert(stride && gcd(stride,n)==1);
        double a=fmod(.13+shift*.7548776662466927,1.);
        double b=fmod(.57+shift*.5698402909980532,1.);
        for(int i=0,j=0;i<n;i++,j=(j+stride)%n)
            sample((i+a)/n,(j+b)/n,1./n);
    }
    else for(int y=0;y<n;y++) for(int x=0;x<n;x++)
        sample((x+.5)/n,(y+.5)/n,1./(n*n));
    return out;
}
struct Trial {
    Pixel left,mid,temporal;
    Film transfer,denseLeft,coarseLeft,fine,spaceHalf,timeHalf,midDense;
};
array<Trial,2> trial(const World& w,Site s,int frame,int spatial,int times){
    array<Trial,2> out{};
    Inputs in;
    for(int j=0;j<8;j++){
        Camera cam(w,s.w,frame+.5*j/8);
        in.collect(cam,s.x,s.y);
        Pair direct=reference(cam,s,in.faces,0);
        Pair a=reference(cam,s,in.faces,spatial?spatial*2:-17711,j);
        Pair b=reference(cam,s,in.faces,spatial?spatial*4:-46368,j);
        for(int k=0;k<2;k++){
            Pixel p=estimate(in,cam,s.x,s.y,k);
            Film f=direct[k].total();
            assert(abs(p.f[Sample].w-f.w)<1e-10 && peak(f.L-p.f[Sample].L)<1e-6);
            out[k].left.add(p,.125);
            out[k].transfer.add(direct[k].transfer(b[k]),.125);
            out[k].coarseLeft.add(a[k].total(),.125);
            out[k].denseLeft.add(b[k].total(),.125);
        }
        Camera mid(w,s.w,frame+.5*(j+.5)/8);
        in.collect(mid,s.x,s.y);
        auto d=reference(mid,s,in.faces,spatial?spatial*2:-17711,j);
        for(int k=0;k<2;k++){
            out[k].mid.add(estimate(in,mid,s.x,s.y,k),.125);
            out[k].midDense.add(d[k].total(),.125);
        }
    }
    for(int j=0;j<times;j++){
        Camera cam(w,s.w,frame+.5*(j+.5)/times);
        in.collect(cam,s.x,s.y);
        auto a=reference(cam,s,in.faces,spatial?spatial:-4181,2*j+1);
        auto b=reference(cam,s,in.faces,spatial?spatial/2:-1597,2*j+1);
        for(int k=0;k<2;k++){
            out[k].temporal.add(estimate(in,cam,s.x,s.y,k),1./times);
            out[k].fine.add(a[k].total(),1./times);
            out[k].spaceHalf.add(b[k].total(),1./times);
        }
    }
    for(int j=0;j<times/2;j++){
        Camera cam(w,s.w,frame+(j+.5)/times);
        cam.collect(s.x,s.y,in.faces);
        auto a=reference(cam,s,in.faces,spatial?spatial:-4181,4*j+2);
        for(int k=0;k<2;k++) out[k].timeHalf.add(a[k].total(),2./times);
    }
    return out;
}
struct Metric {
    double sum=0,worst=0,delta=0,raw=0;
    V prior{};
    int n=0,pairs=0;
    void add(Film a,Film b,bool first){
        V e=a.code()-b.code();
        assert(isfinite(dot2(e)));
        if(!first) {delta+=dot2(e-prior)/3; pairs++;}
        n++;
        prior=e; sum+=dot2(e)/3; worst=max(worst,peak(e)); raw+=dot2(a.L-b.L)/3;
    }
    void print(string name) const {
        cout<<name<<" "<<sqrt(sum/n)<<" "<<worst<<" "<<sqrt(delta/max(1,pairs))
            <<" "<<sqrt(raw/n)<<"\n";
    }
};
const char* comparisons[]={"C-S","spec-S","first-S","A-S","W-S","sel-S","maskD-S","D-S",
    "S-F","F-L","S-L","L-Q","C-Q","A-Q","S-Q","mid-Q","midDense-Q","denseTimeC-S","denseTimeS-Q",
    "spaceHalf","timeHalf","leftHalf"};
struct Metrics {
    array<Metric,size(comparisons)> m;
    void add(const Trial& t,bool first){
        int i=0;
        auto compare=[&](Film a,Film b){m.at(i++).add(a,b,first);};
        auto f=t.left.f;
        for(int j=0;j<Sample;j++) compare(f[j],f[Sample]);
        compare(f[Sample],t.transfer);
        compare(t.transfer,t.denseLeft);
        compare(f[Sample],t.denseLeft);
        compare(t.denseLeft,t.fine);
        for(int j:{Center,Mean,Sample}) compare(f[j],t.fine);
        compare(t.mid.f[Sample],t.fine);
        compare(t.midDense,t.fine);
        compare(t.temporal.f[Center],t.temporal.f[Sample]);
        compare(t.temporal.f[Sample],t.fine);
        compare(t.spaceHalf,t.fine);
        compare(t.timeHalf,t.fine);
        compare(t.coarseLeft,t.denseLeft);
        assert(i==int(m.size()));
    }
    void report(string name,int k) const {
        cout<<"site "<<name<<" stress="<<k<<" n="<<m[0].n<<"\n";
        for(size_t i=0;i<m.size();i++) m[i].print(comparisons[i]);
        cout<<flush;
    }
};
void study(const World& w,int size,int times,int start,int end){
    assert((size==0 || size>=4) && size%2==0 && times>=16 && times%2==0);
    assert(start>=0 && start<end && end<=int(std::size(sites)));
    Metrics all[2];
    cout<<"spatial="<<(size?to_string(size):"fib4181")<<" times="<<times<<" frames=15..19 rms peak adjacent rawRms"<<endl;
    for(int i=start;i<end;i++){
        auto s=sites[i];
        Metrics item[2];
        for(int j=15;j<=19;j++){
            auto t=trial(w,s,j,size,times);
            for(int k=0;k<2;k++) {
                all[k].add(t[k],j==15);item[k].add(t[k],j==15);
            }
        }
        for(int k=0;k<2;k++) item[k].report(s.name,k);
    }
    for(int k=0;k<2;k++) all[k].report("all",k);
}
