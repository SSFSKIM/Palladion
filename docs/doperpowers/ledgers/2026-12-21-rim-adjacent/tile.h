#pragma once
#include <bit>
namespace residual {
struct TraceBill {
    long tests=0,hits=0,normals=0;
    void print()const{
        cout<<"tileTrace tests="<<tests<<" hits="<<hits<<" normals="<<normals<<'\n';
        curved::insist(tests==387006&&normals==3*hits,"normal transforms outside hits");
    }
};
struct Record:Face {
    Record(const Pose& p,array<int,3> ids,int j,TraceBill& bill):Face(p,ids,j){
        bill.normals+=3;
    }
    double intersect(V ray,V& n,TraceBill& bill)const{
        ++bill.tests;
        const double z=direct(ray,n);
        bill.hits+=z>=.1&&z<=100;
        return z;
    }
};
// Borrowed only while the tile pool is sealed. Hits index this
// list, not the pool; keep the scalar intersection tie order.
struct FaceList {
    const vector<Record>& pool;
    TraceBill& bill;
    vector<V>& audit;
    const vector<unsigned>& ids;
    mutable long loads=0;
    size_t size()const{return ids.size();}
    const Record& operator[](size_t i)const{++loads;return pool[ids[i]];}
    const Record& at(size_t i)const{++loads;return pool.at(ids.at(i));}
    struct Cursor {
        const FaceList* view;
        size_t i;
        bool operator!=(Cursor c)const{return c.i!=i;}
        void operator++(){++i;}
        const Record& operator*()const{return (*view)[i];}
    };
    Cursor begin()const{return {this,0};}
    Cursor end()const{return {this,size()};}
};
inline void stackAt(const FaceList& faces,V ray,bool direct,Stack& stack){
    curved::insist(direct,"tile supports only direct rays");
    faces.audit.push_back(ray);
    stack.clear();
    for(int i=0;i<int(faces.size());++i){
        const auto& f=faces[i];
        V n;
        const double z=f.intersect(ray,n,faces.bill);
        if(z>=.1&&z<=100)stack.push_back({i,f.draw->id,z,n});
    }
    orderHits(stack);
}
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
    vector<Record> pool;
    vector<V> audit;
    TraceBill bill;
    long verified=0;
    array<vector<unsigned>,64> links;
    long nodes=0,scalarNodes=0,leaf=0,scalarLeaf=0,started=0,culled=0;
    long nodePlanes=0,facePlanes=0,points=0,prepared=0;
    size_t peakPool=0,peakLinks=0,peakTiles=0;

