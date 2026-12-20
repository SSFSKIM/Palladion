#pragma once
// Signed fan input exercises the two directions of the earlier stock
// alias. A cached screen colour and label are not a transmission key.
namespace room {
inline void revisionControls(){
    using namespace pqbeam;
    constexpr uint16_t one=0x3c00;
    auto site=[](motion_detail::Ring open,uint32_t owner){
        Site s{962,500,{}};
        std::vector<Edge> fans;
        for(size_t i=0;i<open.size();++i){
            auto a=open[i],b=open[(i+1)%open.size()];
            double cross=motion_detail::cross2(a,b);
            if(!cross)continue;
            if(cross<0)std::swap(a,b);
            fans.push_back({{a.x,a.y},{b.x,b.y},cross<0?-1.:1.});
        }
        auto alpha=std::bit_cast<uint16_t>(_Float16(128.f/255.f));
        for(auto& r:s.steps)r={{0,0,0,alpha,one,0,one,0},owner,Type::Boundary,fans};
        return s;
    };
    const motion_detail::Ring left{{.75,0},{1,0},{1,1},{.25,1}};
    const motion_detail::Ring right{{0,.75},{1,.25},{1,1},{0,1}};
    beam::Pair cold({site(left,73)},200),moved({site(right,73)},200),retag({site(left,99)},200);
    boundary::Pieces half{{1,{{0,0},{1,0},{1,1}}},{2,{{0,0},{1,1},{0,1}}}};
    auto code=[&](const beam::Pair& input){
        auto d=input.read(0,0,0);
        boundary::Integrator calc;
        auto m=calc.solve(input.edges(0,0,0),half);
        double w=m.weighted.at(1).mass/m.z;
        namespace t=ink::transfer_detail;
        return motion_detail::rounded(t::codes(t::over(d.screen,V{w,w,w}))).x;
    };
    auto rejects=[&](const beam::Pair& b){
        try{compare(cold.data(),b.data());}
        catch(const std::runtime_error&){return true;}
        return false;
    };
    check(cold.step(0,0,0).owner==moved.step(0,0,0).owner&&
          cold.read(0,0,0).screen==moved.read(0,0,0).screen&&
          code(cold)==103&&code(moved)==82&&rejects(moved),"stale revision aperture");
    check(cold.step(0,0,0).owner!=retag.step(0,0,0).owner&&code(retag)==103&&
          rejects(retag),"stale revision pick");
    std::cout<<"revisionControls original=103 equalPacked=82 newLabel=99 unchangedCode=103\n";
}
} // namespace room
