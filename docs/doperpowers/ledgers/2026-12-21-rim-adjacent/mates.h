#pragma once
// After rim-residual/flag.h. A mate is an opposite incidence in one
// draw's index buffer, never a positional weld. The world is immutable.
namespace residual {
class Mates {
    using Byte=std::uint8_t;
    using Key=diversity::Key;
    struct MeshIndex {
        const Draw* draw=nullptr;
        vector<Byte> code;
    };
    array<MeshIndex,14> mesh{};
    vector<Byte> parity;
    struct Build {
        long draws=0,vertices=0,faces=0,probes=0,pairs=0,open=0,same=0,multi=0,overflow=0;
        size_t scratch=0;
    } build;
    FlagBill bill;
    long groups=0,tagReads=0,toggles=0,lookups=0,exposed=0,openTests=0;
    long slowLists=0,slowEdges=0,slowFaces=0,slowKeys=0;

    static bool background(int id){return id!=1&&id!=5&&id!=6;}
    static int side(const Face& f){return 2*f.draw->id+int(!f.front);}

    // Two bits per corner: three possible pair slots at the lower
    // vertex (horizontal, vertical and diagonal suffice on a grid).
    // Code 3 is unpaired. Bit 6 redirects unpaired codes of a face
    // with an exceptional edge to the local multiplicity check.
    static void index(const Draw& d,MeshIndex& out,Build& b){
        ++b.draws;b.faces+=long(d.faces.size());b.vertices+=long(d.verts.size());
        curved::insist(d.verts.size()<=diversity::limit&&d.faces.size()<=size_t(INT32_MAX/3),
                       "mate index domain");
        out.draw=&d;
        out.code.assign(d.faces.size(),63);
        vector<int> heads(d.verts.size(),-1),next(3*d.faces.size());
        b.scratch=max(b.scratch,(heads.capacity()+next.capacity())*sizeof(int));
        auto ends=[&](int e){
            const auto& v=d.faces[e/3];
            return pair{v[e%3],v[(e+1)%3]};
        };
        for(int e=0;e<int(next.size());++e){
            auto [u,v]=ends(e);
            curved::insist(u>=0&&v>=0&&size_t(max(u,v))<heads.size(),"bad mate vertex");
            int& head=heads[min(u,v)];
            next[e]=head;head=e;
        }
        for(int& head:heads){
            unsigned slot=0;
            while(head>=0){
                int first=head,other=-1,count=1;
                head=next[first];
                const auto [u,v]=ends(first);
                // Drain the ENTIRE group before pairing. A third face
                // changes which two could cancel in a culled subset.
                for(int* at=&head;*at>=0;){
                    int k=*at;
                    const auto [a,c]=ends(k);
                    ++b.probes;
                    if(max(a,c)!=max(u,v)){at=&next[k];continue;}
                    *at=next[k];
                    if(++count==2)other=k;
                    else out.code[k/3]|=64;
                }
                if(count==1){++b.open;continue;}
                if(count==2&&ends(other).first==u){++b.same;continue;}
                if(count>2||slot==3){
                    if(count>2)++b.multi;else ++b.overflow;
                    out.code[first/3]|=64;out.code[other/3]|=64;
                    continue;
                }
                ++b.pairs;
                for(int k:{first,other})out.code[k/3]^=Byte((3u^slot)<<(2*(k%3)));
                ++slot;
            }
        }
    }

    // In the sorted control the events of an undirected signed edge
    // form 00...011...1. At most one pair straddles that boundary.
    // Only exactly two opposite events can leave NO segment to test.
    bool unmatched(const vector<Face>& faces,int signedDraw,Key key){
        ++slowEdges;
        int n=0;
        bool reverse=false;
        for(const auto& face:faces){
            ++slowFaces;
            if(side(face)!=signedDraw)continue;
            const auto& ids=face.draw->faces.at(face.index);
            for(int j=0;j<3;++j){
                ++slowKeys;
                auto k=diversity::key(side(face),ids[j],ids[(j+1)%3]);
                if((k>>1)!=(key>>1))continue;
                if(++n>2)return true;
                reverse|=k!=key;
            }
        }
        return n!=2||!reverse;
    }

