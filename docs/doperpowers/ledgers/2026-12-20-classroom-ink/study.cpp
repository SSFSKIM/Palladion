// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the credited conversion including LICENSE.txt.
// Private CPU discriminator, not the packed Tier 0 or native path.
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "../2026-12-20-classroom-clock/clock.h"
#include "../2026-12-20-classroom-moments/geometry.h"
#include "../2026-12-20-classroom-moments/illumination.h"
#include "../2026-12-20-classroom-pool/batch.h"
#include "../2026-12-20-classroom-pool/response.h"
#include "../2026-12-20-classroom-pool/schedule.h"
#include "../2026-12-20-classroom-time/picks.h"
#include "transfer.h"
#include "cut.h"
#include "plane.h"
#include "reference.h"
#include "measure.h"
#include "evaluate.h"
#include "compare.h"

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::motion_detail::controls(room::motion_detail::fixture);
    room::picks::controls();
    room::ink::cutControls();
    room::ink::controls();
    room::ink::planeControls();
    const room::World w(std::cin);
    const room::motion_detail::Window win{room::ink::crop()};
    room::check(win.sites.size()==1152,"wrong crop");
    room::check(argc==1 || (argc==2 && std::string(argv[1])=="--packed"),"expected [--packed]");
    room::ink::Work bill;
    for(auto& axis:bill.axis)for(auto& meter:axis.work)meter.usePacked=argc==2;
    std::cout<<"inkRecord "<<(argc==2?"packed":"analytic")<<'\n';
    auto left=room::ink::evaluate(w,win,59,bill);
    auto right=room::ink::evaluate(w,win,60,bill);
    bill.print(2L*long(win.sites.size()));
    room::ink::compare(win,left,right);
    std::cout<<"PASS ink f=59,60 sites="<<win.sites.size()<<" cases=8 poses=8\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom ink: "<<e.what()<<'\n';
    return 1;
}
