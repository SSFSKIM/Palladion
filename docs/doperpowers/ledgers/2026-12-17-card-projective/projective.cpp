// Private CPU diagnostic of projective proxy admission for a scalar filter.
#include "../2026-12-17-card-joint/geometry.h"
namespace {
constexpr P locations[]={{.375,.125},{.875,.375},{.125,.625},{.625,.875}};
constexpr P mid{.5,.5};
constexpr int R=32;
constexpr double eps=1./128;
enum Method {Stock,Center,Owner,Four,Rect,Any,Methods};
enum Status {Fit,Camera,Horizon,Unsafe};
P normal(P p){return {p.y,-p.x};}
double dot2(P a,P b){return a.x*b.x+a.y*b.y;}
double one(P p){return abs(p.x)+abs(p.y);}
Poly unit=box(-.5,-.5);
struct Map {
    P a,b,tilt,center{};
    double det()const{return cross(a,b);}
    P base(P p)const{return {cross(p,b)/det(),cross(a,p)/det()};}
    P grad()const{return (normal(a)*tilt.y-normal(b)*tilt.x)*(1/det());}
    double W(P p)const{return 1+dot2(p,tilt);}
    double D(P p)const{return 1-dot2(base(p-center),tilt);}
    P screen(P p)const{return center+(a*p.x+b*p.y)*(1/W(p));}
    P local(P p)const{return base(p-center)*(1/D(p));}
    Poly project(Poly q)const{for(auto& p:q)p=screen(p);return q;}
    double area(P p)const{
        double d=D(p);
        if(d<=0)return 0;
        auto q=local(p);
        Poly corners;
        for(auto v:unit){
            auto diff=base(v);
            corners.push_back(q+(diff+q*dot2(tilt,diff))*(1/d));
        }
        double area=abs(signedArea(clip(corners,unit)))*det()*d*d*d;
        assert(area<=1+1e-7);
        return area<1./16384?0:min(1.,area);
    }
};
struct Span {
    P lo{1e30,1e30},hi{-1e30,-1e30};
    void add(P p){
        lo={min(lo.x,p.x),min(lo.y,p.y)};
        hi={max(hi.x,p.x),max(hi.y,p.y)};
    }
    Poly square()const{return box(lo.x,lo.y,hi.x-lo.x,hi.y-lo.y);}
};
struct Proxies {
    array<Poly,Methods> quads;
    double minW=1e30,minD=1e30,h=0,r=0;
    Status make(const Map& m){
        for(auto p:unit)minW=min(minW,m.W(p));
        if(minW<1./1024)return Camera;
        h=.5*one(m.grad());
        for(auto p:box(-R+.5,-R+.5,2*R-1,2*R-1))minD=min(minD,m.D(p));
        if(minD<=h+1e-6)return Horizon;
        r=.5/(1-h/minD);
        auto orig=m.project(unit);
        auto norm=[](P v){return hypot(v.x,v.y);};
        double pad=min(.5,1.5/min(norm(orig[1]-orig[0]),norm(orig[3]-orig[0])));
        quads[Stock]=m.project(box(-.5-pad,-.5-pad,1+2*pad,1+2*pad));
        Span rect;
        for(int k:{Center,Owner,Four,Any}){
            Span bound;
            for(auto corner:orig){
                // Inverse-project extremes of the screen envelope.
                // Refuse a horizon on either side.
                for(auto t:unit)for(auto s:locations){
                    P shift=k==Owner?locations[0]-mid:k==Four?s-mid:P{};
                    // There is a sample in every quadrant. Choose that of
                    // the ink point relative to the centre: both component
                    // distances are <= max(.375,r-.125) = r-.125.
                    double radius=r+eps-(k==Any?.125:0.);
                    P p=corner+t*(2*radius)+shift;
                    if(m.D(p)<=1e-6)return Unsafe;
                    bound.add(m.local(p));
                    if(k==Center)rect.add(p);
                }
            }
            for(auto p:bound.square())if(m.W(p)<1./1024)return Unsafe;
            quads[k]=m.project(bound.square());
        }
        // Only centres landing in this expanded box need any support.
        P l{ceil(rect.lo.x-.5),ceil(rect.lo.y-.5)};
        P t{floor(rect.hi.x-.5)+1,floor(rect.hi.y-.5)+1};
        quads[Rect]=box(l.x,l.y,t.x-l.x,t.y-l.y);
        for(auto& q:quads){
            for(auto& p:q)p={round(p.x*256)/256,round(p.y*256)/256};
            for(int i=0;i<4;i++)if(side(q[i],q[(i+1)%4],q[(i+2)%4])<=0)return Unsafe;
        }
        return Fit;
    }
};
struct Row {
    I launched=0,owners=0,centerMiss=0,absent=0,part=0,firstMiss=0,records=0;
    void add(const Poly& q,P pixel,double area,int k){
        int tri=0,mask=0;
        for(int i=0;i<4;i++){
            auto sample=pixel+locations[i];
            if(inside(q,sample)){
                mask|=1<<i;tri|=side(q[0],q[2],sample)<0?1:2;
            }
        }
        auto calls=popcount(unsigned(tri));
        launched+=calls;
        int runs=k==Owner||k==Rect?mask&1:calls;
        owners+=runs;
        if(!area)return;
        centerMiss+=!inside(q,pixel+mid);
        absent+=!mask;part+=mask!=15 && mask;
        firstMiss+=!(mask&1);
        records+=runs;
        if(k==Center)assert(inside(q,pixel+mid));
        if(k==Any)assert(mask);
        if(k==Owner||k==Rect)assert(mask&1);
        if(k==Four)assert(mask==15);
    }
};
void test(string name,Map m,Status expected){
    Row rows[Methods]{};
    I hits=0;
    double most=0,change=0;
    for(int k=0;k<64;k++){
        m.center={.5+(k%8)/8.,.5+(k/8)/8.};
        Proxies p;
        Status status=p.make(m);
        if(!k)cout<<name<<" status "<<status<<" minW "<<p.minW<<" minD "<<p.minD<<" half "<<p.h<<" r "<<p.r<<endl;
        assert(status==expected);
        if(status!=Fit)continue;
        auto shape=m.project(unit);
        most=max(most,p.r);
        for(int y=-R;y<R;y++)for(int x=-R;x<R;x++){
            P pixel{double(x),double(y)};
            double a=m.area(pixel+mid);
            double real=abs(signedArea(clip(shape,box(x,y))));
            change=max(change,abs(real-a));
            hits+=a>0;
            for(int j=0;j<Methods;j++)rows[j].add(p.quads[j],pixel,a,j);
        }
    }
    if(expected!=Fit)return;
    assert(hits);
    cout<<"active "<<hits<<" maxRadius "<<most<<" maxFilterDelta "<<change<<endl;
    for(int j=0;j<Methods;j++){
        auto t=rows[j];
        cout<<"method "<<j<<" launches "<<t.launched<<" filters "<<t.owners<<" nonempty "<<t.records
            <<" missCenter "<<t.centerMiss<<" noLaunch "<<t.absent<<" partial "<<t.part<<" miss0 "<<t.firstMiss<<endl;
    }
}
}
int main(){
    test("tiny",{{11./32,0},{0,11./32},{}},Fit);
    test("shear",{{8,0},{7.875,.75},{}},Fit);
    test("moderate",{{11,1},{2,10},{.08,.05}},Fit);
    test("tilting",{{24,0},{1,8},{.5,.04}},Fit);
    test("grazing",{{12,0},{1,.25},{0,.4}},Horizon);
    test("near-zero-w",{{8,0},{0,12},{2-1./4096,0}},Camera);
    test("cross-camera",{{10,0},{0,8},{2.1,0}},Camera);
    cout<<"OK"<<endl;
}
