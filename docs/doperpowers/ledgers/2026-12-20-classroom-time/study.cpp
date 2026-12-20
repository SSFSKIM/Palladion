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
#include "../2026-12-20-classroom-space/pattern.h"
#include "../2026-12-20-classroom-space/validation.h"
#include "../2026-12-20-classroom-space/exact.h"
#include "../2026-12-20-classroom-space/sample.h"
#include "../2026-12-20-classroom-space/report.h"

#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-moments/walls.h"
#include "../2026-12-20-classroom-moments/illumination.h"
#include "../2026-12-20-classroom-moments/budget.h"
#include "../2026-12-20-classroom-pool/batch.h"
#include "../2026-12-20-classroom-pool/response.h"
#include "../2026-12-20-classroom-pool/schedule.h"
#include "../2026-12-20-classroom-pool/evaluate.h"
#include "../2026-12-20-classroom-pool/compare.h"

#include "picks.h"
#include "glint.h"
#include "quadrature.h"
#include "exposure.h"
#include "compare.h"

namespace room::temporal {
inline void study(const World& w,const Rules& clocks,space::Pin pin,int start,int count){
    Frame a=support::bound(w,pin.f),b=support::bound(w,pin.f+1);
    Set all=a.footprint;
    all.insert(b.footprint.begin(),b.footprint.end());
    check(int(all.size())==pin.sites,"changed pair union");
    check(start>=0&&start<pin.sites&&count>0&&count<=4096,"invalid slice");
    int n=std::min(count,pin.sites-start);
    auto begin=std::next(all.begin(),start);
    md::Window window(Set(begin,std::next(begin,n)));
    auto describe=[&]{
        cout<<"timePair f="<<pin.f<<" population="<<pin.sites<<" start="<<start<<" count="<<n<<std::endl;
    };
    describe();
    Bill bill;
    Endpoint left,right;
    left.evaluate(w,window,a,clocks,bill);right.evaluate(w,window,b,clocks,bill);
    bill.print(2L*n);
    compare(pin,window,left,right,bill);
    cout<<"PASS ";describe();
}
} // namespace room::temporal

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
    room::moments::geometryControls();
    room::pool::controls();
    room::pool::scheduleControls();
    room::picks::controls();
    auto clocks=room::temporal::rules();
    room::temporal::controls(clocks);
    room::temporal::wallSweep(clocks);
    const room::World world(std::cin);
    room::glint::run(world);
    room::temporal::study(world,clocks,pin,number(argv[3]),number(argv[4]));
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom time: "<<e.what()<<'\n';
    return 1;
}
