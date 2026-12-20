#pragma once
// Outside the edit classifier. Project the eraser independently at each
// check time, then intersect those subpixel rays with the entire BVH.
// Never restrict this audit to the nominated support.
namespace room::audit {
struct Result {
    Set shown,alone;
    long points=0,hits=0,raster=0;
    RayBill work;
    void print(const char* label)const{
        std::cout<<" "<<label<<"="<<points<<"/"<<hits<<"/"<<shown.size();
    }
};

template<size_t N>
void inspect(const World& w,const Frame& frame,const Camera& c,
             const std::array<std::array<double,2>,N>& offsets,Result& out){
    struct P {double x,y;};
    auto project=[&](V p){
        V a=p-c.eye;
        double z=dot(a,c.forward);
        check(z>nearZ&&z<farZ,"target clipping in overview");
        return P{960+c.focal*dot(a,c.right)/z,540-c.focal*dot(a,c.up)/z};
    };
    auto edge=[](P a,P b,P p){return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);};
    std::map<Pixel,unsigned> covered;
    for(int id:w.eraser){
        const auto& t=w.triangles[id];
        P a=project(t.a),b=project(t.b),d=project(t.c);
        double det=edge(a,b,d);
        if(det==0)continue;
        if(det<0)std::swap(b,d);
        int l=std::max(0,int(std::floor(std::min({a.x,b.x,d.x}))));
        int r=std::min(1920,int(std::ceil(std::max({a.x,b.x,d.x}))));
        int top=std::max(0,int(std::floor(std::min({a.y,b.y,d.y}))));
        int bottom=std::min(1080,int(std::ceil(std::max({a.y,b.y,d.y}))));
        for(int y=top;y<bottom;++y)for(int x=l;x<r;++x){
            unsigned mask=0;
            for(unsigned k=0;k<N;++k){
                ++out.raster;
                P p{x+offsets[k][0],y+offsets[k][1]};
                if(edge(a,b,p)>=0&&edge(b,d,p)>=0&&edge(d,a,p)>=0)mask|=1u<<k;
            }
            if(mask)covered[{x,y}]|=mask;
        }
    }
    for(auto [p,mask]:covered){
        check(frame.footprint.count(p),"missed projected eraser sample");
        out.alone.insert(p);
        for(unsigned k=0;k<N;++k)if(mask&(1u<<k)){
            ++out.points;
            V ray=c.ray(p.first+offsets[k][0],p.second+offsets[k][1]);
            auto h=nearest(w,c,ray,out.work);
            check(h.face>=0,"target raster not hit in world");
            if(w.triangles[h.face].mesh!=w.target)continue;
            check(frame.possible.count(p),"unsafe occluder exclusion");
            ++out.hits;
            out.shown.insert(p);
        }
    }
}

inline void controls(){
    // A continuous sweep can cover a pixel even with BOTH endpoints
    // outside. A shared diagonal must not generate a visibility hole.
    Camera c(30);
    V p=c.eye+c.ray(960,540)*2;
    check(std::abs(dot(c.forward,p-c.eye)-2)<1e-10&&
          peak(c.eye-V{-1.2,-4.8,.77})<1e-12,"opening camera");
    check(peak(Camera(270).eye-V{-.18,4.85,1.17})<1e-12&&
          std::abs(Camera(150).eye.y-.025)<1e-12,"dolly parameter");
    support::controls();
}

inline void overview(const World& w,int begin,int end){
    constexpr std::array<std::array<double,2>,1> center{{{.5,.5}}};
    constexpr std::array<std::array<double,2>,4> lanes{{
        {.375,.125},{.875,.375},{.125,.625},{.625,.875}}};
    constexpr std::array<std::array<double,2>,4> extra{{
        {.125,.375},{.375,.875},{.625,.125},{.875,.625}}};
    int firstPossible=-1,firstCenter=-1,firstFixed=-1,firstExtra=-1;
    auto record=[](int& dst,int f,bool seen){if(dst<0&&seen)dst=f;};
    for(int f=begin;f<end;++f){
        if(f>0&&f<30)continue; // same camera, including through f=30 opening
        auto frame=support::bound(w,f);
        Result one,fixed,off;
        inspect(w,frame,Camera(f),center,one);
        for(int j=0;j<8;++j){
            inspect(w,frame,Camera(f+j/8.),lanes,fixed);
            inspect(w,frame,Camera(f+(j+.5)/8),extra,off);
        }
        record(firstPossible,f,!frame.possible.empty());
        record(firstCenter,f,one.hits>0);
        record(firstFixed,f,fixed.hits>0);
        record(firstExtra,f,off.hits>0);
        Set seen=one.shown;
        seen.insert(fixed.shown.begin(),fixed.shown.end());
        size_t before=seen.size();
        seen.insert(off.shown.begin(),off.shown.end());
        std::cout<<"sample f="<<f;
        one.print("center");fixed.print("U8x4");off.print("offset8x4");
        std::cout<<" extraOnly="<<seen.size()-before<<" lower="<<seen.size()
                 <<" upper="<<frame.possible.size()<<" upperOnly="<<frame.possible.size()-seen.size()
                 <<" rasterTests="<<one.raster+fixed.raster+off.raster
                 <<" boxes="<<one.work.boxes+fixed.work.boxes+off.work.boxes
                 <<" rayTests="<<one.work.tests+fixed.work.tests+off.work.tests<<'\n';
        if(f==0||f==60||f==90){
            int alone=f==0?714:f==60?754:950,visible=f==0?0:f==60?13:744;
            std::cout<<"snapshotComparison f="<<f<<" aloneDiff="<<one.points-alone
                     <<" visibleDiff="<<one.hits-visible<<'\n';
            check(one.points>0&&((f==0&&one.hits==0)||
                  (f==60&&one.hits>0&&one.hits<one.points)||
                  (f==90&&one.hits>one.points/2)),"lost hidden or revealed control");
        }
    }
    std::cout<<"firstInRange begin="<<begin<<" end="<<end<<" possible="<<firstPossible
             <<" center="<<firstCenter<<" U8x4="<<firstFixed<<" offset8x4="<<firstExtra<<'\n';
}
} // namespace room::audit
