// Private CPU reduction and traffic model; no renderer, GPU or PNG encoder.
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <span>
#include <stdexcept>
#include <vector>
using namespace std;
using U=uint32_t;
using N=uint64_t;
using B=uint8_t;
using Bytes=vector<B>;
using Colour=array<B,3>;
namespace render::frame {
// The wide-limit test represents an all-255 source without allocating
// a half-gigabyte replica. Other inputs point to real byte arrays.
struct Source {
    span<const B> raw;
    B operator[](size_t i)const{return raw.empty()?B(255):raw[i];}
};
struct CpuFrame { U width,height; Source rgba8; };
}
#include "oracle.inc"
struct Size {
    U w,h,cw,ch,x,y;
    Size(U W,U H,U C):w(W),h(H),cw(max(8u,C)){
        assert(w&&h&&cw<=kSheetSide);
        ch=U(max(1.,round(double(cw)*h/w)));
        x=min(cw,w);y=min(ch,h);
    }
    N pixels()const{return N(w)*h;}
    N boxes()const{return N(x)*y;}
    N cell()const{return N(cw)*ch;}
    N bound()const{return ((N(w)+x-1)/x)*((N(h)+y-1)/y);}
    bool safe()const{return bound()<=(2*N(UINT32_MAX)+1)/511;}
    bool admitted(U n,U columns)const{
        if(!n||n>kSheetCells||!columns||columns>n)return false;
        N sw=N(columns)*(cw+4)+4,sh=N((n+columns-1)/columns)*(ch+4)+4;
        return sw<=kSheetSide && sh<=kSheetSide && sw*sh<=kSheetPixels;
    }
    N pitchBytes()const{return ((4*N(w)+255)/256)*256*h;}
};
Bytes pixels(const Size& a,U seed,bool opaque=true){
    Bytes b(4*a.pixels());
    for(U y=0;y<a.h;y++)for(U x=0;x<a.w;x++){
        U t=seed*0x9e3779b9u+y*0x632be5abu+x;
        t=(t^(t>>15))*0x21f0aaadu;t=(t^(t>>15))*0x735a2d97u;t^=t>>15;
        N i=4*(N(y)*a.w+x);
        b[i]=B(t);b[i+1]=B(t>>8);b[i+2]=B(t>>16);b[i+3]=opaque?255:B(t>>24);
    }
    return b;
}
Bytes control(const Size& a,const Bytes& b){
    Bytes z(a.cell()*3);
    downscale({a.w,a.h,{b}},a.cw,a.ch,z,a.cw,0,0);
    return z;
}
// No multiplication by the position: DDA advances distribute the
// remainder exactly. min(src,dst) leaves replication to the CPU.
vector<U> edges(U src,U dst){
    assert(src>=dst && dst);
    vector<U> p{0};
    U r=0;
    for(U i=0;i<dst;i++){
        r+=src%dst;
        p.push_back(p.back()+src/dst+(r>=dst));
        if(r>=dst)r-=dst;
    }
    assert(p.back()==src && !r);return p;
}
struct Sum {
    U v[3]{};
    void add(const B* b){for(int k=0;k<3;k++)v[k]+=b[k];}
    void merge(const Sum& s){for(int k=0;k<3;k++)v[k]+=s.v[k];}
    Colour end(U n)const{
        Colour p{};
        for(int k=0;k<3;k++)p[k]=B((v[k]+n/2)/n);
        return p;
    }
};
// One writer owns four RGB pixels (three complete u32 words).
// Only the very last group can be partial. No row alignment or RMW.
struct Packed {
    vector<U> words;
    template<class F> Packed(N n,F colour){
        words.reserve((n*3+3)/4);
        for(N i=0;i<n;i+=4){
            U p[4]{};
            for(int j=0;j<4 && i+j<n;j++){
                auto a=colour(i+j);
                p[j]=a[0]|(U(a[1])<<8)|(U(a[2])<<16);
            }
            words.push_back(p[0]|(p[1]<<24));
            if(i+1<n)words.push_back((p[1]>>8)|(p[2]<<16));
            if(i+2<n)words.push_back((p[2]>>16)|(p[3]<<8));
        }
        assert(words.size()==(n*3+3)/4);
    }
    B byte(N i)const{return B(words.at(i/4)>>(8*(i%4)));}
    N bytes()const{return 4*words.size();}
};
Bytes expand(const Size& a,const Packed& packed){
    Bytes rgb(3*a.cell());
    for(U y=0;y<a.ch;y++)for(U x=0;x<a.cw;x++){
        U u=x*a.x/a.cw,v=y*a.y/a.ch;
        N first=3*(N(v)*a.x+u),dest=3*(N(y)*a.cw+x);
        for(U c=0;c<3;c++)rgb[dest+c]=packed.byte(first+c);
    }
    return rgb;
}
Packed gather(const Size& a,const Bytes& b){
    if(!a.safe())throw length_error("stock u32 limit");
    auto xs=edges(a.w,a.x),ys=edges(a.h,a.y);
    return Packed(a.boxes(),[&](N i){
        U x=i%a.x,y=i/a.x;
        Sum s;
        for(U v=ys[y];v<ys[y+1];v++)for(U u=xs[x];u<xs[x+1];u++)
            s.add(&b[4*(N(v)*a.w+u)]);
        return s.end((ys[y+1]-ys[y])*(xs[x+1]-xs[x]));
    });
}
// Stream nonoverlapping tiles in reverse order. A local intersection
// contributes an unrounded vector. Count only split boxes as requiring
// external accumulation. The host retains all raw sums for comparison.
struct Work {
    N tiles=0,parts=0,split=0,updates=0,peak=0,read=0,early=0;
};
struct Part {Sum s;U n=0,count=0;array<N,3> pre{};};
struct Cuts {
    Size a;
    U tw,th,nx,ny;
    vector<U> xs,ys;
    vector<Part> scratch;
    vector<bool> seen;
    Work w;
    Cuts(Size v,U width,U height):a(v),tw(width),th(height),nx((a.w+tw-1)/tw),ny((a.h+th-1)/th),
        xs(edges(a.w,a.x)),ys(edges(a.h,a.y)),scratch(a.boxes()),seen(nx*ny){assert(a.safe());}
    void accept(U t,const Bytes& b){
        if(seen.at(t))throw logic_error("duplicate tile");
        seen[t]=true;++w.tiles;
        U l=t%nx*tw,r=min(l+tw,a.w),top=t/nx*th,bot=min(top+th,a.h);
        U first=U(upper_bound(xs.begin(),xs.end(),l)-xs.begin()-1);
        for(U y=U(upper_bound(ys.begin(),ys.end(),top)-ys.begin()-1);ys[y]<bot;y++)
            for(U x=first;xs[x]<r;x++){
                U x0=max(l,xs[x]),x1=min(r,xs[x+1]),y0=max(top,ys[y]),y1=min(bot,ys[y+1]);
                U n=(x1-x0)*(y1-y0);assert(n);
                Sum local;
                for(U v=y0;v<y1;v++)for(U u=x0;u<x1;u++)local.add(&b[4*(N(v)*a.w+u)]);
                auto& p=scratch[N(y)*a.x+x];p.s.merge(local);p.n+=n;++p.count;
                auto rounded=local.end(n);
                for(int k=0;k<3;k++)p.pre[k]+=N(rounded[k])*n;
                w.read+=n;++w.parts;
            }
    }
    Packed finish(){
        if(w.tiles!=seen.size())throw logic_error("incomplete");
        assert(w.read==a.pixels());
        return Packed(a.boxes(),[&](N i){
            auto& p=scratch[i];
            U x=i%a.x,y=i/a.x;
            assert(p.n==(xs[x+1]-xs[x])*(ys[y+1]-ys[y]));
            w.peak=max(w.peak,N(p.count));
            if(p.count>1){++w.split;w.updates+=p.count;}
            auto q=p.s.end(p.n);
            bool wrong=false;
            for(int k=0;k<3;k++)wrong|=q[k]!=(p.pre[k]+p.n/2)/p.n;
            w.early+=wrong;return q;
        });
    }
};
Bytes restore(const Packed& p,N n){
    Bytes rgba(n*4,255);
    for(N j=0;j<n;j++)for(int k=0;k<3;k++)rgba[j*4+k]=p.byte(j*3+k);
    return rgba;
}
Packed fullRGB(const Bytes& b){
    return Packed(b.size()/4,[&](N i){return Colour{b[4*i],b[4*i+1],b[4*i+2]};});
}
void layout(Size a,U tw,U th){
    assert(a.admitted(1,1));
    auto b=pixels(a,42);
    auto truth=control(a,b);
    auto single=gather(a,b);
    assert(expand(a,single)==truth);
    auto full=fullRGB(b);
    assert(restore(full,a.pixels())==b);
    Cuts job(a,tw,th);
    for(U t=job.nx*job.ny;t>0;--t)job.accept(t-1,b);
    auto split=job.finish();
    assert(split.words==single.words);
    auto w=job.w;
    cout<<"frame "<<a.w<<"x"<<a.h<<" cell "<<a.cw<<"x"<<a.ch<<" tile "<<tw<<"x"<<th
        <<" boxMax "<<a.bound()<<" tiles "<<w.tiles<<" intersections "<<w.parts
        <<" split "<<w.split<<" partials "<<w.updates<<" maxParts "<<w.peak<<" earlyWrong "<<w.early<<endl;
    cout<<"textureSpan "<<a.pitchBytes()<<" tightRGBA "<<b.size()<<" fullRGB "<<full.bytes()
        <<" reducedRGB "<<single.bytes()<<" placed "<<truth.size()<<" samples "<<w.read<<endl;
}
void limits(){
    N maxSafe=(2*N(UINT32_MAX)+1)/511;
    assert(255*maxSafe+maxSafe/2<=UINT32_MAX && 255*(maxSafe+1)+(maxSafe+1)/2>UINT32_MAX);
    cout<<"maxN "<<maxSafe<<" second "<<maxSafe+1<<endl;
    // Bound every cell of every aspect admitted through the model's
    // <=16K source. ch>=1 and cw>=8 imply h/ch<=1.5*w/cw.
    assert(2048*3072<maxSafe);
    for(auto a:{Size(16384,3071,8),Size(32768,4104,8),Size(32768,4105,8),Size(32768,4113,8)}){
        assert(a.admitted(1,1) && a.ch==1);
        Bytes virtualWhite;
        auto q=control(a,virtualWhite);
        N n=a.bound();
        U value=U(255*n+n/2)/U(n);
        assert(all_of(q.begin(),q.end(),[&](B b){return b==value;}));
        if(a.safe())assert(value==255);
        else{
            try{(void)gather(a,virtualWhite);assert(false);}catch(const length_error&){}
            assert(!value);
        }
        cout<<"white "<<a.w<<"x"<<a.h<<" n "<<n<<" safe "<<a.safe()
            <<" sumFits "<<(255*n<=UINT32_MAX)<<" reference "<<int(q[0])<<" widened 255"<<endl;
    }
    assert(!Size(16,4096,480).admitted(12,4));
    assert(!Size(1920,1080,480).admitted(1025,4));
    assert(!Size(8000,8000,8000).admitted(2,2));
}
void failures(){
    for(U i=0;i<256;i++)assert(floor(float(i)/255.f*255.f+.5f)==i);
    Size a(16,2,8);Bytes b(128,0);
    b[4*16]=1;
    b[4*2]=1;b[4*3]=1;
    Cuts interrupted(a,8,1);
    interrupted.accept(0,b);
    try{(void)interrupted.finish();assert(false);}catch(const logic_error&){}
    try{interrupted.accept(0,b);assert(false);}catch(const logic_error&){}
    // Discard attempted work. A different generation supplies the retry.
    b[4*5+1]=255;
    Cuts retry(a,8,1);
    for(U i:{1,3,0,2})retry.accept(i,b);
    auto t=control(a,b);
    assert(!t[0] && t[3]==1 && expand(a,retry.finish())==t && retry.w.early);
    auto notOpaque=pixels(a,74,false),opaque=notOpaque;
    for(size_t i=3;i<opaque.size();i+=4)opaque[i]=255;
    assert(control(a,notOpaque)==control(a,opaque));
    assert(restore(fullRGB(notOpaque),a.pixels())!=notOpaque);
    cout<<"rounding oneOfFour "<<int(t[0])<<" twoOfFour "<<int(t[3])
        <<" earlyWrong "<<retry.w.early<<" lostPixels "<<interrupted.w.read
        <<" retryPixels "<<retry.w.read<<" nonopaqueFullMismatch 1"<<endl;
}
enum Route {Cells,Writer,Hit,OtherCpu,OtherGpu,Declined,Variable,Late,Mixture};
const char* routeName[]={"only","writer","hit","otherCPU","otherGPU","declined","alphaUnknown","lateDecline","mixture"};
void sheet(Size a,U frames,U n,U cols,Route policy){
    assert(a.admitted(n,cols));
    U sw=cols*(a.cw+4)+4,sh=((n+cols-1)/cols)*(a.ch+4)+4;
    Bytes truth(N(sw)*sh*3,48),image=truth,cell,b;
    auto ids=spread(frames,n);
    int64_t prior=-1;
    N baseline=0,stockCopies=0,candidate=0,cellOnly=0,restored=0,stores=0,hits=0,reuse=0;
    N fullOnGPU=0,gpuReads=0,cpuTaps=0,late=0,full=0;
    for(U j=0;j<n;j++){
        U x0=4+(j%cols)*(a.cw+4),y0=4+(j/cols)*(a.ch+4);
        auto key=ids[j]; // distinct synthetic frame keys; spread can repeat
        if(prior==key){++reuse;}
        else{
            prior=key;
            auto route=policy==Mixture?Route(j%7):policy;
            b=pixels(a,U(key+1),route!=Variable);
            if(route==Hit){
                ++hits;cell=control(a,b);cpuTaps+=a.cell()>a.pixels()?a.cell():a.pixels();
            }else{
                baseline+=b.size();stockCopies+=a.pitchBytes();
                if(route==Writer || route==OtherCpu || route==Variable || route==Late){
                    // One source, one transport. No simultaneous reduced transfer.
                    ++full;
                    if(route==Writer)stores+=b.size();
                    if(route==Late)late+=((a.pixels()*3+3)/4-(a.boxes()*3+3)/4)*4;
                    if(route==Variable){
                        candidate+=b.size();cell=control(a,b);
                    }else{
                        auto packet=fullRGB(b);
                        gpuReads+=a.pixels();
                        auto rgba=restore(packet,a.pixels());
                        assert(rgba==b);candidate+=packet.bytes();restored+=rgba.size();
                        cell=control(a,rgba);
                    }
                    cpuTaps+=max(a.cell(),a.pixels());
                }else{
                    auto packet=gather(a,b);
                    gpuReads+=a.pixels();cellOnly+=packet.bytes();candidate+=packet.bytes();
                    cell=expand(a,packet);
                    if(route==OtherGpu)fullOnGPU+=b.size();
                }
            }
        }
        downscale({a.w,a.h,{b}},a.cw,a.ch,truth,sw,x0,y0);
        for(U y=0;y<a.ch;y++)copy_n(cell.data()+3*N(y)*a.cw,3*a.cw,image.data()+3*(N(y0+y)*sw+x0));
    }
    assert(image==truth);
    cout<<"sheet "<<routeName[policy]<<" src "<<a.w<<"x"<<a.h<<" out "<<sw<<"x"<<sh
        <<" bytes "<<image.size()<<" positions "<<n<<" full "<<full<<" hit "<<hits<<" hold "<<reuse<<endl;
    cout<<"baseRGBA "<<baseline<<" basePitch "<<stockCopies<<" transport "<<candidate<<" reduced "<<cellOnly
        <<" restoreRGBA "<<restored<<" writerInput "<<stores<<" gpuOnlyConsumerRGBA "<<fullOnGPU
        <<" gpuLoads "<<gpuReads<<" cpuBoxTaps "<<cpuTaps<<" lateDeclineExtra "<<late<<endl;
}
#ifndef SHEET_OWNER
int main(){
    failures();limits();
    for(U w=1;w<=37;w++)for(U h=1;h<=19;h++)for(U cw=8;cw<=41;cw++){
        Size a(w,h,cw);auto frame=pixels(a,w*31+h);
        assert(expand(a,gather(a,frame))==control(a,frame));
    }
    cout<<"smallCases "<<37*19*34<<endl;
    layout({1920,1080,480},64,4);
    layout({1920,1080,480},127,17);
    layout({3840,2160,480},64,4);
    layout({1919,1079,479},64,4);
    layout({311,701,93},13,7);
    layout({160,90,480},64,4);
    layout({17,7,23},4,3);
    layout({32,17,16},7,5);
    layout({17,1,8},5,1);
    layout({1,1,8},1,1);
    layout({512,65,8},64,4);
    for(auto policy:{Cells,Writer,Hit,OtherCpu,OtherGpu,Declined,Variable,Late,Mixture})
        sheet({1920,1080,480},181,12,4,policy);
    sheet({1920,1080,480},5,12,4,Cells);
    sheet({1919,1079,479},71,11,4,Mixture);
    sheet({160,90,480},1,12,4,Cells);
    cout<<"OK"<<endl;
}
#endif
