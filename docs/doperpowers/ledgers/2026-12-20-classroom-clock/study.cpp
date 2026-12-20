// NovaZeeke's Japanese Classroom, CC BY 3.0; Mitsuba version by
// Benedikt Bitterli. Stage the entire credited conversion incl LICENSE.txt.
// Private CPU comparison only. Original full-frame shutter remains authored.
#include <iterator>
#include "../2026-12-20-classroom/room.h"
#include "../2026-12-20-classroom/index.h"
#include "../2026-12-20-classroom/support.h"
#include "../2026-12-20-classroom/audit.h"
#include "../2026-12-20-classroom/light.h"
#include "../2026-12-20-classroom/motion.h"
#include "response.h"
#include "clock.h"
#include "measure.h"
#include "compare.h"

namespace room::timing {
inline void study(const World& w,int f,int start,int count){
    const bool pinned=f==58||f==59;
    check((pinned||f==65||f==77||f==89)&&start>=0&&count>0&&count<=4096,
          "expected reveal or holdout pair, START COUNT");
    Frame a=support::bound(w,f),b=support::bound(w,f+1);
    Set all=a.footprint;
    all.insert(b.footprint.begin(),b.footprint.end());
    check((!pinned||all.size()==(f==58?938:905))&&start<int(all.size()),"old footprint changed or slice outside");
    int n=std::min(count,int(all.size())-start);
    auto begin=std::next(all.begin(),start);
    Set keys(begin,std::next(begin,n));
    cout<<"clockPair f="<<f<<" population="<<all.size()<<" start="<<start<<" count="<<n<<std::endl;
    md::Window window(keys);
    array<Bills,Count> costs{};
    md::Work baseline;
    Exposure left,right;
    left.evaluate(w,window,a,baseline,costs);
    right.evaluate(w,window,b,baseline,costs);
    check(baseline.directDisagree==0&&baseline.geometry.poses==400&&
          baseline.geometry.laneChecks==64L*n,"lost old visibility controls");
    compare(a,b,window,left,right,keys.size()==all.size());
    cout<<"previousControl\n";
    baseline.print();
    for(int k=0;k<Count;++k)costs[k].print(k,2L*n);
    cout<<"PASS clockPair f="<<f<<" population="<<all.size()<<" start="<<start<<" count="<<n<<'\n';
}
} // namespace room::timing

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
    room::audit::controls();
    room::motion_detail::controls(room::motion_detail::fixture);
    room::timing::controls();
    const room::World w(std::cin);
    room::timing::study(w,number(argv[2]),number(argv[3]),number(argv[4]));
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom clocks: "<<e.what()<<'\n';
    return 1;
}
