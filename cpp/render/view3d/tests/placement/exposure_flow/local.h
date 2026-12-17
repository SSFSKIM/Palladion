#pragma once
#include "partition.h"
#include "compare.h"
void localCheck() {
    for(Case k:{Case::Blackout,Case::Pulse,Case::Colour,Case::Hard,Case::Swapped}) {
        auto s=make(k);
        double e=diff(codes(local(s).out),codes(stock(s).out));
        cout<<"separated case="<<int(k)<<" error="<<e<<endl;
        require(e<1e-9,"a strong change altered another exposure");
    }
}
