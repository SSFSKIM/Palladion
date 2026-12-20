#pragma once
// After the frozen transfer driver and residual aliases. A routing hint
// about the exposed suffix, NOT an admission or visibility certificate.
namespace residual {
struct FlagBill {
    long queries=0,covered=0,collections=0,faces=0,background=0,empty=0;
    long bands=0,comparisons=0,order=0,edge=0,keys=0,sortTests=0,cancelled=0;
    long segments=0,planes=0,peakKeys=0;
    void print()const{
        curved::insist(queries==covered+collections&&order+edge+empty<=collections,
                       "diversity flag accounting");
        cout<<"flag queries="<<queries<<" noComplement="<<covered
            <<" collections="<<collections<<" collectedFaces="<<faces
            <<" backgroundFaces="<<background<<" floorOnly="<<empty
            <<" vertexDepths="<<3*background<<" signedBands="<<bands
            <<" intervalTests="<<comparisons<<" orderFlags="<<order
            <<" keys="<<keys<<" sortTests="<<sortTests<<" pairsCancelled="<<cancelled
            <<" segmentTests="<<segments<<" vertexTransforms="<<2*segments
            <<" planePairs="<<planes<<" peakKeyBytes="<<peakKeys*sizeof(std::uint64_t)
            <<" boundaryFlags="<<edge<<" selected="<<order+edge<<'\n';
    }
};

namespace diversity {
// Mesh adjacency within this one collected pose. Keys never survive a
// call. Same-facing interior edges occur once each way; do not cancel
// between draw IDs, opposite-facing sheets, or unwelded vertex seams.
using Key=std::uint64_t;
constexpr Key limit=Key(1)<<20;
inline Key key(int side,int a,int b){
    curved::insist(a>=0&&b>=0&&Key(a)<limit&&Key(b)<limit,"edge key overflow");
    return ((Key(side)*limit+min(a,b))*limit+max(a,b))*2+(a>b);
}

struct Range {
    double low=100,high=0;
};

// Compare the actual segment with the pixel cone. An unmatched edge
// outside the square is normal at the fringe of a culled collection.
inline bool touches(const Camera& c,Pixel p,Key value,FlagBill& bill){
    ++bill.segments;
    value>>=1;
    int b=int(value%limit);value/=limit;
    int a=int(value%limit);value/=limit;
    const auto& pose=c.poses.at(value/2-1);
    auto distances=[&](int id){
        V q=pose.origin+pose.rot.map(pose.d->verts[id].p);
        double z=dot(q,c.forward);
        double x=c.focal*dot(q,c.right)+(.5*c.width-p.first)*z;
        double y=-c.focal*dot(q,c.up)+(.5*c.height-p.second)*z;
        return array<double,4>{x,z-x,y,z-y};
    };
    const auto left=distances(a),right=distances(b);
    double lo=0,hi=1;
    for(int i=0;i<4;++i){
        ++bill.planes;
        // Same guard as Camera::collect, in focal-scaled coordinates.
        double u=left[i]+1e-8*c.focal,v=right[i]+1e-8*c.focal;
        if(u<0&&v<0)return false;
        if(u<0)lo=max(lo,u/(u-v));
        if(v<0)hi=min(hi,u/(u-v));
        if(lo>hi)return false;
    }
    return true;
}

inline bool classify(const Camera& c,Pixel p,const vector<Face>& faces,FlagBill& cost){
    array<Range,28> depth{};
    array<int,28> used{};
    int n=0;
    vector<Key> events;
    for(const Face& face:faces){
        const int id=face.draw->id;
        // The opaque floor spans this population. The wave and sphere
        // masks have separate geometric weights in both estimators.
        if(id==1||id==5||id==6)continue;
        ++cost.background;
        int side=2*id+int(!face.front);
        auto& d=depth.at(side);
        if(d.high==0){used[n++]=side;++cost.bands;}
        for(V v:{face.a,face.b,face.c}){
            double z=dot(v,c.forward);
            curved::insist(z>.1&&z<100,"flag clip domain");
            d.low=min(d.low,z);d.high=max(d.high,z);
        }
        const auto& ids=face.draw->faces.at(face.index);
        for(int j=0;j<3;++j)events.push_back(key(side,ids[j],ids[(j+1)%3]));
    }
    if(!n){++cost.empty;return false;}
    cost.keys+=long(events.size());
    cost.peakKeys=max(cost.peakKeys,long(events.capacity()));

    // Different draws can exchange order INSIDE a pixel without a
    // silhouette. Distinct depth bands exclude that case; overlap is
    // only suspicion. Keep separate bands for entry and exit faces.
    for(int i=0;i<n;++i)for(int j=0;j<i;++j){
        int a=used[i],b=used[j];
        if(a/2==b/2)continue;
        ++cost.comparisons;
        if(max(depth[a].low,depth[b].low)<=min(depth[a].high,depth[b].high)){
            ++cost.order;
            return true;
        }
    }

    sort(events.begin(),events.end(),[&](Key a,Key b){
        ++cost.sortTests;return a<b;
    });
    for(size_t i=0;i<events.size();){
        Key value=events[i++];
        if(i<events.size()&&events[i]==(value^Key(1))){
            ++i;++cost.cancelled;
        }else if(touches(c,p,value,cost)){
            ++cost.edge;
            return true;
        }
    }
    return false;
}
} // namespace diversity

// Neither the weights nor the paid centroid is needed. In this study
// re-collect for isolation, without tracing or shading. A fused caller
// can pass its original Camera::collect output directly to classify.
inline bool flag(const Camera& c,Pixel p,const Mask& m,const array<double,4>&,
                 const Sample&,FlagBill& cost){
    ++cost.queries;
    if(m.sphere.a>=1){++cost.covered;return false;}
    vector<Face> faces;
    c.collect(p.first,p.second,faces);
    ++cost.collections;
    cost.faces+=long(faces.size());
    return diversity::classify(c,p,faces,cost);
}
} // namespace residual
