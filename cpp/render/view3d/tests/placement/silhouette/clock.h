#pragma once
// Common clock: 60 Hz, half frame. u=0 always obtains the unchanged opening.
// R15 and R15C share poses; U8 and U8C share poses. No blend of identity data.
enum Rule { U8, R15, Mid8, U8C, R15C, M96, M192, Count };
constexpr std::array<const char*,Count> names{"U8","R15","Mid8","U8C","R15C","M96","M192"};
int steps(int r) {return r==M192 ? 192 : r==M96 ? 96 : 8;}
double timeAt(int r,int j) {
    if (r==R15 || r==R15C) return 2.*j/15;
    if (r==U8 || r==U8C) return j/8.;
    return (j+.5)/steps(r);
}
double weight(int r,int j) {
    constexpr int u[]={49,196,226,188,131,104,156,336};
    constexpr int a[]={24269,61513,63203,61231,57921,55597,56583,63203};
    if (r==R15) return (j ? 2. : 1.)/15;
    if (r==U8C) return u[j]/1386.;
    if (r==R15C) return a[j]/443520.;
    return 1./steps(r);
}
void checkClocks() {
    for (int r=0;r<Count;++r) {
        double mass=0,d=0,first=0,second=0,third=0;
        for (int j=0;j<steps(r);++j) {
            double u=timeAt(r,j),w=weight(r,j);
            insist(u>=0 && u<1 && w>0 && (!j || u>timeAt(r,j-1)),"invalid pose");
            d=std::max({d,std::abs(u-mass),std::abs(u-mass-w)});
            mass+=w;
            first+=w*u;
            second+=w*u*u;
            third+=w*u*u*u;
        }
        if (r==U8C || r==R15C)
            insist(std::abs(first-.5)+std::abs(second-1./3)+std::abs(third-.25)<1e-12,"cubic integral");
        if (r==U8 || r==R15 || r==U8C || r==R15C)
            insist(timeAt(r,0)==0,"opening moved");
        if (r==R15) insist(std::abs(d-1./15)<1e-12,"bad anchored discrepancy");
        insist(std::abs(mass-1)<1e-12,"shutter normalization");
        std::cout<<names[r]<<" stepDiscrepancy="<<d<<" tMean="<<first<<'\n';
    }
    // Hard negative: a disocclusion confined to a small opening around 7/8.
    // All anchored-minimax nodes miss, U8 hits once and is exact for a 1/8-wide
    // pulse only if that pulse contains no other node. Use a narrower 3/32 pulse.
    double stock=0,shifted=0;
    for (int j=0;j<8;++j) {
        if (std::abs(timeAt(U8,j)-.875)<3./64) stock+=weight(U8,j);
        if (std::abs(timeAt(R15,j)-.875)<3./64) shifted+=weight(R15,j);
    }
    insist(stock==.125 && shifted==0 && std::abs(stock-3./32)<3./32,"missing pulse counterexample");
}
