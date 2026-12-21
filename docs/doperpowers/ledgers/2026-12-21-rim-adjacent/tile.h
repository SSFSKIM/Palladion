#pragma once
#include <bit>
namespace residual {
struct TraceBill {
    long tests=0,hits=0,normals=0,parallel=0,sReject=0,tReject=0,divides=0,depth=0;
    void print()const{
        cout<<"tileTrace tests="<<tests<<" hits="<<hits<<" normals="<<normals
            <<" parallel="<<parallel<<" rejectS="<<sReject<<" rejectT="<<tReject
            <<" barycentricDivides="<<divides<<" depthDivides="<<depth<<'\n';
        curved::insist(tests>0&&normals==3*hits&&
                       2*(tests-parallel-sReject-tReject)==divides,"direct work mismatch");
    }
};

// The only consumer here uses the direct ray test. Keep its common
// operands, not projective interpolation planes or eager normals.
// The camera outlives all pools and synchronous readers of this pose.
struct Record {
    const Pose* pose;
    const Draw* draw;
    int index;
    bool front;
    V a,b,c,e,f,r;
    Record(const Pose& p,array<int,3> ids,int j):pose(&p),draw(p.d),index(j){
        auto position=[&](int v){return p.origin+p.rot.map(draw->verts[v].p);};
        a=position(ids[0]);b=position(ids[1]);c=position(ids[2]);
        front=dot(a,cross(b,c))<0;
        e=b-a;f=c-a;r=cross(a*(-1),e);
    }
    double intersect(V ray,V& n,TraceBill& bill)const{
        ++bill.tests;
        const V p=cross(ray,f);
        const double d=dot(e,p);
        if(abs(d)<1e-18){++bill.parallel;return 0;}
        // A division with opposite signs could round to -0, which
        // passes the scalar test. Reject only when the magnitude of
        // the quotient is at least 2^-1022 (bounded fixture inputs).
        auto negative=[&](double v){
            return (v<0)!=(d<0)&&abs(v)>=0x1p-512&&abs(d)<=0x1p510;
        };
        const double u=dot(a*(-1),p);
        if(negative(u)){++bill.sReject;return 0;}
        const double v=dot(ray,r);
        if(negative(v)){++bill.tReject;return 0;}
        bill.divides+=2;
        const double s=u/d,t=v/d;
        if(s<0||t<0||s+t>1)return 0;
        ++bill.depth;
        const double z=dot(f,r)/d;
        if(!(z>=.1&&z<=100))return 0;
        ++bill.hits;bill.normals+=3;
        const auto& ids=draw->faces[index];
        auto normal=[&](int j){return pose->rot.map(draw->verts[ids[j]].n);};
        n=normalize(normal(0)*(1-s-t)+normal(1)*s+normal(2)*t)*(d>0?1:-1);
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
    static bool exact(const Face& a,const Record& b){
        auto same=[](V u,V v){return u.x==v.x&&u.y==v.y&&u.z==v.z;};
        return a.draw==b.draw&&a.index==b.index&&a.front==b.front&&
               same(a.a,b.a)&&same(a.b,b.b)&&same(a.c,b.c);
    }
    long built=0,unique=0,tiles=0,sites=0,entries=0;
    vector<Record> pool;
    vector<V> audit;
    TraceBill bill;
    long verified=0;
    array<vector<unsigned>,64> links;
    long nodes=0,scalarNodes=0,leaf=0,scalarLeaf=0,started=0,culled=0;
    long nodePlanes=0,facePlanes=0,points=0,prepared=0;
    long minTests=0,boxReuse=0,faceReuse=0,sharedWalls=0,opposites=0;
    size_t peakPool=0,peakLinks=0,peakTiles=0;

    // In camera-local space the two x walls of the pixel cone
    // depend on the column only; y walls depend on the row only.
    // Use exactly the scalar affine forms and original tolerances.
    // Even for triangles, each plane may pass on a different vertex.
    using Plane=Frustum::Plane;
    // 0 = unseen; bit 0 accepts the low-side plane, bit 1
    // accepts its negation. In the tolerance band BOTH pass.
    static Mask sides(double d){return Mask(d>=-1.e-8)|(Mask(d<=1.e-8)<<1);}
    static void wallControls(){
        for(double d:{-2.e-8,-1.e-8,-1.e-12,0.,1.e-12,1.e-8,2.e-8}){
            const Mask flags=sides(d);
            curved::insist(bool(flags&1)==(d>=-1.e-8)&&bool(flags&2)==(-d>=-1.e-8),
                           "shared vertex lost the tolerance band");
        }
    }
    long vertexQueries=0,vertexHits=0,evictions=0,newTags=0,cacheClears=0;
    // A direct-mapped 512 B cache per draw and tile. The top 24
    // bits identify a vertex by index+1. Nineteen walls (9 per
    // axis plus near) take 38 bits. Replacing a tag erases all
    // tests, including any bits shared with the opposite wall.
    using Cache=array<Mask,64>;
    bool accepts(Cache& cache,const Draw& draw,int v,Plane q,int id){
        ++vertexQueries;
        auto& record=cache[unsigned(v)%cache.size()];
        const Mask tag=Mask(v)+1;
        if((record>>40)!=tag){
            evictions+=record!=0;
            ++newTags;record=tag<<40;
        }
        const bool high=id!=32&&(id&8);
        const int boundary=id==32?18:9*(id/16)+(id%8)+int(high);
        const int shift=2*boundary;
        auto pair=(record>>shift)&3;
        if(!pair){
            ++points;
            const double d=dot(q.n,draw.verts[v].p)+q.h;
            pair=sides(high?-d:d);
            record|=pair<<shift;
        }else ++vertexHits;
        return pair&(high?2:1);
    }
    struct Walls {
        Plane near;
        array<array<Plane,2>,8> column,row;
        Mask keep(Mask mask,auto pass)const{
            if(!pass(near,32))return 0;
            constexpr Mask stripe=0x0101010101010101ULL;
            for(Mask bits=mask;bits;){
                const int x=std::countr_zero(bits)%8;
                const Mask at=stripe<<x;
                if(!pass(column[x][0],x)||!pass(column[x][1],8+x))mask&=~at;
                bits&=~at;
            }
            for(Mask bits=mask;bits;){
                const int y=std::countr_zero(bits)/8;
                const Mask at=Mask{255}<<(8*y);
                if(!pass(row[y][1],24+y)||!pass(row[y][0],16+y))mask&=~at;
                bits&=~at;
            }
            return mask;
        }
    };
    void traverse(const Camera& c,Pixel origin,Mask wanted,auto emit){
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
                // Screen y increases down. Store low then high in
                // screen order; evaluate high first as in Camera.
                f.row[k]={plane(c.up*(-1)+c.forward*((c.height*.5-y)/c.focal)),
                          plane(c.up+c.forward*((y+1-c.height*.5)/c.focal))};
            }
            // Neighbours form a wall twice, with opposite signs.
            // Establish that on the actual rounded coefficients,
            // including the affine offset, before transferring a proof.
            for(const auto* axis:{&f.column,&f.row})for(int k=1;k<8;++k){
                const Plane a=(*axis)[k-1][1],b=(*axis)[k][0];
                curved::insist(a.n.x==-b.n.x&&a.n.y==-b.n.y&&a.n.z==-b.n.z&&a.h==-b.h,
                               "rounded tile sides not opposite");
                ++sharedWalls;
            }
            // The box maximum for one orientation is the negative
            // minimum for the other. A strict rejection therefore
            // certifies the opposite side on this box and both
            // descendants. Only the near plane gets an extra minimum.
            curved::insist(p.d->verts.size()<(1u<<24),"vertex tag domain");
            Cache cache{};
            ++cacheClears;
            auto visit=[&](auto&& self,int index,Mask mask,Mask proven)->void{
                const auto& box=p.d->boxes[index];
                ++nodes;scalarNodes+=std::popcount(mask);
                mask=f.keep(mask,[&](Plane q,int id){
                    const Mask flag=Mask{1}<<id;
                    if(proven&flag){++boxReuse;return true;}
                    ++nodePlanes;
                    const V v{q.n.x>0?box.hi.x:box.lo.x,q.n.y>0?box.hi.y:box.lo.y,
                              q.n.z>0?box.hi.z:box.lo.z};
                    if(dot(q.n,v)+q.h< -1.e-8){
                        if(id!=32){
                            const int lane=id%16;
                            if(lane!=0&&lane!=15){
                                proven|=Mask{1}<<(lane<8?id+7:id-7);
                                ++opposites;
                            }
                        }
                        return false;
                    }
                    if(id!=32)return true;
                    ++minTests;
                    const V u{q.n.x>0?box.lo.x:box.hi.x,q.n.y>0?box.lo.y:box.hi.y,
                              q.n.z>0?box.lo.z:box.hi.z};
                    if(dot(q.n,u)+q.h>=-1.e-8)proven|=flag;
                    return true;
                });
                if(!mask)return;
                if(box.right){self(self,index+1,mask,proven);self(self,box.right,mask,proven);return;}
                for(int j=box.begin;j<box.end;++j){
                    ++leaf;scalarLeaf+=std::popcount(mask);
                    const auto& ids=p.d->faces[j];
                    const Mask use=f.keep(mask,[&](Plane q,int id){
                        if(proven&(Mask{1}<<id)){++faceReuse;return true;}
                        ++facePlanes;
                        for(int v:ids)if(accepts(cache,*p.d,v,q,id))return true;
                        return false;
                    });
                    if(!use)continue;
                    ++started;
                    Record face(p,ids,j);
                    if(!face.front&&p.d->m.opacity==1){++culled;continue;}
                    ++built;
                    emit(face,use);
                }
            };
            visit(visit,0,wanted,0);
        }
    }
    void gather(const Camera& c,Pixel origin,Mask wanted){
        pool.clear();
        for(auto& list:links)list.clear();
        traverse(c,origin,wanted,[&](const Record& face,Mask use){
            const auto slot=unsigned(pool.size());
            pool.push_back(face);
            for(Mask bits=use;bits;bits&=bits-1)links[std::countr_zero(bits)].push_back(slot);
        });
        size_t reserved=0;
        for(const auto& list:links)reserved+=list.capacity();
        peakPool=max(peakPool,pool.capacity());peakLinks=max(peakLinks,reserved);
    }

public:
    template<class Points,class Use>
    void each(const Camera& c,const Points& points,Use use){
        wallControls();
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
                // Oracle only. Check ordered positions, facing and
                // identity; normals are checked per accepted ray.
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
    // This route is only for four known ray directions per pixel.
    // The adaptive lighting route needs the face list to decide
    // what to sample and keeps its original materialized path.
    struct Bundle {
        array<V,4> ray;
        array<Stack,4> hits;
        int candidates;
    };
    long streamMax=0,streamDepth=0,streamHits=0;
    bool streamed=false;
    struct Region {int tile;Mask bits;};
    template<bool Ordinals=false,class Publish,class Requests=vector<Region>>
    void fixed(const Camera& c,Publish publish,const Requests* requests=nullptr){
        wallControls();
        streamed=true;
        array<Bundle,64> rows;
        auto process=[&](int x,int y,Mask wanted){
            Mask mask=0;
            ++tiles;
            for(int j=0;j<64;++j){
                Pixel p{x+j%8,y+j/8};
                if(p.first>=c.width||p.second>=c.height||!(wanted&(Mask{1}<<j)))continue;
                mask|=Mask{1}<<j;
                auto& row=rows[j];
                row.candidates=0;
                for(int k=0;k<4;++k){
                    const auto off=ballLight::lanes[k];
                    row.ray[k]=c.ray(p.first+off[0],p.second+off[1]);
                    row.hits[k].clear();
                }
            }
            traverse(c,{x,y},mask,[&](const Record& face,Mask use){
                for(Mask bits=use;bits;bits&=bits-1){
                    auto& row=rows[std::countr_zero(bits)];
                    for(int k=0;k<4;++k){
                        V n;
                        const double z=face.intersect(row.ray[k],n,bill);
                        if(z>=.1&&z<=100)row.hits[k].push_back({Ordinals?face.index:row.candidates,face.draw->id,z,n});
                    }
                    ++row.candidates;++entries;
                }
            });
            // Count allocated payload including stacks high-watered
            // by previous tiles, not just the current live hit count.
            long reserved=0,live=0;
            for(int j=0;j<64;++j)for(const auto& lane:rows[j].hits){
                reserved+=long(lane.capacity());
                if(mask&(Mask{1}<<j)){
                    live+=long(lane.size());
                    streamDepth=max(streamDepth,long(lane.size()));
                }
            }
            streamMax=max(streamMax,reserved);streamHits=max(streamHits,live);

            // Audit on the sealed tile before either side orders or
            // coalesces hits. The scalar list never enters publish.
            set<pair<int,int>> distinct;
            vector<Face> check;
            for(Mask bits=mask;bits;bits&=bits-1){
                int j=std::countr_zero(bits);
                Pixel p{x+j%8,y+j/8};
                ++sites;
                auto& row=rows[j];
                c.collect(p.first,p.second,check);
                curved::insist(row.candidates==int(check.size()),"stream cone count changed");
                for(const auto& f:check)distinct.emplace(f.draw->id,f.index);
                for(int k=0;k<4;++k){
                    const auto& raw=row.hits[k];
                    size_t matched=0;
                    for(int i=0;i<row.candidates;++i){
                        ++verified;
                        V n;
                        const double z=check[i].direct(row.ray[k],n);
                        if(z>=.1&&z<=100){
                            const auto& h=raw.at(matched++);
                            curved::insist(h.at==(Ordinals?check[i].index:i)&&h.draw==check[i].draw->id&&h.z==z&&
                                           h.normal.x==n.x&&h.normal.y==n.y&&h.normal.z==n.z,
                                           "stream hit changed");
                        }
                    }
                    curved::insist(matched==raw.size(),"stream surplus hit");
                }
                publish(p,row);
            }
            unique+=long(distinct.size());
        };
        if(requests){
            for(auto item:*requests)process(item.tile%c.width,item.tile/c.width,item.bits);
        }else{
            for(int y=0;y<c.height;y+=8)for(int x=0;x<c.width;x+=8)process(x,y,~Mask{0});
        }
        noMaterialization();
    }
    long traceCount()const{return bill.tests;}
    void noMaterialization()const{
        curved::insist(pool.capacity()==0&&peakLinks==0,"whole tile still materialized");
    }
    void print(long expectSites=3016,long expectFaces=149917,long expectTests=387006)const{
        curved::insist(verified==bill.tests&&verified==expectTests,"incomplete ray audit");
        bill.print();
        if(streamed)cout<<"stream livePeak="<<streamHits<<" maxLane="<<streamDepth
            <<" stacks_B="<<streamMax*sizeof(Hit)<<" bundles_B="<<64*sizeof(Bundle)
            <<" hitWrites_B="<<bill.hits*sizeof(Hit)<<'\n';
        curved::insist(vertexHits+points==vertexQueries&&vertexHits>0,"vertex test accounting");
        cout<<"tileVertex queries="<<vertexQueries<<" reused="<<vertexHits<<" computed="<<points
            <<" tags="<<newTags<<" replacements="<<evictions<<" cache_B="<<sizeof(Cache)
            <<" clear_B="<<cacheClears*sizeof(Cache)<<'\n';
        cout<<"tileInherited extraMin="<<minTests<<" skippedBoxes="<<boxReuse
            <<" skippedFaces="<<faceReuse<<" sharedWalls="<<sharedWalls
            <<" oppositeProofs="<<opposites<<" totalPlaneDots="<<minTests+nodePlanes+points<<'\n';
        curved::insist(opposites&&boxReuse&&faceReuse,"no inherited plane proof");
        cout<<"tileWork scalarNodes="<<scalarNodes<<" nodes="<<nodes
            <<" scalarFaceBuilds="<<scalarLeaf<<" leafVisits="<<leaf
            <<" starts="<<started<<" backCulled="<<culled<<" prepared="<<prepared
            <<" boxPlanes="<<nodePlanes<<" facePlanes="<<facePlanes<<" pointTests="<<points
            <<" walls_B="<<sizeof(Walls)<<" pool_B="<<peakPool*sizeof(Record)
            <<" links_B="<<peakLinks*sizeof(unsigned)<<" directory_B="<<sizeof(links)
            <<" peakTiles="<<peakTiles<<" refWrites_B="<<(streamed?0:entries*sizeof(unsigned))<<'\n';
        cout<<"tile count="<<tiles<<" sites="<<sites<<" entries="<<entries
            <<" built="<<built<<" distinct="<<unique<<" view_B="<<(streamed?0:sizeof(FaceList))<<'\n';
        curved::insist(sites==expectSites&&entries==expectFaces&&built==unique,"duplicate tile face build");
    }
};
} // namespace residual