    bool slow(const Camera& c,Pixel p,const vector<Face>& faces){
        ++slowLists;
        for(const auto& face:faces)if(background(face.draw->id)){
            const auto& ids=face.draw->faces.at(face.index);
            for(int j=0;j<3;++j){
                auto key=diversity::key(side(face),ids[j],ids[(j+1)%3]);
                if(unmatched(faces,side(face),key)&&diversity::touches(c,p,key,bill))return true;
            }
        }
        return false;
    }

    // Camera::collect walks each draw's BVH leaves in increasing face
    // ordinal. Use that only to establish uniqueness and reuse one
    // vertex scratch array. A reordered/duplicate input takes slow().
    bool test(const Camera& c,Pixel p,const vector<Face>& faces,size_t lo,size_t hi){
        ++groups;
        const auto& m=mesh[faces[lo].draw->id];
        bool found=false;
        // Both passes visit exactly the same faces. Unpaired bits are
        // consumed during the second pass even after a positive test,
        // so no clear, epoch wrap or cross-pixel state is needed.
        for(bool probe:{false,true})for(size_t i=lo;i<hi;++i){
            const auto& f=faces[i];
            const auto& v=m.draw->faces.at(f.index);
            unsigned code=m.code[f.index];
            ++tagReads;
            for(int j=0;j<3;++j){
                unsigned slot=(code>>(2*j))&3;
                int a=v[j],b=v[(j+1)%3];
                if(slot!=3){
                    auto& word=parity[min(a,b)];
                    Byte bit=Byte(1u<<(slot+3*unsigned(!f.front)));
                    if(!probe){word^=bit;++toggles;continue;}
                    ++lookups;
                    if(!(word&bit))continue;
                    word^=bit;++exposed;
                }else if(!probe)continue;
                if(found)continue;
                Key key=diversity::key(side(f),a,b);
                if(slot==3){
                    ++openTests;
                    if((code&64)&&!unmatched(faces,side(f),key))continue;
                }
                found=diversity::touches(c,p,key,bill);
            }
        }
        return found;
    }

    Mates()=default; // isolated synthetic topology only
public:
    explicit Mates(const World& world){
        size_t largest=0;
        for(const auto& d:world.draws)if(background(d.id)){
            index(d,mesh.at(d.id),build);
            largest=max(largest,d.verts.size());
        }
        parity.resize(largest);
    }

    bool classify(const Camera& c,Pixel p,const vector<Face>& faces){
        ++bill.queries;bill.faces+=long(faces.size());
        array<diversity::Range,28> depth{};
        array<int,28> used{};
        int n=0,prior=0,ordinal=-1;
        bool canonical=true;
        for(const auto& f:faces){
            const int id=f.draw->id;
            canonical&=id>prior||(id==prior&&f.index>ordinal);
            prior=id;ordinal=f.index;
            if(!background(id))continue;
            ++bill.background;
            canonical&=mesh.at(id).draw==f.draw;
            auto& d=depth.at(side(f));
            if(d.high==0){used[n++]=side(f);++bill.bands;}
            for(V v:{f.a,f.b,f.c}){
                double z=dot(v,c.forward);
                curved::insist(z>.1&&z<100,"flag clip domain");
                d.low=min(d.low,z);d.high=max(d.high,z);
            }
        }
        if(!n){++bill.empty;return false;}
        for(int i=0;i<n;++i)for(int j=0;j<i;++j){
            int a=used[i],b=used[j];
            if(a/2==b/2)continue;
            ++bill.comparisons;
            if(max(depth[a].low,depth[b].low)<=min(depth[a].high,depth[b].high)){
                ++bill.order;return true;
            }
        }
        if(!canonical){
            if(!slow(c,p,faces))return false;
            ++bill.edge;return true;
        }
        for(size_t i=0;i<faces.size();){
            auto* draw=faces[i].draw;
            size_t end=i+1;
            while(end<faces.size()&&faces[end].draw==draw)++end;
            if(background(draw->id)&&test(c,p,faces,i,end)){
                ++bill.edge;return true;
            }
            i=end;
        }
        return false;
    }

