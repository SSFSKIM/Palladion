#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "link.h"

int main()try{
    room::link::controls();
    const room::motion_detail::Window w{room::ink::crop()};
    long records=0,cuts=0,endpoints=0;
    for(int axis:{0,1})for(bool reverse:{false,true})for(double opacity:{1.,.5}){
        room::ink::Ink ink{reverse,opacity};
        room::link::Link link;
        link.send(w.sites,axis,ink);
        link.print();
        for(size_t i=w.sites.size();i-->0;)for(int j=7;j>=0;--j){
            auto src=room::ink::plane(w.sites[i],axis,j);
            auto ref=ink.record(src);
            double q=std::lround(ink.fraction(src)*255)/255.;
            auto half=[](double x){return double(_Float16(x));};
            auto c=room::ink::pigment*(opacity*q);
            ref.a=half(opacity*q);
            ref.o={half(c.x),half(c.y),half(c.z)};
            auto d=link.read(i,j);
            room::check(d.screen==ref&&d.opacity==opacity,"packed state");
            room::motion_detail::Ring inside,outside;
            room::motion_detail::divide(room::motion_detail::square()[0].polygon,
                                        d.line,inside,outside);
            double area=room::motion_detail::area(inside);
            room::check(std::abs(area-ink.fraction(src))<1e-12&&
                        d.cut==(area>0&&area<1),"lost area or wrong address");
            if(d.cut)for(auto p:room::motion_detail::lanes)
                room::check((d.line.at(p)>0)==ink.covers(src,p),"wrong edge sense");
            ++records;cuts+=d.cut;
            endpoints+=d.cut&&(ref.a==0||ref.a==1);
        }
    }
    std::cout<<"PASS bridge records="<<records<<" cuts="<<cuts<<" endpoints="<<endpoints<<'\n';
}catch(const std::exception& e){
    std::cerr<<"FAIL bridge: "<<e.what()<<'\n';
    return 1;
}
