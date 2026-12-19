// Private line-index experiment, single TU; reuse the exact archived geometry,
// all-hit and signed paths. No engine or renderer dependency.
#define main archived_sheets_driver
#include "sheets.cpp"
#undef main

namespace { namespace path_probe {
using Counts=array<int,layers>;
constexpr double left=lx-sizeL,right=lx+sizeL,row=ly+.07481;
constexpr int n=K+3;
using Points=array<V,n>;
Points edits() {
    Points q{};
    for(int i=0;i<K;i++)
        q[i]={left+2*sizeL*(i+.137+.68*rand01(mix(317+i)))/K,row,H};
    q[K]={left-.41,row,H};
    q[K+1]={right+.53,row,H};
    q[K+2]={q[K/2].x,row-.29,H}; // in square but off line
    return q;
}
struct Audit {
    long probes=0,sortCmp=0,events=0,groups=0,maxFan=0,constant=0,entries=0,alloc=0;
    long rankCmp=0,batched=0,deltaAdds=0,products=0,miss=0,clampBad=0,clampCode=0;
    long firstBad=0,firstCode=0,changed=0,changes=0,packed=0,lit=0,live=0,stableCodeChanges=0;
    array<long,3> missCode{};
    Work start,single,batch;
} stats;
struct Input {
    Counts root{};
    struct Event {double x;int draw,jump;};
    vector<Event> crossings;
};
struct Record {double x,t;};
struct Tape {
    vector<Record> rows;
    vector<Counts> verify; // audit only
    int seek(V q)const;
};
struct SiteData {
    Input in;
    array<Counts,n> truth{};
};
double weight(const Counts& counts,const vector<model::Draw>& draws) {
    double t=1;
    for(int d=0;d<layers;d++){
        assert(counts[d]>=0);
        for(int i=0;i<counts[d];i++)t*=1.-draws[d].opacity;
    }
    return t;
}
V radiance(int j,int f,V q,double t) {
    V p=ground(j);
    auto eye=model::camera_eye((49+f)/60.);
    Site s{p,unit(V{eye.x,eye.y,eye.z}-p),{.18,.18,.18},.81};
    return s.density(q-p)*(t*(4*sizeL*sizeL)*8.);
}
array<int,3> packRGB(V v) {
    V c=Film{v,1}.code();
    return {int(c.x+.5),int(c.y+.5),int(c.z+.5)};
}
// Freeze the query contract before implementing the index. An endpoint
// shortcut must fail even on the fixed mesh, as must stale in-line reuse.
void audit(const Tape& path,const SiteData& data,const Points& q,int j,int f,
           const vector<model::Draw>& draws) {
    array<int,3> prior{};
    for(int k=0;k<n;k++) {
        int i=k<K?((k*37+13)%K):k; // arbitrary seek order, all 64 once
        int pos=path.seek(q[i]);
        if((pos<0)!=(i>=K))throw runtime_error("wrong support admission");
        auto& actual=data.truth[i];
        const double ref=weight(actual,draws);
        double t;
        if(pos<0) {
            stats.miss++;
            t=ref; // paid all-hit miss
            int stale=i==K?0:i==K+1?int(path.rows.size())-1:path.seek(q[K/2]);
            stats.clampBad+=path.verify.at(stale)!=actual;
            bool wrong=packRGB(radiance(j,f,q[i],path.rows.at(stale).t))
                       !=packRGB(radiance(j,f,q[i],ref));
            stats.clampCode+=wrong;
            stats.missCode[i-K]+=wrong;
        } else {
            if(path.verify.at(pos)!=actual) {
                cerr<<"mismatch site "<<j<<" pose "<<f<<" edit "<<i<<" interval "<<pos<<"\n";
                throw runtime_error("joint count mismatch");
            }
            t=path.rows.at(pos).t;
            stats.live+=t>0;
            stats.firstBad+=path.verify.front()!=actual;
            stats.firstCode+=packRGB(radiance(j,f,q[i],path.rows.front().t))
                             !=packRGB(radiance(j,f,q[i],ref));
            stats.changes+=i>0&&actual!=data.truth[i-1];
            if(i>0&&actual==data.truth[i-1])
                stats.stableCodeChanges+=packRGB(radiance(j,f,q[i-1],t))!=packRGB(radiance(j,f,q[i],t));
        }
        V a=radiance(j,f,q[i],ref),b=radiance(j,f,q[i],t);
        if(bit_cast<array<uint64_t,3>>(a)!=bit_cast<array<uint64_t,3>>(b)||
           bit_cast<uint64_t>(ref)!=bit_cast<uint64_t>(t)||packRGB(a)!=packRGB(b))
            throw runtime_error("transmission, linear or code differs");
        if(pos>=0) {
            auto rgb=packRGB(a);
            stats.changed+=k>0&&prior!=rgb;
            stats.lit+=rgb!=array<int,3>{};
            stats.packed+=3;prior=rgb;
        }
    }
}

// A horizontal path crosses each projected edge at most once. Sign is
// the same as the bottom update in lookup(), not its vertical update.
void capture(Input& in,int d,const Scene& scene,const Indexed& topo,const Profile& profile,V p) {
    array<V,1> originOnLine{V{left,row,H}};
    in.root[d]=lookup(scene,topo,profile,p,originOnLine,stats.start,false)[0];
    for(auto mark:profile.edges) {
        ++stats.probes;
        auto edge=topo.edge(mark.id);
        V a=onLight(p,scene.v[edge.a]), b=onLight(p,scene.v[edge.b]);
        if((a.y<=row)==(b.y<=row))continue;
        double x=a.x+(b.x-a.x)*((row-a.y)/(b.y-a.y));
        if(x>left&&x<right)
            in.crossings.push_back({x,d,a.y<b.y?-mark.jump:mark.jump});
    }
}
Tape compile(Input& input,const vector<model::Draw>& draws) {
    Tape out;
    auto& e=input.crossings;
    sort(e.begin(),e.end(),[](auto a,auto b){++stats.sortCmp;return a.x<b.x;});
    Counts c=input.root;
    auto record=[&](double x){
        out.rows.push_back({x,weight(c,draws)});
        out.verify.push_back(c);
        for(int k:c)stats.products+=k;
    };
    record(left);
    for(size_t i=0;i<e.size();) {
        double x=e[i].x;
        do {c[e[i].draw]+=e[i].jump;++i;} while(i<e.size()&&e[i].x==x);
        ++stats.groups;
        if(c!=out.verify.back())record(x);
    }
    stats.events+=long(e.size());stats.maxFan=max(stats.maxFan,long(e.size()));
    stats.constant+=out.rows.size()==1;
    stats.entries+=long(out.rows.size());
    stats.alloc+=long(sizeof(out.rows)+out.rows.capacity()*sizeof(Record));
    return out;
}
int Tape::seek(V q)const {
    if(!(q.z==H&&q.y==row&&q.x>left&&q.x<right))return -1;
    int l=0,r=int(rows.size());
    while(l+1<r) {
        int m=(l+r)/2;++stats.rankCmp;
        if(q.x==rows[m].x)return -1; // never guess ownership at a stored boundary
        if(q.x<rows[m].x)r=m;else l=m;
    }
    return l;
}
// Strong fresh batched control: fixed line, stratified edit positions.
// Apply deltas to the first stratum they affect instead of sorting them.
void batchControl(const Input& in,const SiteData& data,const Points& q) {
    array<Counts,K> delta{};
    for(auto e:in.crossings) {
        int i=clamp(int((e.x-left)*K/(2*sizeL)),0,K-1);
        ++stats.batched;
        i+=q[i].x<e.x;
        if(i<K) {delta[i][e.draw]+=e.jump;++stats.deltaAdds;}
    }
    Counts c=in.root;
    for(int i=0;i<K;i++) {
        for(int d=0;d<layers;d++)c[d]+=delta[i][d];
        if(c!=data.truth[i])throw runtime_error("unsorted stratified control");
    }
}
int run_probe(){
    auto draws=model::scene();
    vector<SiteData> data(poses*S);
    const auto q=edits();
    array<V,K> strat{};
    copy_n(q.begin(),K,strat.begin());
    Work w;
    long mateSteps=0,starts=0,anchorEdges=0,visits=0,anchorMarks=0;
    long baseRays=0,extraRays=0,extraBox=0,extraTri=0,copies=0,multi=0;
    for(int d=0;d<layers;d++){
        const auto& draw=draws[d];
        Indexed topo(draw.mesh,w,true);
        mateSteps+=topo.steps;
        int frames=draw.kind==model::Motion::Static?1:poses;
        for(int f=0;f<frames;f++) {
            Scene scene(draw,(49+f)/60.,w);
            array<Profile,S> profiles;
            Anchor a;
            bin(scene,topo,profiles,w,true,&a);
            starts+=a.starts;anchorEdges+=a.edges;visits+=a.visits;anchorMarks+=a.marks;
            for(int j=0;j<S;j++) {
                V p=ground(j);
                auto& profile=profiles[j];
                Input partial;
                capture(partial,d,scene,topo,profile,p);
                auto batch=lookup(scene,topo,profile,p,strat,stats.batch,false);
                array<int,n> truth{};
                for(int i=0;i<n;i++){
                    if(i<K) {
                        truth[i]=scene.layers(p,q[i],w.pointBox,w.pointTri);
                        ++baseRays;multi+=truth[i]>1;
                        int single=lookup(scene,topo,profile,p,array<V,1>{q[i]},stats.single,false)[0];
                        if(batch[i]!=truth[i]||single!=truth[i])throw runtime_error("fresh signed mismatch");
                    }else{
                        truth[i]=scene.layers(p,q[i],extraBox,extraTri);
                        ++extraRays;
                    }
                }
                for(int g=f;g<(frames==1?poses:f+1);g++) {
                    auto& site=data[g*S+j];
                    site.in.root[d]=partial.root[d];
                    for(auto e:partial.crossings) {site.in.crossings.push_back(e);++copies;}
                    for(int i=0;i<n;i++)site.truth[i][d]=truth[i];
                }
            }
        }
    }
    cout<<"cold faces groups ambiguous clipped polygonVertices candidates projected segments bottom range samples tests inside sorted topologyB profileB nonempty peak anchorBox anchorTri pointBox pointTri\n";
    w.show("discovery");
    cout<<"mateProbes "<<mateSteps<<" anchor signs/edges/visits/updates "<<starts<<" "<<anchorEdges
        <<" "<<visits<<" "<<anchorMarks<<"\n";
    cout<<"inPath rays/multi "<<baseRays<<" "<<multi<<" miss rays/boxes/tris "<<extraRays
        <<" "<<extraBox<<" "<<extraTri<<"\n";
    cout<<"signed single/batch/start: samples bottom range tests inside\n";
    for(auto* k:{&stats.single,&stats.batch,&stats.start})
        cout<<k->samples<<" "<<k->bottom<<" "<<k->range<<" "<<k->tests<<" "<<k->inside<<"\n";
    vector<Tape> tapes;
    tapes.reserve(data.size());
    for(auto& site:data) {
        batchControl(site.in,site,q);
        tapes.push_back(compile(site.in,draws));
    }
    for(int f=0;f<poses;f++)for(int j=0;j<S;j++)audit(tapes[f*S+j],data[f*S+j],q,j,f,draws);
    auto& s=stats;
    cout<<"path probes "<<s.probes<<" eventCopies "<<copies<<" events "<<s.events<<" groups "<<s.groups
        <<" maxFan "<<s.maxFan<<" sortCmp "<<s.sortCmp<<" constant "<<s.constant<<" records "<<s.entries
        <<" captureMult "<<s.products<<"\n";
    cout<<"layout flatB "<<(data.size()+1)*sizeof(uint32_t)+s.entries*sizeof(Record)
        <<" vectorB "<<s.alloc<<" jointCountAuditB "<<s.entries*sizeof(Counts)
        <<" rankComparisons "<<s.rankCmp<<" stratChecks "<<s.batched<<" deltaAdds "<<s.deltaAdds<<"\n";
    cout<<"negative rootCountWrong "<<s.firstBad<<" rootRGBWrong "<<s.firstCode
        <<" staleMissCountWrong "<<s.clampBad<<" staleMissRGBWrong "<<s.clampCode<<"\n";
    cout<<"missRGB left/right/off "<<s.missCode[0]<<" "<<s.missCode[1]<<" "<<s.missCode[2]
        <<" stableCountsChangedRGB "<<s.stableCodeChanges<<"\n";
    cout<<"inSupport "<<data.size()*K<<" live "<<s.live<<" nonblack "<<s.lit
        <<" adjacentCountChanges "<<s.changes<<" shuffledRGBChanges "<<s.changed<<" packedChannels "
        <<s.packed<<" missQueries "<<s.miss<<"\n"<<flush;
    if(s.packed!=3L*poses*S*K||s.miss!=3L*poses*S||!s.firstCode||!s.clampCode||
       !s.changes||!s.changed||!s.stableCodeChanges||!multi||s.events!=copies)
        throw runtime_error("coverage or negative");
    cout<<"PASS all-hit counts, signed counts, joint path, weights, linear words, packed RGB and declines\n";
    return 0;
}
}}
int main(){return path_probe::run_probe();}
