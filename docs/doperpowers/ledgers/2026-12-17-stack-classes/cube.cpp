#include "classes.h"
#include <memory>

// Both routes depend on these coordinates; agreement between them
// cannot catch a transcription error in the shared sample grid.
struct float2 { double x,y; };
#include "msaa.inc"
struct Stats {
    I renders=0,holds=0,captures=0,events=0,comparisons=0,programHits=0,probes=0,spanCount=0;
    I wrongPick=0,faces=0;
    I tests=0,hits=0,cells=0,active=0,covered=0,fronts=0,edits=0;
    I localFolds=0,warmFolds=0,warmViews=0,replay=0,maxLen=0,live=0,maxEvents=0,lanePeak=0,pixelPeak=0;
    void show(int beat)const{
        cout<<"beat "<<beat<<" renders "<<renders<<" holds "<<holds<<" builds "<<captures
            <<" cells "<<cells<<" active "<<active<<" covered "<<covered<<" picks "<<fronts
            <<" classPickErrors "<<wrongPick<<" sideTests "<<faces<<endl;
        cout<<"scan events "<<events<<" compare "<<comparisons<<" orderedEntries "<<programHits<<" probes "<<probes
            <<" spansBuilt "<<spanCount<<" peakRowEvents "<<maxEvents<<" peakB "<<live<<" maxStack "<<maxLen<<endl;
        cout<<"rayBox "<<tests<<" hits "<<hits<<" localFolds "<<localFolds
            <<" warmFolds "<<warmFolds<<" tone "<<warmViews<<" spansRead "<<replay
            <<" peakLaneKeys "<<lanePeak<<" peakPixelKeys "<<pixelPeak<<" revisedChanged "<<edits<<endl;
    }
};
struct Event {
    int x,kind,s,rank;
    auto operator<=>(const Event&)const=default;
};
// Emit the integer sample interval for each camera-facing cube side.
// Parameterize its plane by the screen abscissa at this row.
void interval(vector<Event>& events,const Shot& view,const Cube& b,int y,int s,int axis){
    V o=view.offset(kSamplePos4[s].x,y+kSamplePos4[s].y),delta=view.right/view.scale;
    double denom=at(view.back,axis);
    double t=(at(b.c,axis)+copysign(halfBox,denom)-at(o,axis))/denom;
    V v=o+view.back*t-b.c,d=delta-view.back*(at(delta,axis)/denom);
    double lo=0,hi=view.width-1;
    for(int j=0;j<3;j++)if(j!=axis){
        double u=at(v,j),w=at(d,j);
        if(abs(w)<1e-14){if(abs(u)>halfBox)return;continue;}
        double l=(-halfBox-u)/w,h=(halfBox-u)/w;
        lo=max(lo,min(l,h));hi=min(hi,max(l,h));
    }
    if(ceil(lo)>floor(hi))return;
    events.push_back({int(ceil(lo)),1+3*b.material+axis,s,b.rank});
    events.push_back({int(floor(hi))+1,0,s,b.rank});
}
double norm1(V a){return abs(a.x)+abs(a.y)+abs(a.z);}
vector<vector<int>> rowBoxes(const Shot& view,const vector<Cube>& scene){
    vector<vector<int>> out(view.height);
    double pad=norm1(view.up)*halfBox*view.scale+1;
    for(auto& b:scene){
        double y=view.height*.5-dot(b.c,view.up)*view.scale;
        for(int j=max(0,int(floor(y-pad)));j<min(view.height,int(ceil(y+pad)));j++)out[j].push_back(b.rank);
    }
    return out;
}
void compile(Book& book,const Shot& v,const vector<Cube>& scene,Stats& w){
    ++w.captures;
    auto rows=rowBoxes(v,scene);
    for(int y=0;y<v.height;y++){
        vector<Event> events;
        w.faces+=12*rows[y].size();
        for(auto j:rows[y])for(int s=0;s<4;s++)for(int axis=0;axis<3;axis++)interval(events,v,scene[j],y,s,axis);
        w.events+=events.size();w.maxEvents=max(w.maxEvents,I(events.size()));
        sort(events.begin(),events.end(),[&](Event a,Event b){++w.comparisons;return a<b;});
        unsigned char id[4][216]{};
        Key occupancy[4][4]{};
        size_t j=0;
        for(int x=0;x<v.width;){
            while(j<events.size() && events[j].x==x){
                auto e=events[j++];
                auto& z=id[e.s][e.rank];
                assert(bool(z)!=bool(e.kind));
                z=e.kind;
                occupancy[e.s][e.rank/64]^=1ull<<(e.rank%64);
            }
            int end=j<events.size()?events[j].x:v.width;
            assert(x<end && end<=v.width);
            array<Key,4> keys{};int draw=0;
            for(int s=0;s<4;s++){
                int pos=0;
                for(int i=0;i<4;i++)for(Key mask=occupancy[s][i];mask;mask&=mask-1){
                    int rank=i*64+countr_zero(mask);
                    if(!s && !pos)draw=scene[rank].id;
                    if(pos>=16)throw length_error("stack length");
                    assert(id[s][rank]);
                    keys[s]|=Key(id[s][rank])<<(4*pos++);
                    ++w.programHits;
                }
                w.maxLen=max(w.maxLen,I(pos));
            }
            book.emit(end,keys,draw);x=end;
        }
        book.ends.push_back(book.runs.size());
    }
    book.finish();
    w.probes+=book.pixel.probes+book.lane.probes;
    w.spanCount+=book.runs.size();
}
// Independent point oracle. Test all boxes within a conservative
// bounding rectangle, then sort by ray depth, not by lattice rank.
struct Hit {
    double depth;
    int rank,axis;
    bool operator<(const Hit& b)const{return depth>b.depth;}
};
bool ray(const Cube& b,V o,V dir,Hit& result){
    double lo=-1e30,hi=1e30;
    int axis=-1;
    for(int j=0;j<3;j++){
        double z=at(b.c,j)-at(o,j),d=at(dir,j);
        if(!d){if(abs(z)>halfBox)return false;continue;}
        double l=(z-halfBox)/d,r=(z+halfBox)/d;
        lo=max(lo,min(l,r));
        if(max(l,r)<hi){hi=max(l,r);axis=j;}
    }
    if(hi<lo)return false;
    result={hi,b.rank,axis};
    return true;
}
struct Chain{Hit item[16];int count=0;};
int entity(int draw,bool inserted){return draw?draw+inserted:0;}
void verify(const Book& book,const Shot& v,const vector<Cube>& scene,int f,Stats& w,bool revised=false){
    Sun sun(f,revised);
    Painted cached(book,v,sun);
    vector<int> classPick(book.pixel.keys.size(),-1);
    unique_ptr<Painted> original;
    if(revised)original=make_unique<Painted>(book,v,Sun(f,false));
    RGBA face[216][3];
    for(auto& b:scene)for(int axis=0;axis<3;axis++)face[b.rank][axis]=shade(b.material,axis,v.back,sun);
    auto rows=rowBoxes(v,scene);
    ++w.renders;w.cells+=v.width*v.height;
    w.warmFolds+=book.folds;w.warmViews+=book.pixel.keys.size();w.replay+=book.runs.size();
    w.live=max(w.live,book.bytes());w.lanePeak=max(w.lanePeak,I(book.lane.keys.size()));
    w.pixelPeak=max(w.pixelPeak,I(book.pixel.keys.size()));
    for(int y=0;y<v.height;y++){
        vector<array<Chain,4>> row(v.width);
        for(auto j:rows[y]){
            auto& b=scene[j];
            double cx=v.width*.5+v.scale*dot(b.c,v.right),pad=halfBox*norm1(v.right)*v.scale+1;
            for(int x=max(0,int(floor(cx-pad)));x<min(v.width,int(ceil(cx+pad)));x++)for(int s=0;s<4;s++){
                Hit hit;++w.tests;
                if(!ray(b,v.offset(x+kSamplePos4[s].x,y+kSamplePos4[s].y),v.back,hit))continue;
                auto& lane=row[x][s];
                assert(lane.count<16);lane.item[lane.count++]=hit;++w.hits;
            }
        }
        U index=book.ends[y];
        for(int x=0;x<v.width;x++){
            while(book.runs.at(index).x<=x)++index;
            assert(index<book.ends[y+1]);
            auto run=book.runs[index];
            Key pixel=book.pixel.keys[run.laneSet];
            Key keys[4]{};
            Quad out{};bool active=false;
            for(int s=0;s<4;s++){
                auto& a=row[x][s];
                sort(a.item,a.item+a.count);
                if(a.count){active=true;++w.covered;}
                if(!s){
                    int first=a.count?scene[a.item[0].rank].id:0;
                    assert(entity(first,false)==run.draw && entity(first,true)==entity(run.draw,true));
                    int& prior=classPick[run.laneSet];
                    if(prior<0)prior=first;
                    w.wrongPick+=prior!=first;
                    if(first)++w.fronts;
                }
                State accum;
                for(int i=0;i<a.count;i++){
                    auto hit=a.item[i];
                    int c=scene[hit.rank].material*3+hit.axis+1;
                    keys[s]|=Key(c)<<(4*i);
                    accum.add(face[hit.rank][hit.axis]);
                }
                if(find(keys,keys+s,keys[s])==keys+s)w.localFolds+=a.count;
                assert(keys[s]==book.lane.keys[pixel&65535]);pixel>>=16;
                out[s]=accum.end();
            }
            w.active+=active;
            assert(out==cached.samples[run.laneSet]);
            assert(display(out)==cached.codes[run.laneSet]);
            if(revised)w.edits+=original->codes[run.laneSet]!=cached.codes[run.laneSet];
        }
    }
}
// Same cubes with a pinhole camera. Replacing a true view vector
// by the orthographic back direction must not pass on matching draw ID.
void perspective(){
    Shot v(320,75);
    auto scene=boxes(v);Sun sun(75,true);
    I hits=0,changed=0;
    V origin=v.back*24;
    for(int y=0;y<v.height;y+=3)for(int x=0;x<v.width;x+=3){
        V eye=unit(origin-v.offset(x+.5,y+.5));
        for(auto& b:scene){
            Hit h;
            if(!ray(b,origin,eye,h))continue;
            ++hits;
            auto truth=shade(b.material,h.axis,eye,sun);
            changed+=truth!=shade(b.material,h.axis,v.back,sun);
        }
    }
    assert(changed);
    cout<<"perspective hits "<<hits<<" alteredHalf4 "<<changed<<endl;
}
#ifndef STACK_AREA
int main(){
    Dict tiny(1);
    assert(!tiny.insert(0) && !tiny.insert(0));
    try{tiny.insert(7);assert(false);}catch(const length_error&){}
    perspective();
    Stats beats[6]{},revision,full;
    unique_ptr<Book> book;
    for(int f=0;f<180;f++){
        auto& w=beats[f/30];
        if((f>0 && f<=30)||f>150){++w.holds;continue;}
        Shot shot(320,f);auto scene=boxes(shot);
        if(!book||f>90){
            book=make_unique<Book>();compile(*book,shot,scene,w);
        }
        verify(*book,shot,scene,f,w);
        if(f==75)verify(*book,shot,scene,75,revision,true);
    }
    for(int i=0;i<6;i++)beats[i].show(i);
    assert(revision.edits && revision.wrongPick);revision.show(75);
    Shot opening(1920,0);auto scene=boxes(opening);
    book=make_unique<Book>();compile(*book,opening,scene,full);verify(*book,opening,scene,0,full);
    full.show(1080);
    cout<<"OK"<<endl;
}
#endif
