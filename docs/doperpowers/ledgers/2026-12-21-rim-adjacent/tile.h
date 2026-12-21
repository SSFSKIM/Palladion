#pragma once
#include <bit>
namespace residual {
class Tile {
    using Mask=uint64_t;
    static constexpr Mask bit(int x,int y){return Mask{1}<<(8*(y%8)+x%8);}
    static bool exact(const Face& a,const Face& b){
        auto same=[](V u,V v){return u.x==v.x&&u.y==v.y&&u.z==v.z;};
        return a.draw==b.draw&&a.index==b.index&&a.front==b.front&&a.determinant==b.determinant&&
               same(a.a,b.a)&&same(a.b,b.b)&&same(a.c,b.c)&&
               same(a.n0,b.n0)&&same(a.n1,b.n1)&&same(a.n2,b.n2)&&
               same(a.u,b.u)&&same(a.v,b.v)&&same(a.w,b.w);
    }
    long built=0,unique=0,tiles=0,sites=0,entries=0;
    vector<Face> scratch;
public:
    template<class Points,class Use>
    void each(const Camera& c,const Points& points,Use use){
        map<Pixel,Mask> work;
        for(auto [x,y]:points){
            curved::insist(x>=0&&x<c.width&&y>=0&&y<c.height,"tile bounds");
            work[{x-x%8,y-y%8}]|=bit(x,y);
        }
        for(auto [origin,mask]:work){
            ++tiles;
            set<pair<int,int>> distinct;
            auto [x,y]=origin;
            for(Mask bits=mask;bits;bits&=bits-1){
                const int j=std::countr_zero(bits);
                Pixel p{x+j%8,y+j/8};
                ++sites;
                c.collect(p.first,p.second,scratch);
                built+=long(scratch.size());
                use(p,scratch);
                // Oracle only. Check ordered face identity and every
                // transformed field before discarding this query.
                vector<Face> control;
                c.collect(p.first,p.second,control);
                curved::insist(control.size()==scratch.size(),"tile changed face count");
                for(size_t i=0;i<control.size();++i){
                    const auto& f=control[i];
                    curved::insist(exact(f,scratch[i]),"tile changed face or order");
                    distinct.emplace(f.draw->id,f.index);
                }
                entries+=long(control.size());
            }
            unique+=long(distinct.size());
        }
    }
    void print()const{
        cout<<"tile count="<<tiles<<" sites="<<sites<<" entries="<<entries
            <<" built="<<built<<" distinct="<<unique<<" gathered_B="<<scratch.capacity()*sizeof(Face)<<'\n';
        curved::insist(sites==3016&&entries==149917&&built==unique,"duplicate tile face build");
    }
};
} // namespace residual
