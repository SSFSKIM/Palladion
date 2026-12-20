// NovaZeeke's Japanese Classroom, CC BY 3.0; retain the staged LICENSE.txt.
// No native renderer linkage. Run from the root containing AgX assets.
#include <iterator>
#include "room.h"
#include "index.h"
#include "support.h"
#include "audit.h"
#include "light.h"
#include "motion.h"

namespace room {
inline void pairStudy(const World& w,int f,int start,int count){
    check(f>=0&&f<90&&start>=0&&count>0&&count<=4096,"invalid pair arguments");
    Frame left=support::bound(w,f),right=support::bound(w,f+1);
    Set all=left.footprint;
    all.insert(right.footprint.begin(),right.footprint.end());
    check(start<int(all.size()),"start beyond pair");
    auto begin=all.begin();
    std::advance(begin,start);
    int n=std::min(count,int(all.size())-start);
    Set slice(begin,std::next(begin,n));
    std::cout<<"pair f="<<f<<" population="<<all.size()<<" start="<<start<<" count="<<n
             <<" x0="<<slice.begin()->first<<" x1="<<slice.rbegin()->first<<std::endl;
    motion(w,left,right,slice);
    std::cout<<"PASS pair f="<<f<<" start="<<start<<" count="<<n
             <<" end="<<start+n<<" population="<<all.size()<<'\n';
}
} // namespace room

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    using room::check;
    check(argc>=2,"use overview [BEGIN END] or pair F START COUNT; feed verified mesh stream");
    auto number=[](std::string arg){
        size_t n=0;
        int k=std::stoi(arg,&n);
        room::check(n==arg.size()&&k>=0,"expected nonnegative integer");
        return k;
    };
    room::audit::controls();
    const room::World w(std::cin);
    if(std::string(argv[1])=="overview"){
        check(argc==2||argc==4,"overview [BEGIN END]");
        int first=argc==4?number(argv[2]):0,last=argc==4?number(argv[3]):91;
        check(first<last&&last<=91&&(first==0||first>=30),"use 0 or 30..90, end exclusive");
        room::audit::overview(w,first,last);
        std::cout<<"PASS overview begin="<<first<<" end="<<last<<'\n';
    }else{
        check(std::string(argv[1])=="pair"&&argc==5,"pair F START COUNT");
        room::pairStudy(w,number(argv[2]),number(argv[3]),number(argv[4]));
    }
}catch(const std::exception& error){
    std::cerr<<"FAIL classroom: "<<error.what()<<'\n';
    return 1;
}
