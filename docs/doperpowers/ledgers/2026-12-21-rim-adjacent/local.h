#pragma once
namespace residual {
// Query-local scratch. No welded vertices or neighbour topology.
// Defer all edge work until after the same signed depth-band test.
struct Local {
    using Key=diversity::Key;
    struct Group {
        Key base;
        unsigned face;
        std::uint16_t next;
        std::uint8_t seen,corner;
        // The sorted control cancels one opposite pair only. A second
        // occurrence in either direction leaves a boundary, even with
        // two each way. Parity alone would silently drop it.
        void add(unsigned bit){seen|=(seen&bit)?4:bit;}
        bool cancelled()const{return seen==3;}
    };
    vector<Group> groups;
    array<unsigned,256> head;
    array<Key,4> live{};
    FlagBill bill;
    long queries=0,scans=0,passes=0,events=0,unique=0,tests=0,peak=0;

    void reset(){groups.clear();live.fill(0);}
    void add(Key key,unsigned face=0,int corner=0){
        ++events;
        const Key base=key>>1;
        const unsigned bit=1u<<(key&1);
        // Mix both vertex indices into the bucket number. Never use a
        // bucket as identity; compare the entire signed-draw edge.
        const unsigned h=unsigned((base*0x9e3779b97f4a7c15ULL)>>56);
        const Key mark=Key(1)<<(h%64);
        unsigned first=0;
        if(live[h/64]&mark){
            first=head[h];
            for(unsigned i=first;i;i=groups[i-1].next){
                ++tests;
                if(groups[i-1].base==base){groups[i-1].add(bit);return;}
            }
        }
        ++unique;
        curved::insist(groups.size()<65535,"too many local edges");
        groups.push_back({base,face,std::uint16_t(first),std::uint8_t(bit),std::uint8_t(corner)});
        peak=max(peak,long(groups.size()));
        head[h]=unsigned(groups.size());
        live[h/64]|=mark;
    }
    static void controls(){
        Local l;
        auto a=diversity::key(4,2,9),b=diversity::key(4,9,2);
        l.add(b);l.add(a);
        curved::insist(l.groups.size()==1&&l.groups[0].cancelled(),"lost interior");
        l.add(a);l.add(b);
        curved::insist(!l.groups[0].cancelled(),"unwelded multiplicity");
        l.reset();
        l.add(a);l.add(diversity::key(5,9,2));l.add(diversity::key(6,9,2));
        curved::insist(l.groups.size()==3&&!l.groups[0].cancelled(),"joined sheets");
        l.reset();
        for(int i=0;i<513;++i)l.add(diversity::key(4,i,i+1));
        for(int i=512;i>=0;--i)l.add(diversity::key(4,i+1,i));
        curved::insist(l.groups.size()==513&&all_of(l.groups.begin(),l.groups.end(),
                       [](Group v){return v.cancelled();}),"bucket collision");
    }
    // Use endpoints transformed during collection. Visit lower
    // vertex index first, like the frozen sorted arm (floating-point
    // clipping need not be invariant to reversing a segment).
    bool crosses(const Camera& c,Pixel p,const Face& f,int corner){
        const auto& ids=f.draw->faces.at(f.index);
        int i=corner,j=(corner+1)%3;
        if(ids[i]>ids[j])swap(i,j);
        auto planes=[&](int k){
            const V& q=k==0?f.a:k==1?f.b:f.c;
            double z=dot(q,c.forward);
            double x=c.focal*dot(q,c.right)+(.5*c.width-p.first)*z;
            double y=-c.focal*dot(q,c.up)+(.5*c.height-p.second)*z;
            return array<double,4>{x,z-x,y,z-y};
        };
        const auto a=planes(i),b=planes(j);
        ++bill.segments;
        double lo=0,hi=1;
        for(int k=0;k<4;++k){
            ++bill.planes;
            double u=a[k]+1e-8*c.focal,v=b[k]+1e-8*c.focal;
            if(u<0&&v<0)return false;
            if(u<0)lo=max(lo,u/(u-v));
            if(v<0)hi=min(hi,u/(u-v));
            if(lo>hi)return false;
        }
        return true;
    }
    static bool background(int id){return id!=1&&id!=5&&id!=6;}
    bool classify(const Camera& c,Pixel p,const vector<Face>& faces){
        ++queries;
        curved::insist(faces.size()<65536,"unexpected face count");
        array<diversity::Range,28> depth{};
        array<int,28> used;
        int count=0;
        size_t first=faces.size(),end=0;
        for(size_t i=0;i<faces.size();++i){
            const auto& f=faces[i];
            if(!background(f.draw->id))continue;
            ++bill.background;
            first=min(first,i);end=i+1;
            int side=2*f.draw->id+int(!f.front);
            auto& d=depth.at(side);
            if(!d.high)used[count++]=side;
            for(auto v:{f.a,f.b,f.c}){
                double z=dot(v,c.forward);
                curved::insist(z>.1&&z<100,"local clip domain");
                d.low=min(d.low,z);d.high=max(d.high,z);
            }
        }
        if(!count){++bill.empty;return false;}
        for(int i=0;i<count;++i)for(int j=0;j<i;++j){
            int a=used[i],b=used[j];
            if(a/2==b/2)continue;
            ++bill.comparisons;
            if(max(depth[a].low,depth[b].low)<=min(depth[a].high,depth[b].high)){
                ++bill.order;return true;
            }
        }
        ++passes;
        reset();
        for(size_t i=first;i<end;++i){
            ++scans;
            const auto& f=faces[i];
            if(!background(f.draw->id))continue;
            const auto& ids=f.draw->faces.at(f.index);
            const int side=2*f.draw->id+int(!f.front);
            for(int j=0;j<3;++j)add(diversity::key(side,ids[j],ids[(j+1)%3]),unsigned(i),j);
        }
        for(auto g:groups){
            if(g.cancelled())continue;
            if(crosses(c,p,faces.at(g.face),g.corner)){++bill.edge;return true;}
        }
        return false;
    }
    void print()const{
        curved::insist(!bill.sortTests&&passes+bill.empty+bill.order==queries,"local routing");
        cout<<"local queries="<<queries<<" background="<<bill.background<<" empty="<<bill.empty
            <<" order="<<bill.order<<" boundary="<<bill.edge<<" secondPass="<<passes
            <<" rescanFaces="<<scans<<" events="<<events<<" groups="<<unique
            <<" keyComparisons="<<tests<<" segments="<<bill.segments<<" planes="<<bill.planes
            <<" vertexTransforms=0 peakGroups="<<peak<<" capacity_B="<<groups.capacity()*sizeof(Group)
            <<" directory_B="<<sizeof(head)+sizeof(live)<<" clear_B="<<passes*sizeof(live)<<'\n';
    }
};
} // namespace residual
