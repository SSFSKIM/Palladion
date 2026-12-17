// Ordered heterogeneous draws. Validate the exact vertex input stream,
// including global draw identity and the unmodified per-shape vertex index.
#define MIXED_RUNS
#include "../2026-12-17-instance-runs/runs.cpp"
#include <map>
#include <set>
#include <span>
namespace mixed {
constexpr U page=32;
constexpr U commonLimit=(1u<<24)-1;
struct Rank {
    struct Block {U starts=0,prior=0,skip=0;};
    vector<Block> blocks;
    U size=0,count=0;
    void add(U n){
        assert(n && I(size)+n<=UINT32_MAX/3);
        while(blocks.size()<(size+n+31)/32)blocks.push_back({0,count+1,U(blocks.size()*32-size)});
        auto& b=blocks[size/32];
        if(!(size%32)){b.prior=count;b.skip=0;}
        b.starts|=1u<<(size%32);
        size+=n;++count;
    }
    pair<U,U> at(U tri)const{
        auto b=blocks.at(tri/32);
        U i=tri%32,m=b.starts&(~0u>>(31-i));
        U owner=b.prior+popcount(m)-1;
        return {owner,m?i-(31-countl_zero(m)):b.skip+i};
    }
};
struct Shape {
    U id;
    vector<U> index;
};
vector<Shape> assets(bool flat){
    vector<Shape> out;
    for(U id=0;id<std::size(shapes);id++){
        Shape a{id,{}};
        for(auto f:shapes[id].f)for(auto v:f)a.index.push_back(flat?U(a.index.size()):U(v));
        out.push_back(move(a));
    }
    return out;
}
struct Corner {U draw,vertex;bool operator==(const Corner&)const=default;};
struct Counts {
    I listed=0,corners=0,blocks=0,rankCommands=0,poseMax=0;
    I grouped=0,table=0,visits=0,indexCalls=0,indexSlots=0;
    I pages=0,hits=0,miss=0,lookups=0,uploaded=0,batchCalls=0,slotReads=0;
    I failed=0,redo=0,redoBlocks=0,redoIDs=0,peak=0;
    void report(int k,bool flat,int limit){
        cout<<"scene "<<k<<" flat "<<flat<<" budget "<<limit<<" listed "<<listed<<" corners "<<corners
            <<" grouped "<<grouped<<" tableB "<<table<<" visits "<<visits<<" groupedVS "<<indexCalls
            <<" groupedTableReads "<<indexSlots<<endl;
        cout<<"pullPasses "<<rankCommands<<" ticketsB "<<4*corners/3<<" rankWords "<<3*blocks
            <<" rankB "<<12*blocks+2*listed<<" peakRankB "<<poseMax<<endl;
        cout<<"pages "<<pages<<" hit "<<hits<<" miss "<<miss<<" keyCompares "<<lookups
            <<" pageUploadB "<<uploaded<<" pageVS "<<batchCalls<<" pageSlotsB "<<2*slotReads
            <<" refused "<<failed<<" pullRedoCorners "<<redo<<" redoRankB "<<12*redoBlocks+2*redoIDs<<" peakRetainedB "<<peak<<endl;
    }
};
struct Dictionary {
    using Key=vector<U>;
    struct Less {
        I* compares;
        bool operator()(const Key& a,const Key& b)const{
            for(size_t i=0;i<min(a.size(),b.size());i++){
                ++*compares;if(a[i]!=b[i])return a[i]<b[i];
            }
            return a.size()<b.size();
        }
    };
    map<Key,vector<U>,Less> pages;
    I used=0,budget;
    Dictionary(Counts& c,I limit):pages(Less{&c.lookups}),budget(limit){}
    const vector<U>* request(const vector<Shape>& meshes,Key key,Counts& c){
        auto it=pages.find(key);
        if(it!=pages.end()){++c.hits;return &it->second;}
        ++c.miss;
        I n=0;
        for(auto id:key)n+=meshes.at(id).index.size();
        // Count exact ID keys as well as the index payload. No eviction,
        // no partially published template, no warm credit after refusal.
        I bytes=n*4+key.size()*4;
        if(used+bytes>budget){++c.failed;return nullptr;}
        vector<U> words;
        for(U j=0;j<key.size();j++)for(U v:meshes[key[j]].index){
            assert(v<65536 && ((j<<16)|v)<=commonLimit);
            words.push_back((j<<16)|v);
        }
        used+=bytes;c.peak=max(c.peak,used);c.uploaded+=n*4;
        return &pages.emplace(move(key),move(words)).first->second;
    }
};
// Same 32-triangle independent batch model as the indexed study. On a
// native instanced command the transforms can't be shared across instances.
I distinct(span<const U> words){
    I calls=0;
    for(size_t n=0;n<words.size();n+=96){
        auto last=min(n+96,words.size());
        set<U> ids(words.begin()+n,words.begin()+last);
        calls+=ids.size();
    }
    return calls;
}
struct Pull {
    Rank rank;
    vector<uint16_t> list;
    vector<U> ticket;
    void add(U draw,U triangles){
        assert(draw<65535 && triangles && triangles<=65536);
        list.push_back(draw);rank.add(triangles);
        for(U t=0;t<triangles;t++)ticket.push_back((draw<<16)|t);
    }
    Corner fetch(const Scene& scene,const vector<Shape>& meshes,U vid)const{
        auto [row,tri]=rank.at(vid/3);
        U draw=list.at(row);
        U word=ticket.at(vid/3);
        assert((word>>16)==draw && (word&65535)==tri);
        return {draw,meshes.at(scene.items.at(draw).mesh).index.at(tri*3+vid%3)};
    }
};
void test(int kind,bool flat,int budget){
    auto meshes=assets(flat);
    Scene a(kind,320);Costs cost;
    auto masks=select(a,cost);
    Counts c;
    Dictionary dict(c,budget);
    for(int s=0;s<steps;s++){
        auto ids=sequence(a,masks,1u<<s);
        Plan reference;reference.submit(a,ids,3);
        c.grouped+=reference.runs.size();c.table+=reference.map.size()*2;
        c.visits+=reference.visits;
        for(auto r:reference.runs){
            I invoke=distinct(meshes[r.mesh].index)*r.count;
            c.indexCalls+=invoke;if(!r.step)c.indexSlots+=invoke;
        }
        I scratch=0;
        for(bool glass:{false,true}){
            Pull pull;vector<Corner> gold;
            for(auto i:ids)if(a.items[i].glass==glass){
                const auto& m=meshes.at(a.items[i].mesh);
                pull.add(i,m.index.size()/3);
                for(auto v:m.index)gold.push_back({U(i),v});
            }
            if(gold.empty())continue;
            ++c.rankCommands;c.listed+=pull.list.size();c.corners+=gold.size();
            c.blocks+=pull.rank.blocks.size();
            scratch+=12*pull.rank.blocks.size()+2*pull.list.size();
            for(U vid=0;vid<gold.size();vid++)assert(pull.fetch(a,meshes,vid)==gold[vid]);
            size_t pos=0;
            for(U i=0;i<pull.list.size();i+=page){
                Dictionary::Key key;
                U width=min(page,U(pull.list.size())-i),vertices=0;
                for(U j=0;j<width;j++){
                    U id=a.items[pull.list[i+j]].mesh;
                    key.push_back(id);vertices+=meshes[id].index.size();
                }
                ++c.pages;
                auto ptr=dict.request(meshes,move(key),c);
                if(!ptr){
                    c.redo+=vertices;c.redoIDs+=width;
                    Pull sub;
                    for(U j=0;j<width;j++){
                        auto id=pull.list[i+j];
                        sub.add(id,meshes[a.items[id].mesh].index.size()/3);
                    }
                    c.redoBlocks+=sub.rank.blocks.size();
                    for(U j=0;j<vertices;j++,pos++)assert(sub.fetch(a,meshes,j)==gold[pos]);
                    continue;
                }
                assert(ptr->size()==vertices);
                c.batchCalls+=distinct(*ptr);c.slotReads+=width;
                for(U v:*ptr){
                    U slot=v>>16;assert(slot<width);
                    Corner q{pull.list[i+slot],v&65535};
                    assert(q==gold.at(pos++));
                }
            }
            assert(pos==gold.size());
        }
        c.poseMax=max(c.poseMax,scratch);
    }
    assert(budget>4096?c.failed==0:c.failed>0);
    c.report(kind,flat,budget);
}
void stress(){
    Rank r;vector<pair<U,U>> ref;
    for(U n:{1,31,32,33,63,64,65,1,1,131079,1}){
        for(U i=0;i<n;i++)ref.emplace_back(r.count,i);
        r.add(n);
    }
    for(U i=0;i<ref.size();i++)assert(r.at(i)==ref[i]);
    Rank dense;
    for(U i=0;i<64;i++)dense.add(1);
    for(U i=0;i<64;i++)assert((dense.at(i)==pair<U,U>{i,0}));
    auto a=assets(false);
    Counts c;Dictionary small(c,2048);
    auto p=small.request(a,{2,3,2},c);
    auto q=small.request(a,{3,2,2},c);
    assert(p && q && p!=q && *p!=*q && small.request(a,{2,3,2},c)==p);
    cout<<"stress long "<<ref.size()<<" denseStarts "<<dense.size<<" orderedKeys "<<small.pages.size()<<endl;
}
}
int main(){
    mixed::stress();
    for(int k:{0,1,2,3,4})mixed::test(k,false,1<<20);
    mixed::test(3,true,1<<20);
    mixed::test(2,false,4096);
    cout<<"OK"<<endl;
}
