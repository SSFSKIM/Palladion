#pragma once
// ORIGIN1: identical hit lists, normals and radiance path; only the view
// vector changes. World varying interpolated with fixed double weights.
#include "inverse.inc"
namespace origin {
using many::rig;
using many::kernel;
using many::packHalf;
using many::Series;
enum Frame { Absolute,Opening,Step };
struct Mode {const char* name;Frame basis;V offset,travel;};
constexpr V farShift{1024,-1024,1024};
constexpr Mode test[]={
    {"absolute",Absolute,{},{}},{"opening",Opening,{},{}},{"step",Step,{},{}},
    {"farAbsolute",Absolute,farShift,{}},{"farOpening",Opening,farShift,{}},
    {"moving8",Opening,{},{8,0,0}},{"moving1024",Opening,{},{1024,0,0}},
    {"movingStep",Step,{},{1024,0,0}}
};
constexpr int modes=size(test),arms=modes+3;
M4 narrow(M4 m){for(double& v:m.m)v=stored(v);return m;}
struct Basis {
    V eye,offset;
    vector<M4> model;
    Basis(const Camera& c,V start,int t,double time,Mode m){
        V shift=m.offset+m.travel*(t/7.);
        V origin=m.basis==Absolute?V{}:m.basis==Opening?start+m.offset:c.eye+shift;
        offset=(c.eye+shift)-origin;
        auto v=narrow(look_at(offset,(kTarget+shift)-origin,{0,0,1}));
        auto inv=inverse(v);
        eye=fp({inv.at(0,3),inv.at(1,3),inv.at(2,3)});
        for(auto& p:c.poses){
            auto& d=*p.d;
            M4 world=motion(d.kind,d.anchor,time);
            for(int i=0;i<3;i++){
                double a=i==0?shift.x:i==1?shift.y:shift.z;
                double b=i==0?origin.x:i==1?origin.y:origin.z;
                world.at(i,3)=(world.at(i,3)+a)-b;
            }
            model.push_back(narrow(world));
        }
    }
    V vertex(int j,V x)const{
        auto col=[&](int k)->V{
            auto& m=model[j];
            return {m.at(0,k),m.at(1,k),m.at(2,k)};
        };
        V v=fp(fp(col(0)*x.x)+fp(col(1)*x.y));
        return fp(fp(v+fp(col(2)*x.z))+col(3));
    }
    V at(const Factor& f,const Draw& d)const{
        auto ids=d.faces.at(f.triangle);
        auto vertexAt=[&](int i){return vertex(f.draw,d.verts[ids[i]].p);};
        // Hold interpolation weights in double, then round one varying.
        V p=fp(vertexAt(0)*f.bary.x+vertexAt(1)*f.bary.y+vertexAt(2)*f.bary.z);
        V delta=fp(eye-p);
        assert(dot2(delta)>1e-20&&isfinite(dot2(delta)));
        return fp(normalize(delta));
    }
};
struct Stats {
    long words=0,other=0,packed=0,compared=0,unique=0,terms=0,openWords=0,interiorWords=0;
    double peakCode=0,peakDiff=0,sum=0,worst=0,inside=0;
    struct Group {V v;unsigned mask;};
    vector<Group> groups;
    vector<Words> colors,sunOnly;
    long sunHalf=0,sunPixels=0,sunChange=0;
    double sunPeak=0;
    int pose=-1;
    void fresh(){pose=-1;colors.clear();sunOnly.clear();}
    void add(V v,const Factor& f,unsigned mask,Words w,Words ref,Words opening,bool interior){
        if(pose!=f.pose){groups.clear();pose=f.pose;}
        auto j=find_if(groups.begin(),groups.end(),[&](Group g){return !peak(g.v-v);});
        if(j==groups.end()){
            ++unique;groups.push_back({v,0});j=groups.end()-1;
        }
        terms+=popcount(mask&~j->mask);j->mask|=mask;
        double err=dot2(normalize(v)-f.ray64);
        worst=max(worst,err);sum+=err;
        if(interior){inside=max(inside,err);interiorWords+=w!=ref;}
        words+=w!=ref;openWords+=!f.pose&&w!=ref;other+=w!=opening;
        colors.push_back(w);
    }
    void show(string name,long n)const{
        cout<<name<<" groups "<<unique<<" HF "<<terms<<" rmsUr "<<1e6*sqrt(sum/n)
            <<" peakUr "<<1e6*sqrt(worst)<<" insidePeakUr "<<1e6*sqrt(inside)
            <<" wrongHalf "<<words<<" step0Wrong "<<openWords<<" insideWrong "<<interiorWords
            <<" vsOpenHalf "<<other<<" rgb8 "<<packed<<" peakCode "<<peakCode
            <<" vsOpenRGB8 "<<compared<<" vsOpenPeak "<<peakDiff
            <<" sunHalf "<<sunHalf<<" sunRGB8 "<<sunPixels<<" sunPeak "<<sunPeak<<" sunVsOpenRGB8 "<<sunChange<<"\n";
    }
};
void study(World& w,int frame,int width,int x0,int y0,int nx,int ny){
    vector<Camera> cams;
    array<vector<Basis>,modes> basis;
    array<int,modes> records{};
    for(int t=0;t<8;t++){
        double ft=frame+t/16.;
        cams.emplace_back(w,width,ft);
        for(int a=0;a<modes;a++)
            basis[a].emplace_back(cams.back(),cams.front().eye,t,ft/60.,test[a]);
    }
    cout<<"ORIGIN1 frame "<<frame<<" width "<<width<<" origin "<<x0<<" "<<y0
        <<" extent "<<nx<<" "<<ny<<" rows 3+8j\n";
    for(int a=0;a<modes;a++){
        for(size_t j=0;j<w.draws.size();j++){
            bool held=true;
            for(int t=1;t<8;t++)for(int k=0;k<16;k++)
                held&=bit_cast<uint64_t>(basis[a][0].model[j].m[k])==bit_cast<uint64_t>(basis[a][t].model[j].m[k]);
            records[a]+=held?1:8;
        }
        auto& b=basis[a].back();
        cout<<test[a].name<<" lastEyeNorm "<<sqrt(dot2(b.offset))<<" eyeError "<<sqrt(dot2(b.eye-b.offset))
            <<" modelRecords "<<records[a]<<"\n";
    }
    auto lights=rig(false);
    long visits=0,hits=0,pixels=0,inside=0,unsafe=0,lit=0;
    double baryError=0;
    Pixel p;
    array<Stats,arms> s{};
    for(int y=y0+3;y<y0+ny;y+=8)for(int x=x0;x<x0+nx;x++){
        p.collect(cams,x,y,visits);
        if(!p.refs)continue;
        ++pixels;unsafe+=p.unsafe;
        for(auto& a:s)a.fresh();
        for(auto& f:p.factors){
            ++hits;
            auto& d=w.draws.at(f.draw);
            auto& cam=cams[f.pose];
            V point=cam.ray(x+.5,y+.5)*f.z;
            Face face(cam.poses[f.draw],d.faces.at(f.triangle));
            V check=face.a*f.bary.x+face.b*f.bary.y+face.c*f.bary.z;
            baryError=max(baryError,peak(check-point)/max(1.,peak(point)));
            bool interior=min({f.bary.x,f.bary.y,f.bary.z})>=0;
            inside+=interior;
            unsigned mask=0;
            for(int j=0;j<8;j++)if(stored(dot(f.normal,lights[j].l))>0)mask|=1u<<j;
            lit+=popcount(mask);
            array<V,arms> v{};
            for(int a=0;a<modes;a++)v[a]=basis[a][f.pose].at(f,d);
            if(!f.pose)assert(!peak(v[1]-v[2]));
            // Isolate subtraction alone with the exact centre position
            // relative to the opening eye. No rounded model or inverse.
            V travel=cam.eye-cams[0].eye;
            v[modes]=fp(normalize(fp(fp(travel)-fp(point+travel))));
            v[modes+1]=f.eye; // signed centre ray, stored as float32
            v[modes+2]=f.ray64;
            array<Words,arms> words;
            for(int a=0;a<arms;a++){
                Factor g=f;g.eye=v[a];
                V rgb=g.base;
                for(int j=0;j<8;j++){
                    auto b=lights[j];rgb=fp(rgb+kernel(g,b.l)(b.e));
                    if(!j)s[a].sunOnly.push_back(packHalf(fp(rgb*g.alpha),g.alpha));
                }
                words[a]=packHalf(fp(rgb*g.alpha),g.alpha);
            }
            for(int a=0;a<arms;a++)s[a].add(v[a],f,mask,words[a],words.back(),words[1],interior);
            for(auto& a:s)a.sunHalf+=a.sunOnly.back()!=s.back().sunOnly.back();
        }
        array<V,arms> code{},single{};
        for(int a=0;a<arms;a++){
            auto b=fold(p,s[a].colors);
            code[a]=encode(b.env.o+Series::view(b.s/b.env.w)*b.env.w);
            auto k=fold(p,s[a].sunOnly);
            single[a]=encode(k.env.o+Series::view(k.s/k.env.w)*k.env.w);
        }
        for(int a=0;a<arms;a++){
            s[a].packed+=pack(code[a])!=pack(code.back());
            s[a].compared+=pack(code[a])!=pack(code[1]);
            s[a].peakCode=max(s[a].peakCode,peak(code[a]-code.back()));
            s[a].peakDiff=max(s[a].peakDiff,peak(code[a]-code[1]));
            s[a].sunPixels+=pack(single[a])!=pack(single.back());
            s[a].sunChange+=pack(single[a])!=pack(single[1]);
            s[a].sunPeak=max(s[a].sunPeak,peak(single[a]-single.back()));
        }
    }
    cout<<"pixels "<<pixels<<" unsafe "<<unsafe<<" visits "<<visits<<" hits "<<hits<<" inside "<<inside
        <<" lit "<<lit<<" baryCheck "<<baryError<<endl;
    assert(baryError<1e-6);
    for(int a=0;a<modes;a++)s[a].show(test[a].name,hits);
    s[modes].show("openingPoint",hits);s[modes+1].show("ray32",hits);s[modes+2].show("ray64",hits);
}
} // namespace origin
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="origin")return 2;
    cout<<setprecision(9);
    World w;
    origin::study(w,51,320,0,0,320,180);
    origin::study(w,17,1920,768,336,192,144);
}
