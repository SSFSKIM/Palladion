// Standalone schedules over an explicit dual expression; not a production evaluator.
#include "finish.h"

struct Count {
    I axis=0,time=0,bases=0,tail=0,root=0,exp=0,trig=0,groups=0,pub=0,read=0;
    void show(const char* label) const{
        cout<<label<<" axisPairs "<<axis<<" times "<<time<<" basis "<<bases<<" varying "<<tail
            <<" exprSqrt "<<root<<" exprExp "<<exp<<" sincosPairs "<<trig<<" jobs "<<groups
            <<" publishB "<<pub<<" residentReadB "<<read<<endl;
    }
};
struct D { float v,u,w; };
float tm(float a,float b){return b==0?0:a*b;}
float tq(float a,float b){return a==0?0:a/b;}
D mul(D a,D b){return {a.v*b.v,tm(b.v,a.u)+tm(a.v,b.u),tm(b.v,a.w)+tm(a.v,b.w)};}
D add(D a,D b){return {a.v+b.v,a.u+b.u,a.w+b.w};}
D sub(D a,D b){return {a.v-b.v,a.u-b.u,a.w-b.w};}
D c(float v){return {v,0,0};}
D root(D a,Count& w){
    ++w.root;
    float b=sqrt(a.v),k=.5f/b;
    return {b,tm(k,a.u),tm(k,a.w)};
}
D atten(D q,Count& w){
    ++w.exp;
    D a{-q.v/4,tq(-q.u,4),tq(-q.w,4)};
    auto b=exp(a.v);
    return {b,tm(b,a.u),tm(b,a.w)};
}
struct Angle { D cs,sn; };
Angle angle(D a,Count& w){
    ++w.trig;
    float x=cos(a.v),y=sin(a.v);
    return {{x,tm(-y,a.u),tm(-y,a.w)},{y,tm(x,a.u),tm(x,a.w)}};
}
enum Kind { Ripple, Hole, Twist };
enum Mode { Point, Axis, Fuse2, Fuse8, Retain, Shortcut };
struct Basis { D x,y,m,b; };
static_assert(sizeof(Basis)==48);
struct Time { D amp,phase,t; };
struct Case { const char* name;Grid grid;Kind kind; };
struct Cache {
    vector<Basis> table; // one immutable case per cache
};
using Batch=vector<Stream>;
Time timeAt(int frame,int t,Count& w){
    ++w.time;
    float f=float((frame+.5*t/K)/60.);
    return {c(.75f*min(f/2,1.f)),c(2.4f*f),c(f)};
}
D radius(const Grid& g,int i){
    float u=float(i)/(g.w-1);
    return mul({g.reverse?1-u:0+u,1,0},c(2.4f));
}
D theta(const Grid& g,int j){
    float v=(g.open?.81f:1.f)*(float(j)/(g.h-1));
    return mul({v,0,1},c(2*numbers::pi_v<float>));
}
Basis eval(D r,Angle a,Kind kind,bool shortcut,Count& w){
    ++w.bases;
    D x=mul(r,a.cs),y=mul(r,a.sn);
    D q=shortcut?mul(r,r):add(mul(x,x),mul(y,y));
    // A moving hole forces the square root *after* the cut.
    D b=kind==Hole?q:mul(c(3),root(add(q,c(.25f)),w));
    return {x,y,atten(q,w),b};
}
void emit(Stream& stream,int i,Time t,Basis b,Kind kind,Count& w){
    ++w.tail;
    D phase=kind==Hole?mul(c(3),root(sub(b.b,mul(c(.25f),t.t)),w)):b.b;
    D z=mul(mul(t.amp,b.m),angle(sub(phase,t.phase),w).cs);
    stream.push(i,{b.x.v,b.y.v,z.v},{b.x.u,b.y.u,z.u},{b.x.w,b.y.w,z.w});
}
Batch compute(const Case& a,int frame,Mode mode,Count& w,Cache& cache){
    Grid g=a.grid;
    int n=g.count();
    Batch out(K,Stream(g));
    bool moving=a.kind==Twist;
    bool resident=(mode==Retain && !moving);
    bool warm=resident && !cache.table.empty();
    vector<D> radii;
    vector<Angle> angles;
    Time time[K];
    if(mode!=Point){
        for(int t=0;t<K;t++) time[t]=timeAt(frame,t,w);
        if(!warm){
            for(int i=0;i<g.w;i++)radii.push_back(radius(g,i));
            if(!moving) for(int j=0;j<g.h;j++){
                angles.push_back(angle(theta(g,j),w)); ++w.axis;
            }
        }
    }
    // The temporal variant tries no basis cache or grouping when every UV
    // operation varies; it still shares the axes and per-step scalars.
    int block=mode==Fuse2?2:mode==Fuse8||resident?K:1;
    if(moving)block=1;
    for(int first=0;first<K;first+=block)for(int i=0;i<n;i++){
        ++w.groups;
        int x=i%g.w,y=i/g.w;
        if(mode==Point)time[first]=timeAt(frame,first,w);
        Basis b{};
        if(warm){
            b=cache.table[i];w.read+=sizeof b;
        }else{
            auto r=mode==Point?radius(g,x):radii[x];
            Angle arg;
            if(moving){
                auto t=time[first];
                arg=angle(add(theta(g,y),mul(t.t,r)),w);
            } else if(mode==Point){
                arg=angle(theta(g,y),w); ++w.axis;
            } else arg=angles[y];
            b=eval(r,arg,a.kind,mode==Shortcut,w);
            if(resident){cache.table.push_back(b); w.pub+=sizeof b;}
        }
        for(int t=first;t<first+block;t++){
            emit(out[t],i,time[t],b,a.kind,w);
        }
    }
    for(auto& s:out)s.finish();
    return out;
}
void check(Case a){
    Count w[6];
    Cache cache;
    I bytes=0,invalid=0,flags=0,drop=0,stale=0,seam=0,posRed=0,nRed=0;
    for(int frame:{0,63,120,140,480}){
        auto gold=compute(a,frame,Point,w[Point],cache);
        for(auto& s:gold){
            bytes+=s.bytes();
            for(auto f:s.f){flags+=bool(f&1);invalid+=bool(f&4);}
            for(size_t j=0;j<s.index.size();j+=3){
                drop+=s.index[j]==s.index[j+1];
                stale+=s.index[j+1]!=gold[0].index[j+1];
            }
            U mask=0;
            for(auto f:s.seams)mask|=f;
            seam+=!(mask&2)&&(mask&8);
        }
        for(Mode mode:{Axis,Fuse2,Fuse8,Retain,Shortcut}){
            if(mode==Shortcut&&a.kind!=Ripple)continue;
            auto b=compute(a,frame,mode,w[mode],cache);
            for(int t=0;t<K;t++){
                auto& s=gold[t];auto& p=b[t];
                bool red=mode==Shortcut;
                if(!red)assert(s.f==p.f&&s.index==p.index&&s.seams==p.seams);
                for(int j=0;j<a.grid.count();j++){
                    if(red){
                        posRed+=!equal(s.p[j],p.p[j]);nRed+=!equal(s.n[j],p.n[j]);
                    } else {
                        assert(equal(s.p[j],p.p[j]) && equal(s.n[j],p.n[j]));
                    }
                }
            }
        }
    }
    if(a.kind==Ripple) assert(posRed && nRed && flags && !invalid);
    if(a.kind==Hole) assert(invalid && stale && drop);
    if(a.kind==Twist) assert(w[Retain].pub==0 && w[Axis].bases==w[Fuse8].bases);
    if(a.grid.open)assert(!seam);
    else if(a.kind==Ripple)assert(seam==5*K);
    cout<<a.name<<" outputB "<<bytes<<" badPositions "<<invalid<<" fallbackNormals "<<flags
        <<" droppedTris "<<drop<<" changedFromOpen "<<stale<<" vSeams "<<seam
        <<" shortcutPositions "<<posRed<<" shortcutNormals "<<nRed<<endl;
    w[Point].show("point"); w[Axis].show("axis"); w[Fuse2].show("two");
    w[Fuse8].show("eight"); w[Retain].show("resident");
}
#ifndef INDEX_ROW_STUDY
int main(){
    check({"ripple",{64,96},Ripple});
    check({"reverse-open",{73,59,true,true},Ripple});
    check({"hole",{85,53},Hole});
    check({"twist",{64,96},Twist});
    cout<<"OK"<<endl;
}
#endif
