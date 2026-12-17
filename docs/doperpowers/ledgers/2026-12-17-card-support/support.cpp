#define SUPPORT_STUDY
#include "../2026-12-17-card-joint/joint.cpp"

namespace support {
struct Placement {
    P a,b,pos;
    P map(P p)const{return pos+a*(p.x-.5)+b*(p.y-.5);}
    Poly corners(double x,double y,P delta={})const{
        auto q=box(-x,-y,1+2*x,1+2*y);
        for(auto& p:q)p=map(p)+delta;
        return q;
    }
};
double dot2(P a,P b){return a.x*b.x+a.y*b.y;}
double spacing(P r,bool all){
    double e=0;
    if(all)for(auto s:sample4)e=max(e,abs(dot2(r,s-P{.5,.5})));
    return (.5+1./128)*(abs(r.x)+abs(r.y))+e;
}
enum Path {Current,Uncapped,All,Proxy,PixelRect,Paths};
Poly quad(Placement f,Path method){
    double need=1.5/min(hypot(f.a.x,f.a.y),hypot(f.b.x,f.b.y));
    if(method==Current || method==Uncapped){
        double m=method==Current?min(.5,need):need;
        return f.corners(m,m);
    }
    P delta=sample4[0]-P{.5,.5};
    if(method==PixelRect){
        P lo{1e9,1e9},hi{-1e9,-1e9};
        for(auto p:f.corners(0,0)){
            lo={min(lo.x,p.x),min(lo.y,p.y)};
            hi={max(hi.x,p.x),max(hi.y,p.y)};
        }
        return box(floor(lo.x),floor(lo.y),ceil(hi.x)-floor(lo.x),ceil(hi.y)-floor(lo.y));
    }
    double det=cross(f.a,f.b);assert(det>0);
    P r{f.b.y/det,-f.b.x/det},s{-f.a.y/det,f.a.x/det};
    return f.corners(spacing(r,method==All),spacing(s,method==All),method==All?P{}:delta);
}
int coverage(const Poly& q,int x,int y,I& launched){
    int mask=0,tri=0;
    for(int l=0;l<4;l++){
        P p=sample4[l]+P{double(x),double(y)};
        if(!inside(q,p))continue;
        mask|=1<<l;
        tri|=side(q[0],q[2],p)<0?1:2;
    }
    launched+=popcount(unsigned(tri));
    return mask;
}
struct Outcome {
    I pixel=0,launch=0,shade=0,kept=0,zero=0,partial=0,badPick=0;
    double miss=0,peak=0,shutter=0;
    void show(int k)const{
        cout<<"path "<<k<<" launches "<<launch<<" integrals "<<shade<<" records "<<kept
            <<" active "<<pixel<<" noLanes "<<zero<<" partial "<<partial<<" pickLoss "<<badPick
            <<" lostArea "<<miss<<" peak "<<peak<<" U8peak "<<shutter<<endl;
    }
};
void track(const char* label,P a,P b){
    Outcome result[Paths]{};
    // 16 by 16 subpixel phases, grouped by 8 consecutive x offsets.
    // Exact affine squares, plus a diagnostic nearest 1/256 vertex snap.
    for(int j=0;j<16;j++)for(int group=0;group<2;group++){
        constexpr int limit=32;
        constexpr int size=2*limit*2*limit;
        vector<array<double,Paths+1>> frame(size);
        for(int k=0;k<8;k++){
            Placement f{a,b,{.5+(k+group*8)/16.,.5+j/16.}};
            Poly shape=f.corners(0,0);
            array<Poly,Paths> p;
            for(int path=0;path<Paths;path++){
                p[path]=quad(f,Path(path));
                for(auto& t:p[path]){
                    assert(abs(t.x)<limit && abs(t.y)<limit);
                    t={round(t.x*256)/256,round(t.y*256)/256};
                }
            }
            for(int y=-limit;y<limit;y++)for(int x=-limit;x<limit;x++){
                auto& total=frame[(y+limit)*2*limit+x+limit];
                double area=abs(signedArea(clip(shape,box(x,y))));
                if(area<1./16384)area=0;
                if(area>1-1./16384)area=1;
                total[Paths]+=area;
                for(int path=0;path<Paths;path++){
                    auto& r=result[path];
                    I before=r.launch;
                    int m=coverage(p[path],x,y,r.launch);
                    I accepted=path>=Proxy?I(m&1):r.launch-before;
                    r.shade+=accepted;
                    if(!area)continue;
                    if(path>=Proxy)m=(m&1)?15:0;
                    ++r.pixel;r.kept+=accepted;
                    r.zero+=!m;r.partial+=m && m!=15;r.badPick+=!k && !(m&1);
                    double light=area*popcount(unsigned(m))*.25;
                    total[path]+=light;
                    r.miss+=area-light;
                    r.peak=max(r.peak,abs(code(area)-code(light)));
                    if(path>=All)assert(m==15);
                    if(j==0 && group==0 && !k && x==0 && y==0 && path==Current){
                        cout<<"origin "<<label<<" area "<<area<<" mask "<<m<<" codes "
                            <<code(light)<<" vs "<<code(area)<<endl;
                        if(a.x==11./32)assert(m==0 && area==121./1024);
                    }
                }
            }
        }
        for(auto& v:frame)for(int path=0;path<Paths;path++)
            result[path].shutter=max(result[path].shutter,abs(code(v[path]/8)-code(v[Paths]/8)));
    }
    cout<<label<<endl;
    for(int k=0;k<Paths;k++)result[k].show(k);
    if(a.x==8 && b.x>7)assert(result[Uncapped].miss>0);
}
}
int main(){
    support::track("tiny",{11./32,0},{0,11./32});
    support::track("regular",{8,0},{0,8});
    support::track("shear",{8,0},{7.875,.75});
    support::track("diagonal",{9,9},{-.75,.75});
    cout<<"supportOK"<<endl;
    jointStudy();
    cout<<"OK"<<endl;
}
