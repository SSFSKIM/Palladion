#pragma once
void report(const string& label,const Film& s) {
    Film rev=s;
    reverse(rev.begin(),rev.end());
    Price p;
    auto v=local(s,&p),u=prefix(s);
    auto c=[](Result r){return code(r.out[1]);};
    cout<<label<<" stock="<<c(stock(s))<<" step="<<c(stock(s,true))
        <<" stack="<<c(v)<<" prefix="<<c(u)<<" revPrefix="<<c(prefix(rev))
        <<" views="<<v.w.views<<"/"<<u.w.views<<" over="<<v.w.over<<"/"<<u.w.over
        <<" peakBlocks="<<p.peak<<" stateRW="<<8*p.words<<endl;
    require(diff(v.out,sweep(s))<1e-11 && diff(v.out,local(rev).out)<1e-11,"stack resolution");
}
void compareLocal() {
    for(double d:{0.,0x1p-15,.001,.01,.03125,.0625-0x1p-15,.0625,.5}) {
        cout<<"d="<<d;
        report(" seam",seam(d,12));
    }
    for(double d:{.0625-0x1p-15,.0625}) {
        auto v=seam(d,0);
        for(int j=0;j<4;j++) v[j].light=scene(64512);
        cout<<"d="<<d;
        report(" HDR",v);
    }
    report("aligned",make(Case::Colour));
    report("opposed",make(Case::Colour,1));
    report("pulse",make(Case::Pulse));
    report("blackout",make(Case::Blackout));
    Film chain=seam(0,12);
    for(int j=1;j<8;j++) chain[j].ink.o[0]=chain[j-1].ink.o[0]+(8-j)/128.;
    report("descending",chain);
    for(auto kind:{Case::Clear,Case::Text,Case::Fade,Case::Edge}) {
        int cap=0;
        long long views=0,over=0,bytes=0;
        double peak=0,err=0,delta=0,prev=0;
        for(int f=0;f<96;f++) {
            auto s=make(kind,f);
            Price p;
            auto a=local(s,&p);
            require(diff(a.out,sweep(s))<1e-10,"missed partition");
            double e=code(a.out[1])-code(stock(s).out[1]);
            err+=e*e;
            peak=max(peak,abs(e));
            if(f) delta+=(e-prev)*(e-prev);
            prev=e;
            cap=max(cap,p.peak);
            views+=a.w.views;
            over+=a.w.over;
            bytes+=8*p.words;
        }
        cout<<"track="<<int(kind)<<" views="<<views<<" over="<<over
            <<" cap="<<cap<<" avgStateRW="<<bytes/96.<<" rms="<<sqrt(err/96)
            <<" peak="<<peak<<" delta="<<sqrt(delta/95)<<endl;
    }
    mt19937 gen(484);
    double drift=0,reversed=0,wrong=0,jump=0,asym=0;
    int cap=0;
    for(int trial=0;trial<8192;trial++) {
        Film s;
        for(int i=0;i<8;i++) {
            auto& r=s[i];
            double a=.5+int(gen()%8)/256.;
            r.ink=uniformInk(a,.5);
            if(i && gen()%5==0) r.ink=s[i-1].ink;
            else {
                r.ink.o[0]+=(int(gen()%129)-64)/2048.;
                if(gen()%7==0) r.ink.b={0,1,0,1};
            }
            r.light=scene(ldexp(1.,int(gen()%26)-10),(gen()%33)/32.,.15);
        }
        Film rev=s;
        reverse(rev.begin(),rev.end());
        Price p;
        auto a=local(s,&p);
        cap=max(cap,p.peak);
        drift=max(drift,diff(a.out,sweep(s)));
        reversed=max(reversed,diff(a.out,local(rev).out));
        asym=max(asym,diff(codes(prefix(s).out),codes(prefix(rev).out)));
        s[gen()%8].ink.o[0]+=0x1p-15;
        jump=max(jump,abs(code(a.out[1])-code(local(s).out[1])));
        for(auto& r:s) r.ink=s[0].ink;
        wrong=max(wrong,diff(local(s).out,stock(s).out));
    }
    cout<<"near=8192 sweep="<<drift<<" reverse="<<reversed<<" fixed="<<wrong
        <<" maxEditGreen="<<jump<<" maxPrefixAsym="<<asym<<" cap="<<cap<<endl;
    require(max({drift,reversed,wrong})<1e-10,"near-state validation");
}
