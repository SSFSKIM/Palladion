#pragma once
namespace room::opening {
namespace md=room::motion_detail;
namespace mm=room::moments;
using std::array;
using std::vector;
using std::cout;

// f9450f8e8 CPU replay vs 49fadbc45, full pair cohorts only.
inline void pinPrior(int f,long calls,long sites,const md::Errors& paired){
    struct Prior {int f;long calls,sites;double sse,hi;long over;};
    constexpr Prior data[]{
        {58,23816,0,13.0507510146935,1.16834669095465,1},
        {59,25204,13,131.092998003647,2.42469936432107,23},
        {65,32643,69,147.272709391781,4.17935070947144,44},
        {77,36248,186,165.139660924112,4.46834034809581,38},
        {89,40001,149,288.357876968956,3.3954556351319,42}
    };
    for(auto p:data)if(p.f==f){
        check(calls==p.calls&&sites==p.sites&&paired.effect.over==p.over&&
              std::abs(paired.effect.sse-p.sse)<1e-5&&std::abs(paired.effect.hi-p.hi)<1e-5,
              "seven-pose pool replay changed");
        return;
    }
    throw std::invalid_argument("unknown opening pair");
}
inline void controls(){
    pool::Prices bill;
    V a{1,0,0},b{0,1,0};
    pool::Key k{0,{0,0,1}};
    pool::Groups groups{pool::member(k,0,4,a,1),pool::member(k,1,4,b,1)};
    bill.reduce(groups,1);
    const auto& g=groups.at(0);
    check(g.mass==1.5&&g.j==0&&peak(g.direction()-normalize(a+2*b))<1e-14,
          "opening merged with wrong time weight");

    // Opening colour cannot be reverted. Four opening-only keys,
    // later counts 5,4,...,4. Only reverting j=1 saves a slot.
    vector<unsigned> used(4,1);
    for(int j=1;j<8;++j)used.insert(used.end(),j==1?5:4,1u<<j);
    // j=2 also touches an opening key. Its lower loss makes it
    // attractive, but it only frees four slots, not five.
    used[0]|=1u<<2;
    pool::Loss loss{};loss[1]=.8;loss[2]=.1;
    check(bill.select(used,0,loss,32)==2,"reverted opening or miscounted capacity");
    used.pop_back();
    check(bill.select(used,0,loss,32)==0,"did not spend freed opening shades");
}
} // namespace room::opening
