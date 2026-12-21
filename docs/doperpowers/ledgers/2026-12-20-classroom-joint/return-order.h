#pragma once
// Private two-exposure Classroom edit history. Include after scatter.cpp's headers.
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace room::scatter {

inline void orderLogControls(){
    using Address=std::uint16_t;
    auto rejects=[](auto action){
        try{action();}catch(const std::runtime_error&){return true;}
        return false;
    };
    auto replay=[&](const std::vector<Address>& writes){
        OrderLog log;
        for(auto address:writes)log.append(address);
        check(log.size()==writes.size()&&rejects([&]{log.reset();}),"order build state");
        log.seal();
        const auto held=log.bytes();
        check(held>=sizeof(log)&&log.size()==writes.size(),"order seal size");
        check(rejects([&]{log.append(0);})&&rejects([&]{log.seal();}),"mutable sealed order");
        for(int pass=0;pass<2;++pass){
            log.reset();
            if(!writes.empty())check(rejects([&]{log.finish();}),"short order accepted");
            for(auto address:writes)check(log.next()==address,"return write order");
            check(rejects([&]{(void)log.next();}),"past order end");
            log.finish();
            check(log.bytes()==held&&rejects([&]{log.finish();}),"order replay state");
        }
        return held;
    };
    replay({});
    replay({32399});
    // A global sort, merging the two jobs for a frame, or reading the
    // second frame in lockstep with the first would all scramble this.
    replay({2,126,128,32398,0,130,32396,1,129,32399,3,127,131});
    replay({0,2,4,100,101,103,105,107}); // no observable descent
    OrderLog bad;
    check(rejects([&]{bad.append(32400);}),"order domain");
    bad.append(1);
    check(rejects([&]{bad.append(2);}),"backwards frame");

    // All addresses exactly once, different job boundaries, long empty
    // and full spans, sparse exceptions, and irregular interleaved bits.
    std::vector<Address> full;
    for(unsigned f=0;f<2;++f)for(int job=0;job<2;++job)for(unsigned s=0;s<16200;++s){
        bool mixed=s<2048?s%2==0:s<8192?s==4097:s<14336?true:
                   (s%19<3||s%23==1);
        if(f&&(s==64||s==16199))mixed=!mixed;
        if(int(mixed)==job)full.push_back(Address(2*s+f));
    }
    check(full.size()==32400&&replay(full)<full.size()*sizeof(Address),"unpacked full order");
    std::cout<<"orderLogControls empty=1 tail=1 overlap=1 fourPass=1 full=32400 rewind=1 exact=1\n";
}
} // namespace room::scatter