    static void controls(){
        Mates fixture;
        Draw d{};
        d.id=2;d.verts.resize(9);
        d.faces={{0,1,2},{1,0,3},{0,1,4},{5,6,7},{6,5,8}};
        auto& m=fixture.mesh[2];
        index(d,m,fixture.build);
        curved::insist(fixture.build.multi==1&&fixture.build.pairs==1&&
                       (m.code[0]&64)&&(m.code[1]&64)&&(m.code[2]&64)&&
                       (m.code[3]&3)==(m.code[4]&3)&&(m.code[3]&3)!=3,"mate topology control");
        Pose pose{};pose.d=&d;
        vector<Face> local;
        auto append=[&](int j){
            local.emplace_back(pose,d.faces[j],j);
            local.back().front=true;
        };
        auto exposed=[&]{return fixture.unmatched(local,4,diversity::key(4,0,1));};
        append(0);append(1);
        curved::insist(!exposed(),"culled nonmanifold pair");
        append(2);
        curved::insist(exposed(),"third incidence lost");
        local[2].front=false;
        curved::insist(!exposed(),"opposite side leaked");
        local[1].front=false;local[2].front=true;
        curved::insist(exposed(),"same direction cancelled");
        cout<<"matesControls pair=1 culled=1 nonmanifold=1 signed=1 sameDirection=1\n";
    }

    void print()const{
        size_t bytes=0;
        for(const auto& m:mesh)bytes+=m.code.capacity();
        curved::insist(toggles==lookups&&(toggles-exposed)%2==0,"mate parity accounting");
        cout<<"matesBuild draws="<<build.draws<<" faces="<<build.faces<<" vertices="<<build.vertices
            <<" incidences="<<3*build.faces<<" bucketTests="<<build.probes<<" pairs="<<build.pairs
            <<" boundary="<<build.open<<" sameDirection="<<build.same<<" nonmanifold="<<build.multi
            <<" excessPairs="<<build.overflow<<" topology_B="<<bytes<<" masks_B="<<parity.capacity()
            <<" object_B="<<sizeof(*this)<<" retained_B="<<sizeof(*this)+bytes+parity.capacity()
            <<" buildScratch_B="<<build.scratch
            <<" queryBands_B="<<28*(sizeof(diversity::Range)+sizeof(int))<<'\n';
        cout<<"mates queries="<<bill.queries<<" faces="<<bill.faces<<" background="<<bill.background
            <<" vertexDepths="<<3*bill.background<<" bands="<<bill.bands
            <<" intervalTests="<<bill.comparisons<<" orderFlags="<<bill.order<<" empty="<<bill.empty
            <<" drawGroups="<<groups<<" tagReads="<<tagReads<<" toggles="<<toggles
            <<" lookups="<<lookups<<" paired="<<(toggles-exposed)/2<<" unpaired="<<exposed
            <<" openTests="<<openTests<<" fallbackLists="<<slowLists<<" fallbackEdges="<<slowEdges
            <<" fallbackFaces="<<slowFaces<<" fallbackKeys="<<slowKeys
            <<" segments="<<bill.segments<<" vertexTransforms="<<2*bill.segments
            <<" planePairs="<<bill.planes<<" boundaryFlags="<<bill.edge
            <<" selected="<<bill.order+bill.edge<<" querySortTests=0\n";
    }
};
} // namespace residual
