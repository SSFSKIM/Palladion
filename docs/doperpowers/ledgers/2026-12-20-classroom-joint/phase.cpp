// Private Screen-only phase discriminator. No world file or chosen
// geometry hit. The reference here is the finite 128-tick census.
#include "../../../../perf/c11/pq_incremental/n1/beam_time.h"
#include <iomanip>

namespace {
using namespace pqbeam;
using RGB=std::array<double,3>;
using Trace=std::array<RGB,128>;
using Frames=std::array<Trace,2>;
constexpr size_t n=1440;
constexpr int64_t length=705600000/60;
static_assert(length==11760000&&length%128==0);
constexpr int black=0,white=1;

void clockCheck(const time::Reader& src){
    // Independently derive times by integer division of the full rate.
    for(int f=0;f<2;++f)for(int j=0;j<128;++j){
        int64_t expected=(int64_t(200+f)*128+j)*705600000/(60*128);
        if(src.tick(f,j)!=expected||src.index(f,expected)!=j)
            throw std::runtime_error("not absolute 60 Hz Flicks");
    }
    std::cout<<"phaseGrid tick0="<<src.tick(0,0)<<" tick255="<<src.tick(1,127)
             <<" count=256 stride="<<length/128<<'\n';
}

double half(uint16_t bits){return double(std::bit_cast<_Float16>(bits));}
RGB linear(const Record& d,int backing){
    double a=half(d.raw[3]);
    demand(a>=0&&a<=1);
    RGB v{};
    for(int c=0;c<3;++c){
        double u=a==0?double(backing):half(d.raw[c])+(1-a)*backing;
        demand(std::isfinite(u)&&u>=0&&u<=1.001);
        v[c]=u<=.04045?u/12.92:std::pow((u+.055)/1.055,2.4);
    }
    return v;
}
RGB display(const Trace& trace,int phase,int stride){
    RGB rgb{};
    for(int j=phase;j<128;j+=stride)
        for(int c=0;c<3;++c)rgb[c]+=trace[j][c];
    for(auto& x:rgb){
        x=std::clamp(x*(stride/128.),0.,1.);
        x=255*(x<=.0031308?12.92*x:1.055*std::pow(x,1/2.4)-.055);
    }
    return rgb;
}
struct Score {
    double sse=0,peak=0;
    size_t sites=0,flip=0,over=0;
    void add(const RGB& got,const RGB& ref,const RGB& before={},const RGB& old={}){
        double bytes=0;
        auto q=[](double x){return std::floor(x+.5);};
        for(int c=0;c<3;++c){
            double d=(got[c]-before[c])-(ref[c]-old[c]);
            sse+=d*d;peak=std::max(peak,std::abs(d));
            bytes=std::max(bytes,std::abs((q(got[c])-q(before[c]))-(q(ref[c])-q(old[c]))));
        }
        ++sites;
        flip+=bytes>0;over+=bytes>1;
    }
    void print()const{
        demand(sites);
        std::cout<<" n="<<sites<<" rms="<<std::sqrt(sse/(3*sites))
                 <<" peak="<<peak<<" changed="<<flip<<" over1="<<over;
    }
};
struct Trial {
    Score endpoints,jumps;
    void add(const Frames& source,const std::array<RGB,2>& refs,int phase,int stride){
        auto a=display(source[0],phase,stride),b=display(source[1],phase,stride);
        endpoints.add(a,refs[0]);endpoints.add(b,refs[1]);jumps.add(b,refs[1],a,refs[0]);
    }
    void print(int backing,int phase,int stride)const{
        demand(endpoints.sites==2*n&&jumps.sites==n);
        for(bool motion:{false,true}){
            std::cout<<"phaseScore backing="<<backing<<" samples="<<128/stride
                     <<" offset="<<phase<<" kind="<<(motion?"jump":"endpoint");
            (motion?jumps:endpoints).print();
            std::cout<<'\n';
        }
    }
};
void study(const time::Reader& src,int backing){
    std::array<Trial,16> shifts{};
    std::array<Trial,3> fine{};
    size_t missedLeft=0,missedMid=0,missedBoth=0;
    for(size_t i=0;i<n;++i){
        Frames values;
        std::array<RGB,2> reference;
        for(int f=0;f<2;++f){
            auto& frame=values[f];
            for(int j=0;j<128;++j)frame[j]=linear(src.at(i,f,j),backing);
            auto flat=[&](int offset,int stride){
                for(int j=offset+stride;j<128;j+=stride)
                    if(frame[j]!=frame[offset])return false;
                return true;
            };
            bool varied=!flat(0,1);
            bool l=varied&&flat(0,16),m=varied&&flat(8,16);
            missedLeft+=l;missedMid+=m;missedBoth+=l&&m;
            reference[f]=display(frame,0,1);
        }
        for(int j=0;j<16;++j)shifts[j].add(values,reference,j,16);
        for(int j=0;j<3;++j)fine[j].add(values,reference,4>>j,8>>j);
    }
    std::cout<<"phaseFlat backing="<<backing<<" hiddenLeft="<<missedLeft
             <<" hiddenMid="<<missedMid<<" hiddenBoth="<<missedBoth<<'\n';
    for(int j=0;j<16;++j)shifts[j].print(backing,j,16);
    for(int j=0;j<3;++j)fine[j].print(backing,4>>j,8>>j);
}
void controls(){
    Trace sparse{};
    for(int j=0;j<128;++j)if(j%16==8)sparse[j][1]=1;
    demand(display(sparse,0,16)[1]==0&&display(sparse,8,16)[1]>254);
    double level=display(sparse,0,1)[1];
    demand(level>70&&level<71); // 1/16 in linear light, not 255/16
    Score test;test.add({.51,0,0},{.49,0,0},{.49,0,0},{.51,0,0});
    demand(test.over==1&&test.peak<.05);
    std::cout<<"phaseControls missedPulse=1 linear=1 roundedDifference=1\n";
}
}
int main(int argc,char** argv)try{
    pqbeam::demand(argc==2);
    std::cout<<std::setprecision(15);
    controls();
    const pqbeam::time::Reader src(argv[1]);
    clockCheck(src);study(src,black);study(src,white);
    std::cout<<"PASS phase\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL phase: "<<e.what()<<'\n';return 1;
}
