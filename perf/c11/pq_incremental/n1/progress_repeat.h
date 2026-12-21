#pragma once
// This comparison runs after both nested clocks have been evaluated
// and bound to a single immutable Screen package, view and backdrop.
#include "event_pose.h"
#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <vector>

namespace pqprogress {

class Repeat {
    using Step=palladion::schema::OverlayStep;
    using Steps=std::span<const Step* const>;
    pqevent::Proof proof;

    // Every packed run then triples in length. Its share stays m/8
    // because (3*m)/24 is the same exact binary fraction. Repeated
    // sums of <=24 identical uploaded half values are exact in float,
    // so division by run length also gives the same backdrop. No
    // assumption about constant endpoints or which pixels moved.
    bool triples(Steps pilot,Steps sides){
        if((pilot.size()!=1&&pilot.size()!=8)||(sides.size()!=1&&sides.size()!=16))
            throw std::logic_error("invalid repeat schedules");
        const int checks=pilot.size()==1&&sides.size()==1?1:16;
        for(int i=0;i<checks;++i){
            const auto& a=*pilot[pilot.size()==1?0:i/2];
            const auto& b=*sides[sides.size()==1?0:i];
            if(!proof.same(a,b))return false;
        }
        return true;
    }

    friend void repeatControls();
public:
    std::vector<std::uint8_t> pilot;
    bool matched=false;
    void compare(int frame,const palladion::schema::FrameSnapshot& extra){
        if(pilot.empty())throw std::logic_error("missing pilot snapshot");
        const auto* first=flatbuffers::GetRoot<palladion::schema::FrameSnapshot>(pilot.data());
        const auto& a=*first->overlay()->steps();
        const auto& b=*extra.overlay()->steps();
        std::array<const Step*,8> centres;
        std::array<const Step*,16> sides;
        if(a.size()>centres.size()||b.size()>sides.size())
            throw std::logic_error("unbound repeat schedule");
        for(std::uint32_t j=0;j<a.size();++j)centres[j]=a.Get(j);
        for(std::uint32_t j=0;j<b.size();++j)sides[j]=b.Get(j);
        matched=triples({centres.data(),a.size()},{sides.data(),b.size()});
        std::cout<<"progressRepeat frame="<<frame<<" matched="<<matched
                 <<" pilotCapacity_B="<<pilot.capacity()<<" pairs="<<proof.pairs
                 <<" ordinal_tests="<<proof.ordinals<<" fields_B="<<proof.fields
                 <<" vectors_B="<<proof.vectors<<'\n';
        std::vector<std::uint8_t>().swap(pilot);
    }
};

inline void repeatControls(){
    namespace d=pqevent::check_detail;
    const auto a=d::pack([](auto&){}),b=d::pack([](auto& s){s.draws[0]->opacity=.125f;});
    std::array<const Repeat::Step*,8> centre;
    std::array<const Repeat::Step*,16> sides;
    for(int i=0;i<8;++i){
        centre[i]=&d::root(i==3||i==4?b:a);
        sides[2*i]=sides[2*i+1]=centre[i];
    }
    d::require(Repeat{}.triples(centre,sides),"lost stepped repeat");
    d::require(!Repeat{}.triples(centre,{sides.data(),1})&&
               !Repeat{}.triples({centre.data(),1},sides),"missed internal change");
    for(int i=0;i<16;++i){
        const auto* old=sides[i];
        sides[i]=old==&d::root(a)?&d::root(b):&d::root(a);
        d::require(!Repeat{}.triples(centre,sides),"missed side-only change");
        sides[i]=old;
    }
    std::cout<<"progressRepeatControls internal=1 changed_sides=16 collapsed=1\n";
}
} // namespace pqprogress
