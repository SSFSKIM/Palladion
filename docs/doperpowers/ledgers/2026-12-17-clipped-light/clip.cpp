// CLIP1: all variants use the same moving silhouette and eight poses.
// Separate the value of analytic area from the value of new shading.
#include "../2026-12-17-shot-ggx/film.h"
struct P {
    double x,y;
    P operator+(P p)const{return {x+p.x,y+p.y};}
    P operator-(P p)const{return {x-p.x,y-p.y};}
    P operator*(double d)const{return {x*d,y*d};}
};
double det(P a,P b){return a.x*b.y-a.y*b.x;}
using Poly=vector<P>;
template<class F> Poly clip(const Poly& p,F d,long& tests){
    Poly result;
    if(p.empty())return result;
    P a=p.back();
    double da=d(a);++tests;
    for(P b:p){
        double db=d(b);++tests;
        if((da<0)!=(db<0))result.push_back(a+(b-a)*(da/(da-db)));
        if(db>=0)result.push_back(b);
        a=b;da=db;
    }
    return result;
}
template<class F> void fan(const Poly& p,F fn){
    for(size_t i=2;i<p.size();i++){
        P a=p[0],b=p[i-1],c=p[i];
        double w=.5*det(b-a,c-a);
        assert(w>=-1e-12);
        if(w>0)fn(a,b,c,w);
    }
}
struct Region{
    double area=0;
    P centre{};
    explicit Region(const Poly& p){
        fan(p,[&](P a,P b,P c,double w){area+=w;centre=centre+(a+b+c)*(w/3);});
        if(area)centre=centre*(1/area);
    }
};
struct Node{double t,w;};
vector<Node> gauss(int n){
    vector<Node> rule;
    for(int i=0;i<n;i++){
        double z=cos(kPi*(i+.75)/(n+.5)),dp=0;
        for(int it=0;it<16;it++){
            double p=1,q=0;
            for(int j=1;j<=n;j++){
                double r=q;q=p;p=((2*j-1)*z*q-(j-1)*r)/j;
            }
            dp=n*(q-z*p)/(1-z*z);
            if(abs(p/dp)<2e-16)break;
            z-=p/dp;
        }
        rule.push_back({(1+z)*.5,1/((1-z*z)*dp*dp)});
    }
    return rule;
}
const auto low=gauss(18),high=gauss(36);
constexpr int first=-3,last=3,T=8;
constexpr double focal=247.27298;
constexpr V eye{0,0,1},wall{.008,.012,.018};
constexpr P samples[]={{.375,.125},{.875,.375},{.125,.625},{.625,.875}};
constexpr P tri[]={{-4.4,-3.6},{5.4,-2.5},{-1.2,5.75}};
constexpr double depth[]={4.,4.13,4.06};
enum Kind {Constant,ViewOnly,Broad,Gloss,Horizon};
const char* names[]={"flatOrtho","flatPerspective","smooth35","smooth15","terminator"};
struct Pose {
    P a,b,c;
    V na,nb,nc;
    Kind kind;
    Material mat;
    double gain,den;
    V lamp,opening;
    Pose(Kind k,int f,int j):kind(k){
        double time=f+j/16.;
        P delta{.54*time,1.33*time};
        a=tri[0]+delta;b=tri[1]+delta;c=tri[2]+delta;
        den=det(b-a,c-a);
        auto vertex=[&](P p){
            return k<=ViewOnly?eye:normalize(V{.062*p.x,-.062*p.y,1});
        };
        na=vertex(tri[0]);nb=vertex(tri[1]);nc=vertex(tri[2]);
        mat={{.065,.12,.17},{},1,k==Gloss?.15:k<=ViewOnly?.065:.35};
        gain=k<=ViewOnly?.004:k==Gloss?.20:1.;
        if(k==Horizon)mat.base={.65,.52,.18};
        auto light=[&](double t){
            if(k==Horizon)return normalize(V{1,.04,-.02+.018*t});
            if(k<=ViewOnly)return normalize(V{0,.002*t,1});
            // Aim the mid-shot light near the moving lower-index edge.
            V h=normalize(na*(.53/depth[0])+nb*(.45/depth[1])+nc*(.02/depth[2]));
            return normalize(h*(2*h.z)-eye+V{.021*t,-.011*t,0});
        };
        lamp=light(time);opening=light(f);
    }
    V bary(P p)const{
        double j=det(p-a,c-a)/den,k=det(b-a,p-a)/den;
        return {1-j-k,j,k};
    }
    V weights(P p)const{
        V w=bary(p);
        return kind==Constant?w:V{w.x/depth[0],w.y/depth[1],w.z/depth[2]};
    }
    V raw(P p,bool screen=false)const{
        auto w=screen?bary(p):weights(p);
        return na*w.x+nb*w.y+nc*w.z;
    }
    V view(P p)const{return kind==Constant?eye:normalize({-p.x,p.y,focal});}
    V value(V n,V v,V l)const{return shade(mat,n,v,l).total()*gain;}
    V at(P p)const{return value(normalize(raw(p)),view(p),lamp);}
    V env()const{return value(eye,eye,eye*(-1));}
};
struct Work {
    long pixels=0,clipTests=0,partial=0,full=0,missing=0,allFour=0,vertices=0;
    long horizonTests=0,dark=0,cross=0,lit=0,fanQueries=0,chosen=0,chosenCost=0,cone=0;
    long oracle=0;
    double area=0,missingArea=0,areaCheck=0,maxMissing=0,affineCheck=0,darkCheck=0,fullCheck=0;
    void report()const{
        cout<<"clipPixels "<<pixels<<" tests "<<clipTests<<" full "<<full<<" partial "<<partial
            <<" vertices "<<vertices<<" missing "<<missing<<" four "<<allFour
            <<" area "<<area<<" missingArea "<<missingArea<<" maxMissing "<<maxMissing
            <<" check "<<areaCheck<<" affine "<<affineCheck<<" fullRefLinear "<<fullCheck<<endl;
        cout<<"horizonTests "<<horizonTests<<" dark "<<dark<<" cut "<<cross<<" lit "<<lit
            <<" darkCheck "<<darkCheck<<" quadratic "<<fanQueries<<" coneVertices "<<cone
            <<" chosen "<<chosen<<" chosenCost "<<chosenCost<<" refCalls "<<oracle<<endl;
    }
};
V oracle(const Pose& s,const Poly& p,const vector<Node>& rule,Work& w){
    V y{};
    fan(p,[&](P a,P b,P c,double area){
        for(auto u:rule)for(auto v:rule){
            P x=a+(b-a)*u.t+(c-a)*((1-u.t)*v.t);
            y=y+s.at(x)*(area*2*(1-u.t)*u.w*v.w);++w.oracle;
        }
    });
    return y;
}
V quadratic(const Pose& s,const Poly& p,Work& w){
    V y{};
    fan(p,[&](P a,P b,P c,double area){
        auto z=(a+b+c)*(1./6);
        for(P x:{a,b,c})y=y+s.at(z+x*.5)*(area/3);
        w.fanQueries+=3;
    });
    return y;
}
// Heuristic only: variation across the lit part relative to roughness,
// with a near-half-vector check. No vertex lighting or sample lookup.
bool choose(const Pose& s,const Poly& p,P g,Work& w){
    V n=normalize(s.raw(g)),v=s.view(g),h=normalize(s.lamp+v);
    double d=0;
    for(P x:p){
        V q=normalize(s.lamp+s.view(x));
        d=max(d,sqrt(dot2(normalize(s.raw(x))-n))+sqrt(dot2(q-h)));
        ++w.cone;
    }
    double alpha=sq(s.mat.rough);
    return d>.35*alpha&&sqrt(dot2(n-h))<d+3*alpha;
}
enum Arm {MS,Drop,Reuse,Centre,Normal,ViewAt,ScreenN,Stale,Centroid,Vertex,Split,Quad,Local,Coarse,Truth,AllFresh,Count};
const char* label[]={"four","drop","reuse","centre","normalOnly","viewOnly","screenN","openingL",
    "centroid","vertex","split","quadratic","local","coarse","truth","allFresh"};
