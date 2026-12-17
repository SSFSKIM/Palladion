#pragma once
// Exercise non-binary support, all seven backdrop components,
// strong illumination, and repeated exact runs.
void audit() {
    mt19937 rng(324856);
    auto u=[&](){return (rng()%257)/256.;};
    double balance=0,reverse=0,constant=0,small=0,fall=0;
    for(int trial=0;trial<8192;trial++) {
        Film s;
        for(int j=0;j<8;j++) {
            auto& p=s[j];
            Ink h=uniformInk(u(),u());
            for(auto& c:h.o) c=u()*h.a;
            for(auto& v:h.b) v=u();
            if(j && rng()%3==0) h=s[j-1].ink;
            array<Light,4> a;
            for(auto& z:a) {
                z=scene(1,u(),u());
                for(int c=4;c<7;c++) z[c]*=ldexp(1.+u(),int(rng()%19)-10);
            }
            p={h,condition(h,a)};
        }
        auto z=flow(s,&balance);
        auto r=s;
        std::reverse(r.begin(),r.end());
        reverse=max(reverse,diff(z.out,flow(r).out));
        r=s;
        for(auto& p:r) p.ink=r[0].ink;
        constant=max(constant,diff(flow(r).out,stock(r).out));
        int k=rng()%8;
        r=s;
        auto& h=r[k].ink;
        h.o[0]=min(h.a,h.o[0]+0x1p-15);
        small=max(small,abs(code(flow(r).out[1])-code(z.out[1])));
        r=s;
        r[k].light[5]*=2;
        fall=min(fall,code(flow(r).out[1])-code(z.out[1]));
    }
    cout<<"audit=8192 balance="<<balance<<" reverse="<<reverse<<" static="<<constant
        <<" crossChannel="<<small<<" worstGreenDecrease="<<fall<<endl;
    require(balance<1e-9 && reverse<1e-10 && constant<1e-10 && fall>-1e-9,"flow invariant");
}
