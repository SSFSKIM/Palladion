#pragma once
// Private interchange between two CPU probes on one host, not a cache.
// Only the oracle may use the independently clipped source area.
namespace room::stock {
class Pair {
    struct Record {
        link::Decoded d;
        uint32_t label=0;
        double a=0;
    };
    std::vector<std::array<Record,16>> records;
    const Record& get(size_t i,int f,int j)const{
        check(f>=0&&f<2&&j>=0&&j<8,"stock step");
        return records.at(i)[8*f+j];
    }
public:
    int first=-1;
    std::vector<Pixel> sites;
    explicit Pair(const char* file){
        std::ifstream in(file);
        std::string magic;
        unsigned n=0;
        in>>magic>>first>>n;
        check(in&&magic=="Y5x16"&&(first==0||first==200||first==535)&&n&&n<=65536,"stock header");
        records.resize(n);
        for(auto& row:records){
            int x=-1,y=-1;
            in>>x>>y;
            check(in&&x>=0&&x<1920&&y>=0&&y<1080&&
                  (sites.empty()||sites.back()<Pixel{x,y}),"stock site order");
            sites.emplace_back(x,y);
            bool active=false;
            for(int t=0;t<16;++t){
                int position=-1,j=-1,cut=-1;
                auto& r=row[t];
                in>>position>>j>>r.label;
                auto half=[&](){
                    uint16_t u=0;in>>u;
                    return double(std::bit_cast<_Float16>(u));
                };
                auto& s=r.d.screen;
                s.o={half(),half(),half()};s.a=half();
                for(double& b:s.b)b=half();
                in>>cut;
                check(in&&position==first+t/8&&j==t%8&&(cut==0||cut==1),"stock sample order");
                r.d.cut=cut;
                r.d.line={0,0,-1};r.d.opacity=0;
                if(!cut)continue;
                active=true;
                // Subtract in double, not in the producer's device precision.
                double x0=0,y0=0,x1=0,y1=0;
                in>>x0>>y0>>x1>>y1>>r.d.opacity>>r.a;
                double dx=x1-x0,dy=y1-y0;
                r.d.line={-dy,dx,dx*(y-y0)-dy*(x-x0)};
                check(in&&std::isfinite(dx+dy)&&r.d.opacity>0&&r.d.opacity<=1&&
                      r.a>=0&&r.a<=1,"stock edge payload");
            }
            check(active,"empty stock selection");
        }
        check(!(in>>magic)&&in.eof(),"stock trailing records");
    }
    link::Decoded read(size_t i,int f,int j)const{return get(i,f,j).d;}
    uint32_t owner(size_t i,int f,int j)const{return get(i,f,j).label;}
    double area(size_t i,int f,int j)const{return get(i,f,j).a;}
};
} // namespace room::stock