struct Pixel {
    V out[Count]{};
    bool edge=false,missing=false;
    void pose(const Pose& s,int x,int y,Work& w,double& total){
        P o{x+.5,y+.5};
        ++w.pixels;
        Poly p{s.a,s.b,s.c};
        p=clip(p,[&](P z){return z.x-x;},w.clipTests);
        p=clip(p,[&](P z){return x+1-z.x;},w.clipTests);
        p=clip(p,[&](P z){return z.y-y;},w.clipTests);
        p=clip(p,[&](P z){return y+1-z.y;},w.clipTests);
        Region r(p);
        double area=r.area;
        total+=area;
        if(area<1e-13){
            for(auto& v:out)v=v+wall;
            return;
        }
        int hits=0;
        for(auto z:samples){
            V q=s.bary(P{double(x),double(y)}+z);
            hits+=min({q.x,q.y,q.z})>=0;
        }
        // On the whole clipped region dot(raw normal, light) is affine.
        // Split this half-plane once; its dark complement has constant light.
        long tests=0;
        Poly lit=clip(p,[&](P z){return dot(s.raw(z),s.lamp);},tests);
        Region l(lit);
        double bright=l.area;
        assert(bright<=area+1e-10);
        V dark=s.env()*(area-bright);
        V ref=dark+oracle(s,lit,high,w);
        V prev=dark+oracle(s,lit,low,w);
        V existing=s.at(o);
        if(area>=1-1e-12){
            assert(hits==4);
            ++w.full;
            w.fullCheck=max(w.fullCheck,peak(ref-prev));
            for(int i=0;i<Count;i++)out[i]=out[i]+(i==AllFresh?ref:existing);
            return;
        }
        edge=true;++w.partial;w.vertices+=p.size();w.area+=area;
        if(!hits){missing=true;++w.missing;w.missingArea+=area;w.maxMissing=max(w.maxMissing,area);}
        if(hits==4)++w.allFour;
        w.horizonTests+=tests;
        V bg=wall*(1-area),cn=normalize(s.raw(r.centre)),cv=s.view(r.centre);
        V centroid=s.value(cn,cv,s.lamp);
        // Vertex lighting is perspective-interpolated at the area centroid.
        V u=s.weights(r.centre);
        V shadeVerts=(s.at(s.a)*u.x+s.at(s.b)*u.y+s.at(s.c)*u.z)/(u.x+u.y+u.z);
        V cut=dark,fresh=dark,local=dark;
        if(!bright){
            ++w.dark;
            for(auto z:p)w.darkCheck=max(w.darkCheck,peak(s.at(z)-s.env()));
        }else{
            if(bright<area-1e-12)++w.cross;
            ++w.lit;
            long base=w.fanQueries;
            V q=quadratic(s,lit,w);
            V one=s.at(l.centre)*bright;
            cut=cut+one;fresh=fresh+q;
            bool use=choose(s,lit,l.centre,w);
            local=local+(use?q:one);
            w.chosen+=use;w.chosenCost+=use?w.fanQueries-base:1;
        }
        V check{};
        fan(p,[&](P a,P b,P c,double weight){
            check=check+(s.raw(a)+s.raw(b)+s.raw(c))*(weight/3);
        });
        w.affineCheck=max(w.affineCheck,peak(check-s.raw(r.centre)*area));
        auto add=[&](int i,V value){out[i]=out[i]+bg+value;};
        out[MS]=out[MS]+wall*(1-.25*hits)+existing*(.25*hits);
        add(Drop,(hits?existing:wall)*area);
        add(Reuse,(hits?existing:centroid)*area);
        add(Centre,existing*area);
        add(Normal,s.value(cn,s.view(o),s.lamp)*area);
        add(ViewAt,s.value(normalize(s.raw(o)),cv,s.lamp)*area);
        add(ScreenN,s.value(normalize(s.raw(r.centre,true)),cv,s.lamp)*area);
        add(Stale,s.value(cn,cv,s.opening)*area);
        add(Centroid,centroid*area);add(Vertex,shadeVerts*area);
        add(Split,cut);add(Quad,fresh);add(Local,local);
        add(Coarse,prev);add(Truth,ref);add(AllFresh,ref);
    }
};
struct Error {
    long n=0,gt=0;double sum=0,top=0;
    int f=0,x=0,y=0;
    void add(int t,int i,int j,V u,V v){
        auto quant=[](double p){return round(p);};
        ++n;sum+=dot2(u-v);
        gt+=peak(each(u,quant)-each(v,quant))>1;
        if(peak(u-v)>top){top=peak(u-v);x=i;y=j;f=t;}
    }
    void print(const char* name)const{
        cout<<name<<" n "<<n<<" rms "<<sqrt(sum/(3*max(n,1L)))<<" peak "<<top
            <<" gt1 "<<gt<<" at "<<f<<":"<<x<<","<<y<<endl;
    }
};
V display(V s){return Film{s/T,1}.code();}
void run(Kind k){
    Work work;
    Error err[Count],missing,fullDelta,viewCost,lampCost,normalCost,perspective;
    cout<<"case "<<names[k]<<endl;
    for(int f=first;f<=last;f++){
        vector<Pose> steps;
        for(int j=0;j<T;j++)steps.emplace_back(k,f,j);
        double total[T]{};
        for(int y=-10;y<12;y++)for(int x=-9;x<10;x++){
            Pixel a;
            for(int j=0;j<T;j++)a.pose(steps[j],x,y,work,total[j]);
            if(!a.edge)continue;
            V truth=display(a.out[Truth]),g=display(a.out[Centroid]);
            for(int i=0;i<Count;i++)err[i].add(f,x,y,display(a.out[i]),truth);
            if(a.missing)missing.add(f,x,y,display(a.out[Drop]),display(a.out[Reuse]));
            viewCost.add(f,x,y,display(a.out[Normal]),g);
            normalCost.add(f,x,y,display(a.out[ViewAt]),g);
            lampCost.add(f,x,y,display(a.out[Stale]),g);
            perspective.add(f,x,y,display(a.out[ScreenN]),g);
            fullDelta.add(f,x,y,display(a.out[Quad]),display(a.out[AllFresh]));
        }
        for(double v:total)work.areaCheck=max(work.areaCheck,abs(v-.5*steps.front().den));
    }
    work.report();
    for(int i=0;i<Count;i++)if(i!=Truth)err[i].print(label[i]);
    missing.print("dropVsReuse");viewCost.print("holdViewVsCentroid");
    normalCost.print("holdNormalVsCentroid");lampCost.print("holdLampVsCentroid");
    perspective.print("ignorePerspectiveVsCentroid");fullDelta.print("quadraticVsAllFresh");
    assert(work.areaCheck<1e-9&&work.affineCheck<1e-10&&work.darkCheck<1e-9);
    assert(work.missing>0&&work.allFour>0);
    if(k==Constant)assert(err[Reuse].top<1e-7&&err[Centroid].top<1e-7);
    if(k==Horizon)assert(work.dark>0&&work.cross>0);
}
#ifdef BOUNDARY
#include "boundary.h"
#else
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="clip")return 2;
    cout<<setprecision(9);
    for(Kind k:{Constant,ViewOnly,Broad,Gloss,Horizon})run(k);
}
#endif
