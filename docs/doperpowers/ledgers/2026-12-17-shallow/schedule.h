// No depth certificate or full-mask classifier. Costs of permuting
// already independent pixel jobs, never of reordering a primitive.
#pragma once
struct Ticket {
    U x=0,len=0,pairs=0,layers=0;
    array<uint8_t,8> issue{};
};
Ticket ticket(const Pixel& p,U ordinal){
    Ticket t{ordinal};
    if(p.list.empty()||p.list.size()>8)return t;
    t.len=p.list.size();
    for(int s=0;s<4;s++){
        uint8_t depth=0;
        for(U j=0;j<t.len;j++)if(p.list[j].mask&(1u<<s)){
            t.issue[j]=max(t.issue[j],depth);
            ++depth;
        }
        t.layers=max(t.layers,U(depth));
        t.pairs=max(t.pairs,U(depth*(depth-1)/2));
    }
    return t;
}
struct Schedule {
    I loops=0,pairs=0,byStep=0,fold=0,links=0,pixels=0,groups=0,head=0,store=0;
    I jobs=0,staging=0;
    void group(const Ticket* begin,U size){
        if(!size)return;
        groups++;
        U n=0,c=0,d=0;
        array<uint8_t,8> m{};
        for(U j=0;j<size;j++){
            const auto& t=begin[j];
            n=max(n,t.len);c=max(c,t.pairs);d=max(d,t.layers);
            links+=t.len;
            ++jobs;
            if(t.len)++pixels;
            for(U i=0;i<t.len;i++)m[i]=max(m[i],t.issue[i]);
            bool first=true,wide=true;
            for(U p=0;p<j;p++){
                first&=(begin[p].x>>4)!=(t.x>>4);
                wide&=(begin[p].x>>2)!=(t.x>>2);
            }
            head+=first;
            store+=wide;
        }
        loops+=32*n; pairs+=32*c; fold+=32*d;
        byStep+=32*accumulate(m.begin(),m.end(),0u);
    }
    void show(const char* name) const{
        cout<<name<<" jobs "<<jobs<<" groups "<<groups<<" loops "<<loops<<" peakPairs "<<pairs
            <<" stepPairs "<<byStep<<" layerSlots "<<fold<<" sectors4B "<<head<<" sectors16B "<<store
            <<" localTiles "<<staging<<endl;
    }
};
struct Stream {
    Schedule work;
    Ticket carry[8];
    U size=0;
    void push(const Ticket& t){
        carry[size++]=t;
        if(size==8)flush();
    }
    void flush(){work.group(carry,size);size=0;}
};
struct Routes {
    Stream row,square,local32,local64,dense;
    // Global stable compaction and global stable 8-way length buckets.
    Stream queues[8];
    Schedule binned;
    template<int W,int H,bool sortByCount>
    static void tile(Stream& path,const vector<Ticket>& t,int width,int height){
        for(int y=0;y<height;y+=H)for(int x=0;x<width;x+=W){
            const int bottom=min(y+H,height);
            if constexpr(sortByCount){
                ++path.work.staging;
                // One local histogram + scatter, retaining input order on ties.
                // Place jobs with no shallow walk last, including deferred pixels.
                Ticket ordered[W*H];
                U offset[10]={};
                for(int j=y;j<bottom;j++)for(int i=x;i<x+W;i++)
                    ++offset[9-t[j*width+i].len];
                for(int i=1;i<10;i++)offset[i]+=offset[i-1];
                for(int j=y;j<bottom;j++)for(int i=x;i<x+W;i++){
                    auto a=t[j*width+i];
                    ordered[offset[8-a.len]++]=a;
                }
                array<bool,W*H> taken{};
                for(int i=0;i<W*(bottom-y);i++){
                    U index=ordered[i].x-t[y*width+x].x;
                    assert(index%width<W && index/width<U(bottom-y));
                    int k=index%width+W*(index/width);
                    assert(!taken[k] && (!i||ordered[i].len<=ordered[i-1].len));
                    taken[k]=true;
                    path.push(ordered[i]);
                }
            }else{
                for(int j=y;j<bottom;j++)for(int i=x;i<x+W;i++)path.push(t[j*width+i]);
            }
            path.flush();
        }
    }
    void stripe(const vector<Pixel>& input,U width,U rowStart){
        U h=input.size()/width;
        assert(input.size()==width*h && width%16==0);
        vector<Ticket> t;
        t.reserve(input.size());
        for(U i=0;i<input.size();i++){
            auto a=ticket(input[i],rowStart*width+i);
            t.push_back(a);
            row.push(a);
            if(a.len){dense.push(a);queues[a.len-1].push(a);}
        }
        tile<4,2,false>(square,t,width,h);
        tile<8,4,true>(local32,t,width,h);
        tile<16,4,true>(local64,t,width,h);
    }
    void pose(){
        row.flush();dense.flush();
        for(auto& q:queues)q.flush();
    }
    void show(const Counts& w){
        for(auto& q:queues){
            const auto& a=q.work;
            binned.jobs+=a.jobs;binned.pixels+=a.pixels;binned.groups+=a.groups;binned.links+=a.links;
            binned.loops+=a.loops;binned.pairs+=a.pairs;binned.byStep+=a.byStep;binned.fold+=a.fold;
            binned.head+=a.head;binned.store+=a.store;
        }
        assert(row.work.loops==w.waveBase && row.work.pairs==w.wavePairBase);
        for(auto p:{&row.work,&square.work,&local32.work,&local64.work,&dense.work,&binned}){
            assert(p->links==w.links && p->pixels==w.shallow);
            if(p!=&dense.work && p!=&binned)assert(p->jobs==w.shallow+w.empty+w.tail);
        }
        row.work.show("row");square.work.show("quad");local32.work.show("tile32");
        local64.work.show("tile64");dense.work.show("compact");binned.show("bucket");
    }
};
