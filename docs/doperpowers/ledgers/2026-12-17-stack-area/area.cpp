#define STACK_AREA
#include "../2026-12-17-stack-classes/cube.cpp"
#include "arrange.h"
namespace measure {
struct Palette {
    Dict codes;
    array<RGBA,10> color{};
    vector<Lane> result;
    I folds=0;
    Palette(const Shot& s,Sun sun){
        for(int j=1;j<=9;j++)color[j]=shade((j-1)/3,(j-1)%3,s.back,sun);
    }
    U lookup(Key key){
        U n=codes.insert(key);
        if(n==result.size()){
            State a;
            for(auto k=key;k;k>>=4){a.add(color[k&15]);++folds;}
            result.push_back(a.end());
        }
        return n;
    }
};
using Moments=array<double,7>;
void addSample(Moments& m,const Lane& a,double weight){
    for(int i=0;i<7;i++)m[i]+=weight*unpack(a[i]);
}
U encode(const Moments& a){
    static const View agx;
    V b{a[0],a[1],a[2]};
    if(a[6]>0)b=b+agx(V{a[3],a[4],a[5]}/a[6])*a[6];
    U out=0;
    for(int i=0;i<3;i++){
        double x=clamp(at(b,i),0.,1.);
        out|=U(lround(255*(x<=.0031308?12.92*x:1.055*pow(x,1/2.4)-.055)))<<(8*i);
    }
    return out;
}
struct Error {
    I pixels=0,edges=0,changed=0,n=0;
    double square=0,edgeSq=0,peak=0,jump=0,deltaSq=0;
    vector<array<int,3>> previous;
    void record(int pos,U a,U b,bool edge,bool first){
        bool diff=false;
        for(int i=0;i<3;i++){
            int e=int(a&255)-int(b&255);
            a>>=8;b>>=8;
            peak=max(peak,abs(double(e)));square+=e*e;
            if(edge)edgeSq+=e*e;
            diff|=abs(e)>1;
            if(!first){
                double dx=e-previous[pos][i];
                deltaSq+=dx*dx;jump=max(jump,abs(dx));++n;
            }
            previous[pos][i]=e;
        }
        ++pixels;edges+=edge;changed+=diff;
    }
    void show(int label)const{
        cout<<"samples "<<label<<" pixels "<<pixels<<" multi "<<edges<<" over1 "<<changed
            <<" rms "<<sqrt(square/(3*pixels))<<" multiRms "<<sqrt(edgeSq/(3*edges))<<" peak "<<peak
            <<" adjRms "<<sqrt(deltaSq/max(I(1),n))<<" jump "<<jump<<endl;
    }
};
struct Pixel{U begin,end;};
struct BookOfAreas {
    vector<Pixel> ranges;
    vector<U> ids;
    vector<double> weights;
    vector<H> picks;
    I large=0;
    void save(const Words& a,int front,Palette& p){
        assert(!a.empty());
        picks.push_back(front);
        U begin=ids.size();
        for(auto item:a){
            ids.push_back(p.lookup(item.key));weights.push_back(item.area);
        }
        large+=a.size()>1;
        ranges.push_back({begin,U(ids.size())});
    }
    U paint(int pixel,const Palette& p)const{
        Moments m{};
        auto [i,end]=ranges.at(pixel);
        for(;i<end;i++)addSample(m,p.result.at(ids[i]),weights[i]);
        return encode(m);
    }
};
double membership(const Words& a,Key key){
    for(auto& v:a)if(v.key==key)return v.area;
    return 0;
}
void series(int width,int first,int length){
    Work cost{};
    Error a4,a16;
    I peakPayload=0,peakCompact=0,programs=0,folds=0,changed=0,empty=0,loss=0,covered=0,hot=0;
    I pointBytes=0,pointTerms=0,probeCount=0,selection=0;
    double disagreement=0,missingMass=0;
    for(int f=first;f<first+length;f++){
        Shot v(width,f);Sun sun(f,false);
        auto scene=boxes(v);
        auto rows=rowBoxes(v,scene);
        vector<vector<Edge>> edges;
        for(auto b:scene)edges.push_back(project(v,b));
        a4.previous.resize(width*v.height);a16.previous.resize(width*v.height);
        BookOfAreas book;
        Book points;
        Palette palette(v,sun),control(v,sun);
        for(int y=0;y<v.height;y++){
            vector<Bin> bins(width);
            for(int i:rows[y]){
                auto& b=scene[i];
                double cx=v.width*.5+v.scale*dot(b.c,v.right),pad=halfBox*norm1(v.right)*v.scale+1;
                for(int x=max(0,int(floor(cx-pad)));x<min(v.width,int(ceil(cx+pad)));x++){
                    bins[x].candidates.push_back(i);++cost.bin;
                }
                for(auto e:edges[i]){
                    ++cost.lines;
                    double lo=min(e.a.y,e.b.y),hi=max(e.a.y,e.b.y);
                    if(lo>=y+1||hi<=y)continue;
                    double l=min(e.a.x,e.b.x),r=max(e.a.x,e.b.x);
                    if(hi>lo){
                        auto xAt=[&](double py){return e.a.x+(e.b.x-e.a.x)*(py-e.a.y)/(e.b.y-e.a.y);};
                        double u=xAt(max(lo,double(y))),w=xAt(min(hi,y+1.));
                        l=min(u,w);r=max(u,w);
                    }
                    for(int x=max(0,int(floor(l)));x<min(width,int(floor(r)+1));x++){
                        Edge t;
                        if(trim(e,x,y,t))bins[x].edges.push_back(t);
                    }
                }
            }
            for(int x=0;x<width;x++){
                auto& bin=bins[x];
                auto sample=[&](double px,double py,int* draw,bool charge){
                    V o=v.offset(x+px,y+py);
                    int n=0;
                    Key k=0;
                    for(int j:bin.candidates){
                        if(charge)++cost.probes;
                        Hit h;
                        if(!ray(scene[j],o,v.back,h))continue;
                        assert(n<16);
                        if(!n && draw)*draw=scene[j].id;
                        k|=Key(1+scene[j].material*3+h.axis)<<(4*n++);
                    }
                    return k;
                };
                auto area=integrate(bin.edges,[&](double i,double j){return sample(i,j,nullptr,true);},&cost);
                if(!bin.edges.empty()){
                    auto alt=integrate(bin.edges,[&](double i,double j){return sample(i,j,nullptr,false);},nullptr,true);
                    for(auto& p:area)disagreement=max(disagreement,abs(p.area-membership(alt,p.key)));
                    for(auto& p:alt)disagreement=max(disagreement,abs(p.area-membership(area,p.key)));
                }
                int draw=0;
                array<Key,4> samples{};
                Moments m4{},m16{};
                for(int i=0;i<4;i++){
                    auto key=sample(kSamplePos4[i].x,kSamplePos4[i].y,i?nullptr:&draw,false);
                    samples[i]=key;
                    if(bin.edges.empty())assert(area.size()==1 && area[0].key==key);
                    auto ix=control.lookup(key);addSample(m4,control.result[ix],.25);
                }
                if(bin.edges.empty())m16=m4;
                else for(int j=0;j<4;j++)for(int i=0;i<4;i++){
                    auto ix=control.lookup(sample((i+.5)/4,(j+.5)/4,nullptr,false));
                    addSample(m16,control.result[ix],1./16);
                }
                bool edge=area.size()>1;
                points.emit(x+1,samples,draw);
                double missed=0;
                for(auto item:area)
                    if(find(samples.begin(),samples.end(),item.key)==samples.end())missed+=item.area;
                missingMass+=missed;cost.miss+=missed>1e-8;
                empty+=area.size()==1 && !area[0].key;
                covered+=!bin.edges.empty();
                loss+=area.size()>1 && all_of(samples.begin()+1,samples.end(),[&](Key i){return i==samples[0];});
                book.save(area,draw,palette);
                int pos=y*width+x;
                U truth=book.paint(pos,palette);
                a4.record(pos,encode(m4),truth,edge,f==first);
                a16.record(pos,encode(m16),truth,edge,f==first);
                cost.terms+=area.size();
            }
            points.ends.push_back(points.runs.size());
        }
        points.finish();
        pointBytes=max(pointBytes,points.bytes());
        pointTerms+=points.folds;
        probeCount+=palette.codes.probes;
        selection+=points.runs.size();
        if(f==75){
            Palette revision(v,Sun(f,true));
            for(auto k:palette.codes.keys)revision.lookup(k);
            assert(revision.codes.keys==palette.codes.keys);
            for(U i=0;i<book.ranges.size();i++)
                changed+=book.paint(i,palette)!=book.paint(i,revision);
        }
        I pf=book.ranges.size(),terms=book.ids.size(),keys=palette.result.size();
        programs+=keys;folds+=palette.folds;
        hot=max(hot,keys*14);
        peakPayload=max(peakPayload,pf*10+terms*12+keys*8);
        // Advisory size: 32-bit directory, singleton direct indices,
        // one count per multi pixel, packed u16 IDs, no changed weights.
        peakCompact=max(peakCompact,pf*6+book.large*4+(terms-(pf-book.large))*10+keys*8);
    }
    cout<<"width "<<width<<" frame "<<first<<" count "<<length<<" blank "<<empty<<" edgeBins "<<covered
        <<" unobserved "<<cost.miss<<" lostMass "<<missingMass<<" uniform4MixedArea "<<loss<<endl;
    cout<<"bins "<<cost.bin<<" rowEdges "<<cost.lines<<" pairs "<<cost.pairs<<" pieces "<<cost.pieces
        <<" candidateTests "<<cost.probes<<" terms "<<cost.terms<<" stacks "<<programs<<" folds "<<folds
        <<" maxEdges "<<cost.largest<<" maxPieces "<<cost.maxPieces<<" axisDelta "<<disagreement<<endl;
    cout<<"peakPayloadB "<<peakPayload<<" compactB "<<peakCompact<<" hotB "<<hot<<" revisedChanged "<<changed<<endl;
    cout<<"classProbes "<<probeCount<<" pointBytes "<<pointBytes<<" pointFolds "<<pointTerms
        <<" pointSpans "<<selection<<endl;
    a4.show(4);a16.show(16);
    assert(disagreement<1e-7);
}
}
#ifndef STACK_JUMPS
int main(){
    measure::series(320,75,1);
    measure::series(320,120,31);
    measure::series(1920,0,1);
    cout<<"OK"<<endl;
}
#endif
