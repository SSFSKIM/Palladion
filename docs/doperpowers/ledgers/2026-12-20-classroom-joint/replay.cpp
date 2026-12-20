// Scratch transfer discriminator. Consume only the ordered export,
// not the scene package or any visibility result.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "link.h"
#include "stock.h"

int main(int argc,char** argv)try{
    using namespace room;
    namespace md=motion_detail;
    check(argc==2,"pass export file");
    stock::Pair p(argv[1]);
    size_t cuts=0,plain=0,rounded=0,taps=0;
    double peak=0;
    for(size_t i=p.sites.size();i-->0;)for(int j=7;j>=0;--j)for(int f:{1,0}){
        auto d=p.read(i,f,j);
        if(!d.cut){++plain;continue;}
        ++cuts;rounded+=d.screen.a==0||d.screen.a==1;
        auto l=d.line;
        // Affine form over the uniform square: reflect signs then
        // integrate a pair of ramps. Avoid a near-axis subtraction.
        double a=std::abs(l.x),b=std::abs(l.y);
        if(a>b)std::swap(a,b);
        double h=l.b+std::max(0.,l.x)+std::max(0.,l.y);
        check(b>0&&h>0&&h<a+b,"line not crossing");
        bool flip=h>(a+b)/2;
        if(flip)h=a+b-h;
        double area=h<a?.5*(h/a)*(h/b):(h-a*.5)/b;
        if(flip)area=1-area;
        peak=std::max(peak,std::abs(area-p.area(i,f,j)));
        for(int k=0;k<4;++k){
            double s=l.at(md::lanes[k]);
            if(s!=0)taps+=((s>0)!=(d.screen.b[k]>0));
        }
    }
    std::cout<<"stockRead first="<<p.first<<" sites="<<p.sites.size()<<" cuts="<<cuts
             <<" uncategorized="<<plain<<" endpoints="<<rounded<<" pointDiff="<<taps
             <<" areaPeak="<<peak<<'\n';
    check(cuts&&plain&&rounded&&peak<1e-10,"missing or inaccurate device edges");
    if(p.first==0){
        check(p.sites.size()==1,"alias fixture shape");
        auto a=p.read(0,0,0),b=p.read(0,0,1);
        check(a.screen==b.screen&&p.owner(0,0,0)==73&&p.owner(0,0,1)==73,"packed replay");
        auto white=[](room::link::Decoded d){
            md::Ring in,out,lit,dark;
            md::divide(md::square()[0].polygon,d.line,in,out);
            md::divide(out,{1,-1,0},lit,dark);
            return md::area(lit)/md::area(out);
        };
        check(white(a)==.375&&white(b)==.625,"axis, sign, or address changed");
        check(p.area(0,1,7)==1./4096&&p.read(0,1,7).screen.a==0,"lost final tiny cap");
    }
    std::cout<<"PASS stockRead\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL stockRead: "<<e.what()<<'\n';
    return 1;
}
