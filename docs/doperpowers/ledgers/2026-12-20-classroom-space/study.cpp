// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the credited conversion including LICENSE.txt.
// Private analytical study, no authored sample or clock setting changes.
#include <iterator>
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/support.h"
#include "../2026-12-20-classroom/audit.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-clock/response.h"
#include "../2026-12-20-classroom-clock/clock.h"
#include "../2026-12-20-classroom-clock/measure.h"
#include "../2026-12-20-classroom-clock/compare.h"
#include "pattern.h"
#include "validation.h"
#include "exact.h"
#include "sample.h"
#include "report.h"

namespace room::space {
inline void study(const World& w,Pin pin,int start,int count){
    Frame a=support::bound(w,pin.f),b=support::bound(w,pin.f+1);
    Set all=a.footprint;
    all.insert(b.footprint.begin(),b.footprint.end());
    check(int(all.size())==pin.sites,"changed pair union");
    check(start>=0&&start<pin.sites&&count>0&&count<=4096,"invalid slice");
    int n=std::min(count,pin.sites-start);
    auto begin=std::next(all.begin(),start);
    md::Window window(Set(begin,std::next(begin,n)));
    auto describe=[&]{
        cout<<"spacePair f="<<pin.f<<" population="<<pin.sites<<" start="<<start<<" count="<<n<<std::endl;
    };
    describe();
    Work bill;
    Exposure left,right;
    left.evaluate(w,window,a,bill);right.evaluate(w,window,b,bill);
    bill.print(2L*n);
    report(pin,window,left,right,bill);
    cout<<"PASS ";describe();
}
} // namespace room::space

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==5&&std::string(argv[1])=="pair","pair F START COUNT; supply verified mesh stream");
    auto number=[](std::string s){
        size_t n=0;
        int x=std::stoi(s,&n);
        room::check(n==s.size()&&x>=0,"invalid nonnegative index");
        return x;
    };
    auto pin=room::space::prior(number(argv[2]));
    room::audit::controls();
    room::motion_detail::controls(room::motion_detail::fixture);
    room::timing::controls();
    room::space::validate();
    const room::World world(std::cin);
    room::space::study(world,pin,number(argv[3]),number(argv[4]));
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom space: "<<e.what()<<'\n';
    return 1;
}
