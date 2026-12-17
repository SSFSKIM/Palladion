#pragma once
// Bounded local storage for eight complete poses of up to 16 pixels.
namespace many {
constexpr int Capacity=1024,Owners=128;
struct Hit {
    unsigned facing;
    Proposed q;
    Words goal;
};
struct Item {
    Pixel p;
    vector<Hit> hits;
    Result goal;
    uint32_t rgb;
    explicit Item(Pixel px):p(std::move(px)){}
    void build(const Rig& r,const Edit& e){
        vector<Words> data;
        hits.clear();
        for(auto& f:p.factors){
            Cold original(f,r),fresh(f,e.next);
            auto q=update(f,original.withoutKey,r,e,true);
            auto target=packHalf(fp(fresh.total*f.alpha),f.alpha);
            hits.push_back({fresh.lit,q,target});data.push_back(target);
        }
        goal=fold(p,data);
        rgb=pack(encode(goal.env.o+Series::view(goal.s/goal.env.w)*goal.env.w));
    }
};
struct Pass {
    Groups full,patch,redo;
    long count=0,miss=0;
    void add(const Hit& h){
        ++count;miss+=!h.q.pass;
        full.add(h.facing);patch.add(h.q.mask);
        if(!h.q.pass)redo.add(h.facing);
    }
    void flush(){full.flush();patch.flush();redo.flush();}
    void print(const char* label){
        flush();
        cout<<label<<" hits "<<count<<" failed "<<miss<<" fresh "<<full.slots
            <<" patch "<<patch.slots<<" repair "<<redo.slots<<" sum "<<patch.slots+redo.slots;
    }
};
// Control: one masked stream per pixel and pose. Choose a head which can
// serve all remaining lanes, or the busiest ready head to break a cycle.
// A split hit must shade and test again when its other lanes become ready.
struct Fused {
    vector<vector<const Hit*>> streams;
    long tokens=0,heads=0;
    void append(const Item& a){
        for(int t=0;t<8;t++){
            streams.emplace_back();
            array<size_t,4> next{};
            int left=0;
            for(int k=0;k<4;k++)left+=a.p.lanes[4*t+k].size();
            while(left){
                int best=-1,score=-1;
                for(int k=0;k<4;k++){
                    auto& lane=a.p.lanes[4*t+k];
                    if(next[k]==lane.size())continue;
                    ++heads;
                    int id=lane[next[k]].index,n=0;
                    bool complete=true;
                    for(int j=0;j<4;j++){
                        auto& l=a.p.lanes[4*t+j];
                        if(next[j]==l.size())continue;
                        if(l[next[j]].index==id)++n;
                        else if(any_of(l.begin()+next[j],l.end(),[&](Link b){return b.index==id;}))complete=false;
                    }
                    if(complete)n+=8;
                    if(n>score){score=n;best=id;}
                }
                assert(best>=0);
                for(int k=0;k<4;k++){
                    auto& l=a.p.lanes[4*t+k];
                    if(next[k]<l.size()&&l[next[k]].index==best){++next[k];--left;}
                }
                ++tokens;streams.back().push_back(&a.hits[best]);
            }
        }
    }
    void print()const{
        long fresh=0,patch=0,inlineRedo=0,slots=0;
        for(size_t i=0;i<streams.size();i+=32)for(size_t step=0;;step++){
            unsigned f=0,p=0,r=0;bool any=false;
            for(size_t k=i;k<min(i+32,streams.size());k++)if(step<streams[k].size()){
                any=true;
                auto& h=*streams[k][step];
                f|=h.facing;p|=h.q.mask;
                if(!h.q.pass)r|=h.facing;
            }
            if(!any)break;
            slots+=32;fresh+=32*popcount(f);patch+=32*popcount(p);inlineRedo+=32*popcount(r);
        }
        cout<<"fused tokens "<<tokens<<" heads "<<heads<<" tokenSlots "<<slots
            <<" fresh "<<fresh<<" patch "<<patch<<" inline "<<inlineRedo<<" sum "<<patch+inlineRedo<<"\n";
    }
};
struct Layout {
    int tiles=0,spills=0,deepest=0,withRepair=0,maxRepair=0;
    long spillHits=0,spillRefs=0,rounds=0,repairRounds=0;
    Pass all,spill;
    // Logical stable local ballot compaction. The serial prefix over 32
    // masks can be implemented by a single subgroup. No cross-tile queue.
    void run(vector<Item>& row,int lo,int hi,const Edit& e){
        int n=0,refs=0;
        for(int i=lo;i<hi;i++){n+=row[i].hits.size();refs+=row[i].p.refs;}
        if(!n)return;
        if(n>Capacity){
            ++spills;spillHits+=n;spillRefs+=refs;
            for(int i=lo;i<hi;i++){
                auto& a=row[i];
                if(!a.p.refs)continue;
                vector<Words> data;
                for(size_t k=0;k<a.hits.size();k++){
                    auto& h=a.hits[k];spill.add(h);
                    Words word=h.q.word;
                    if(!h.q.pass){
                        auto& f=a.p.factors[k];V x=f.base;
                        for(auto b:e.next)x=fp(x+kernel(f,b.l)(b.e));
                        word=packHalf(fp(x*f.alpha),f.alpha);
                    }
                    assert(word==h.goal);data.push_back(word);
                }
                auto b=fold(a.p,data);
                assert(!peak(b.s-a.goal.s)&&!peak(b.env.o-a.goal.env.o)&&b.env.w==a.goal.env.w);
                assert(pack(encode(b.env.o+Series::view(b.s/b.env.w)*b.env.w))==a.rgb);
            }
            return;
        }
        ++tiles;rounds+=(n+Owners-1)/Owners;
        deepest=max(deepest,n);
        array<Words,Capacity> local;
        array<unsigned,32> ballot{};
        array<int,Capacity> queue;
        array<const Factor*,Capacity> input;
        int id=0;
        for(int i=lo;i<hi;i++){
            auto& a=row[i];
            for(size_t k=0;k<a.hits.size();k++,id++){
                auto& h=a.hits[k];all.add(h);
                input[id]=&a.p.factors[k];
                local[id]=h.q.word;
                if(!h.q.pass)ballot[id/32]|=1u<<(id%32);
            }
        }
        all.flush();
        int total=0;
        for(int i=0;i<32;i++)for(unsigned m=ballot[i];m;m&=m-1)
            queue[total++]=32*i+countr_zero(m);
        withRepair+=total>0;maxRepair=max(maxRepair,total);
        repairRounds+=(total+Owners-1)/Owners;
        for(int j=0;j<total;j++){
            int k=queue[j];
            auto& f=*input[k];V x=f.base;
            for(auto lamp:e.next)x=fp(x+kernel(f,lamp.l)(lamp.e));
            local[k]=packHalf(fp(x*f.alpha),f.alpha);
        }
        id=0;
        for(int i=lo;i<hi;i++){
            auto& a=row[i];
            if(a.hits.empty())continue;
            for(auto& h:a.hits){assert(local[id]==h.goal);++id;}
            vector<Words> packed(local.begin()+id-a.hits.size(),local.begin()+id);
            // fold's four-lane s4, o4, w4 are the pose subtotal. Keep the
            // serial order of both four lanes and eight subtotal additions.
            auto b=fold(a.p,packed);
            assert(!peak(b.s-a.goal.s)&&b.env.w==a.goal.env.w&&!peak(b.env.o-a.goal.env.o));
            auto rgb=pack(encode(b.env.o+Series::view(b.s/b.env.w)*b.env.w));
            assert(rgb==a.rgb);
        }
        assert(id==n);
    }
    void consume(vector<Item>& row,const Edit& e,bool packTiles){
        for(int lo=0,hi;lo<int(row.size());lo=hi){
            hi=lo;int n=0;
            while(hi<int(row.size())&&hi-lo<16){
                int next=n+int(row[hi].hits.size());
                if(packTiles&&hi>lo&&next>Capacity)break;
                n=next;++hi;
            }
            run(row,lo,hi,e);
        }
    }
    void print(const char* name){
        all.print(name);
        cout<<" tiles "<<tiles<<" withMiss "<<withRepair<<" maxHits "<<deepest<<" maxMiss "<<maxRepair
            <<" rounds128 "<<rounds<<"/"<<repairRounds<<" spills "<<spills
            <<" spillBytes "<<8*(spillHits+spillRefs)<<"\n";
        if(spills){spill.print(" spill");cout<<"\n";}
    }
};
struct Test {
    Edit e;
    Pass global;
    Layout fixed,packed;
    Fused fused;
    explicit Test(Edit job):e(job){}
    void collect(vector<Item>& row,const Rig& r,bool force=false){
        for(auto& a:row){
            if(!a.p.refs){fused.append(a);continue;}
            a.build(r,e);
            if(force)for(auto& h:a.hits)h.q={{},false,h.q.mask};
            for(auto& h:a.hits)global.add(h);
            fused.append(a);
        }
        fixed.consume(row,e,false);packed.consume(row,e,true);
    }
    void report(long refs){
        cout<<"edit "<<e.name<<" refs "<<refs<<" globalColourBytes "<<8*(global.count+refs)
            <<" queueBytes "<<8*global.miss<<"\n";
        global.print("global");cout<<"\n";fused.print();
        fixed.print("fixed");packed.print("bounded");
        for(auto a:{&fixed,&packed}){
            assert(a->all.count+a->spill.count==global.count);
            assert(a->all.miss+a->spill.miss==global.miss);
        }
    }
};
void block(World& w,int frame,int width,int x0,int y0,int nx,int ny){
    cout<<"f "<<frame<<" width "<<width<<endl;
    vector<Camera> cams;
    for(int j=0;j<8;j++)cams.emplace_back(w,width,frame+j/16.);
    vector<vector<Item>> rows;
    long visits=0,refs=0;
    for(int y=y0+3;y<y0+ny;y+=8){
        auto& row=rows.emplace_back();
        for(int x=x0;x<x0+nx;x++){
            Pixel p;p.collect(cams,x,y,visits);refs+=p.refs;
            row.emplace_back(std::move(p));
        }
    }
    auto r=rig(false);
    auto jobs=edits(r,false);
    for(int j:{0,2}){
        Test t(jobs[j]);
        for(auto& row:rows)t.collect(row,r);
        t.report(refs);
    }
    // Force a deep list, a same-key tie and an opposing order. Keep one
    // complete pixel over the local limit for the escape route.
    if(frame==51){
        auto& mid=rows[ny/16];
        auto src=find_if(mid.begin(),mid.end(),[](const Item& i){return i.p.factors.size()>2;});
        assert(src!=mid.end());
        vector<Item> test;
        for(int n:{2,1024,1025}){
            Pixel p;p.lanes.resize(32);p.factors.resize(n);
            for(int k=0;k<n;k++){
                p.factors[k]=src->p.factors[k%3];
                p.lanes[0].push_back({k,k!=0});p.lanes[1].push_back({n-1-k,true});p.refs+=2;
            }
            test.emplace_back(std::move(p));
        }
        Test t(jobs[0]);t.collect(test,r,true);
        assert(t.packed.maxRepair==1024);
        assert(t.packed.spills==1&&t.packed.spillHits==1025&&t.packed.deepest==1024);
        assert(t.fused.tokens>t.global.count);
        cout<<"stress ";t.report(2*(2+1024+1025));
    }
}
} // namespace many
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="block")return 2;
    World w;
    many::block(w,51,320,0,0,320,180);
    many::block(w,17,1920,768,336,192,144);
}
