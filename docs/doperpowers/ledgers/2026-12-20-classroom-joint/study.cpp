// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the credited conversion including LICENSE.txt.
// Private CPU discriminator, no native path or timing.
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
#include "../2026-12-20-classroom-ink/transfer.h"
#include "../2026-12-20-classroom-ink/cut.h"
#include "../2026-12-20-classroom-ink/plane.h"
#include "../2026-12-20-classroom-ink/reference.h"
#include "../2026-12-20-classroom-ink/measure.h"
#include "../2026-12-20-classroom-ink/evaluate.h"
#include "../2026-12-20-classroom-ink/compare.h"

#include "link.h"
#include "sparse.h"
#include "multi.h"
#include "consume.h"
#include "checks.h"
#include "report.h"
#include "frame.h"

int main()try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::motion_detail::controls(room::motion_detail::fixture);
    room::picks::controls();
    room::ink::cutControls();
    room::ink::controls();
    room::ink::planeControls();
    room::link::controls();
    room::joint::sparseControls();
    room::joint::rampControl();
    const room::World w(std::cin);
    const room::motion_detail::Window win{room::ink::crop()};
    room::check(win.sites.size()==1152,"wrong crop");
    room::joint::run(w,win);
    room::multi::run(w,win);
    std::cout<<"PASS joint f=59,60 sites="<<win.sites.size()<<" cases=8 poses=8\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom joint: "<<e.what()<<'\n';
    return 1;
}
