// Evaluation only. Include after world.h. No axis_geometry.h dependency.
#pragma once
namespace barlight {
using Pixel=std::pair<int,int>;
constexpr int floorId=1, barId=3;
enum Region { Top, Side, End, Ground };
using Fractions=std::array<double,4>;
inline void check(bool condition,const char* why){
    if(!condition)throw std::runtime_error(why);
}
inline Region region(int draw,V n){
    if(draw==floorId)return Ground;
    check(draw==barId,"foreign draw in isolated region");
    if(n.z>.999999)return Top;
    if(n.x<-.999999)return Side;
    if(n.y>.999999)return End;
    throw std::runtime_error("unexpected box face");
}
struct XY {
    double x,y;
    XY operator+(XY b)const{return {x+b.x,y+b.y};}
    XY operator-(XY b)const{return {x-b.x,y-b.y};}
    XY operator*(double k)const{return {x*k,y*k};}
};
struct Projected {
    XY a,b,c;
    V normal;
    Region label;
    double left,right,top,bottom;
};
struct OracleCost {
    long poses=0,triTests=0,clipped=0,fan=0,shades=0;
    void print(const char* arm)const{
        cout<<arm<<" poses="<<poses<<" triTests="<<triTests<<" clip="<<clipped
            <<" fan="<<fan<<" shades="<<shades<<"\n";
    }
};
struct Ring {
    XY p[12];
    int count=0;
    void push(XY a){check(count<12,"polygon capacity");p[count++]=a;}
    template<class Distance>
    void cut(const Ring& src,Distance d){
        count=0;
        if(!src.count)return;
        XY a=src.p[src.count-1];
        double da=d(a);
        for(int i=0;i<src.count;++i){
            XY b=src.p[i];
            double db=d(b);
            if((da<0)!=(db<0))push(a+(b-a)*(da/(da-db)));
            if(db>=0)push(b);
            a=b;da=db;
        }
    }
};
struct Integral {
    Fractions fraction{0,0,0,1};
    V high{},low{};
};
// Integrate the entire floor, then replace it inside *each original*
// visible triangle. Only used where the floor and convex box are isolated.
struct Reference {
    const Camera& cam;
    Material box,floorMat;
    vector<Projected> triangles;
    int x0,y0,x1=0,y1=0;
    Reference(const Camera& c,OracleCost& work):cam(c),box(c.poses[2].d->m),
        floorMat(c.poses[0].d->m),x0(c.width),y0(c.height){
        ++work.poses;
        const Pose& pose=c.poses[2];
        auto project=[&](V a)->XY{
            double z=dot(c.forward,a);
            check(z>.1&&z<100,"box crosses a clip plane");
            return {c.width*.5+c.focal*dot(c.right,a)/z,
                    c.height*.5-c.focal*dot(c.up,a)/z};
        };
        for(auto ids:pose.d->faces){
            Face f(pose,ids);
            if(!f.front)continue;
            auto a=project(f.a),b=project(f.b),d=project(f.c);
            check(dot2(f.n0-f.n1)+dot2(f.n0-f.n2)==0,"nonflat box");
            Projected t{a,b,d,f.n0,region(barId,f.n0),
                min({a.x,b.x,d.x}),max({a.x,b.x,d.x}),
                min({a.y,b.y,d.y}),max({a.y,b.y,d.y})};
            triangles.push_back(t);
            x0=min(x0,int(floor(t.left)));y0=min(y0,int(floor(t.top)));
            x1=max(x1,int(ceil(t.right)));y1=max(y1,int(ceil(t.bottom)));
        }
        x0=max(0,x0);y0=max(0,y0);x1=min(x1,c.width);y1=min(y1,c.height);
        check(triangles.size()==6,"unexpected visible box topology");
    }
    Integral pixel(Pixel site,OracleCost& work,bool light=true)const{
        auto [x,y]=site;
        Integral out;
        const V up{0,0,1};
        auto view=[&](XY p){return normalize(cam.ray(x+p.x,y+p.y))*(-1);};
        if(light){
            // Independent 2x2 Gauss rule, plus a centroid sensitivity check.
            constexpr double r=.288675134594812882;
            for(double s:{.5-r,.5+r})for(double t:{.5-r,.5+r})
                out.high=out.high+shade(floorMat,up,view({s,t})).total()*.25;
            out.low=shade(floorMat,up,view({.5,.5})).total();
            work.shades+=5;
        }
        XY base{double(x),double(y)};
        for(const auto& t:triangles){
            ++work.triTests;
            if(t.right<=x||t.left>=x+1||t.bottom<=y||t.top>=y+1)continue;
            ++work.clipped;
            Ring a,b;
            a.push(t.a-base);a.push(t.b-base);a.push(t.c-base);
            b.cut(a,[](XY p){return p.x;});
            a.cut(b,[](XY p){return 1-p.x;});
            b.cut(a,[](XY p){return p.y;});
            a.cut(b,[](XY p){return 1-p.y;});
            for(int i=1;i+1<a.count;i++){
                XY o=a.p[0],v=a.p[i],w=a.p[i+1],e=v-o,f=w-o;
                double area=.5*abs(e.x*f.y-e.y*f.x);
                if(area==0)continue;
                ++work.fan;
                out.fraction[t.label]+=area;
                out.fraction[Ground]-=area;
                if(!light)continue;
                auto difference=[&](XY p){
                    V d=view(p);work.shades+=2;
                    return shade(box,t.normal,d).total()-shade(floorMat,up,d).total();
                };
                XY center=(o+v+w)*(1./3);
                out.low=out.low+difference(center)*area;
                // Barycentric permutations of (2/3,1/6,1/6).
                for(auto q:{o,v,w})
                    out.high=out.high+difference((center+q)*.5)*(area/3);
            }
        }
        check(out.fraction[Ground]>=-1e-9,"overlapping box faces");
        return out;
    }
};
}