    // In camera-local space the two x walls of the pixel cone
    // depend on the column only; y walls depend on the row only.
    // Use exactly the scalar affine forms and original tolerances.
    // Even for triangles, each plane may pass on a different vertex.
    using Plane=Frustum::Plane;
    struct Walls {
        Plane near;
        array<array<Plane,2>,8> column,row;
        Mask keep(Mask mask,auto pass)const{
            if(!pass(near))return 0;
            constexpr Mask stripe=0x0101010101010101ULL;
            for(Mask bits=mask;bits;){
                const int x=std::countr_zero(bits)%8;
                const Mask at=stripe<<x;
                if(!pass(column[x][0])||!pass(column[x][1]))mask&=~at;
                bits&=~at;
            }
            for(Mask bits=mask;bits;){
                const int y=std::countr_zero(bits)/8;
                const Mask at=Mask{255}<<(8*y);
                if(!pass(row[y][0])||!pass(row[y][1]))mask&=~at;
                bits&=~at;
            }
            return mask;
        }
    };
    void gather(const Camera& c,Pixel origin,Mask wanted){
        pool.clear();
        for(auto& list:links)list.clear();
        for(const auto& p:c.poses){
            auto plane=[&](V a,double delta=0)->Plane{
                ++prepared;
                return {p.local(a),dot(a,p.origin)+delta};
            };
            Walls f;
            f.near=plane(c.forward,-.1);
            for(int k=0;k<8;++k){
                const int x=origin.first+k,y=origin.second+k;
                f.column[k]={plane(c.right+c.forward*((c.width*.5-x)/c.focal)),
                             plane(c.right*(-1)+c.forward*((x+1-c.width*.5)/c.focal))};
                f.row[k]={plane(c.up+c.forward*((y+1-c.height*.5)/c.focal)),
                          plane(c.up*(-1)+c.forward*((c.height*.5-y)/c.focal))};
            }
            auto visit=[&](auto&& self,int index,Mask mask)->void{
                const auto& box=p.d->boxes[index];
                ++nodes;scalarNodes+=std::popcount(mask);
                mask=f.keep(mask,[&](Plane q){
                    ++nodePlanes;
                    const V v{q.n.x>0?box.hi.x:box.lo.x,q.n.y>0?box.hi.y:box.lo.y,
                              q.n.z>0?box.hi.z:box.lo.z};
                    return dot(q.n,v)+q.h>=-1.e-8;
                });
                if(!mask)return;
                if(box.right){self(self,index+1,mask);self(self,box.right,mask);return;}
                for(int j=box.begin;j<box.end;++j){
                    ++leaf;scalarLeaf+=std::popcount(mask);
                    const auto& ids=p.d->faces[j];
                    const Mask use=f.keep(mask,[&](Plane q){
                        ++facePlanes;
                        for(int v:ids){
                            ++points;
                            if(dot(q.n,p.d->verts[v].p)+q.h>=-1.e-8)return true;
                        }
                        return false;
                    });
                    if(!use)continue;
                    ++started;
                    Record face(p,ids,j,bill);
                    if(!face.front&&p.d->m.opacity==1){++culled;continue;}
                    ++built;
                    const auto slot=unsigned(pool.size());
                    pool.push_back(face);
                    for(Mask bits=use;bits;bits&=bits-1)links[std::countr_zero(bits)].push_back(slot);
                }
            };
            visit(visit,0,wanted);
        }
        size_t reserved=0;
        for(const auto& list:links)reserved+=list.capacity();
        peakPool=max(peakPool,pool.capacity());peakLinks=max(peakLinks,reserved);
    }

public:
    template<class Points,class Use>
    void each(const Camera& c,const Points& points,Use use){
        map<Pixel,Mask> work;
        for(auto [x,y]:points){
            curved::insist(x>=0&&x<c.width&&y>=0&&y<c.height,"tile bounds");
            work[{x-x%8,y-y%8}]|=bit(x,y);
        }
        peakTiles=max(peakTiles,work.size());
        for(auto [origin,mask]:work){
            gather(c,origin,mask);
            ++tiles;
            set<pair<int,int>> distinct;
            auto [x,y]=origin;
            for(Mask bits=mask;bits;bits&=bits-1){
                const int j=std::countr_zero(bits);
                Pixel p{x+j%8,y+j/8};
                ++sites;
                audit.clear();
                FaceList scratch{pool,bill,audit,links[j]};
                use(p,scratch);
                // Oracle only. Check ordered face identity and every
                // transformed field before discarding this query.
                vector<Face> control;
                c.collect(p.first,p.second,control);
                curved::insist(control.size()==scratch.size(),"tile changed face count");
                for(size_t i=0;i<control.size();++i){
                    const auto& f=control[i];
                    const auto& candidate=scratch[i];
                    curved::insist(exact(f,candidate),"tile changed face or order");
                    // Replay even rejected tests, before hit sorting or
                    // removal of coincident hits can hide disagreement.
                    for(auto ray:audit){
                        TraceBill check;
                        V n{},m{};
                        const double a=f.direct(ray,n),b=candidate.intersect(ray,m,check);
                        const bool hit=a>=.1&&a<=100;
                        curved::insist(hit==(b>=.1&&b<=100)&&
                                       (!hit||(a==b&&n.x==m.x&&n.y==m.y&&n.z==m.z)),
                                       "tile direct result changed");
                        ++verified;
                    }
                    distinct.emplace(f.draw->id,f.index);
                }
                entries+=long(control.size());
            }
            unique+=long(distinct.size());
        }
    }
    void print()const{
        curved::insist(verified==bill.tests,"incomplete ray audit");
        bill.print();
        cout<<"tileWork scalarNodes="<<scalarNodes<<" nodes="<<nodes
            <<" scalarFaceBuilds="<<scalarLeaf<<" leafVisits="<<leaf
            <<" starts="<<started<<" backCulled="<<culled<<" prepared="<<prepared
            <<" boxPlanes="<<nodePlanes<<" facePlanes="<<facePlanes<<" pointTests="<<points
            <<" walls_B="<<sizeof(Walls)<<" pool_B="<<peakPool*sizeof(Record)
            <<" links_B="<<peakLinks*sizeof(unsigned)<<" directory_B="<<sizeof(links)
            <<" peakTiles="<<peakTiles<<" refWrites_B="<<entries*sizeof(unsigned)<<'\n';
        cout<<"tile count="<<tiles<<" sites="<<sites<<" entries="<<entries
            <<" built="<<built<<" distinct="<<unique<<" view_B="<<sizeof(FaceList)<<'\n';
        curved::insist(sites==3016&&entries==149917&&built==unique,"duplicate tile face build");
    }
};
} // namespace residual
