struct MotionStats {
    Extra work;
    vector<double> delta,switchDelta;
    V previous;
    void record(Work w,Result r,Result ref,int frame,bool swapped) {
        work.add(r,ref,w);
        V e=r.rgb-ref.rgb;
        if(frame) {
            delta.push_back(sqrt(length2(e-previous)/3));
            if(swapped) switchDelta.push_back(delta.back());
        }
        previous=e;
    }
    static double rms(const vector<double>& a) {
        return a.empty()?0:sqrt(inner_product(a.begin(),a.end(),a.begin(),0.)/a.size());
    }
    void report(string name) const {
        work.print(name);
        cout<<"  adjacent "<<setprecision(7)<<rms(delta)<<" "<<pct(delta,.99)<<" "<<pct(delta,1)
            <<" on-switch "<<rms(switchDelta)<<" "<<(switchDelta.empty()?0:pct(switchDelta,1))<<endl;
    }
};
int track() {
    constexpr int steps=72;
    for(string name:{"cross","grid","uneven","finite","skew"}) {
        Case c=makeCase(name,true);
        vector<Site> sites;
        vector<Result> refs;
        vector<bool> swaps;
        Stats check;
        int old=-1;
        for(int j=0;j<steps;j++){
            double t=(j+.5)/steps;
            Site s({-.48+1.12*t,.12*sin(2*numbers::pi*t)-.09,0},true);
            sites.push_back(s);
            Work w;
            Select sel(c,s.p,16,w);
            swaps.push_back(j && sel.primary!=old); old=sel.primary;
            auto b=dense(c.mesh,s,121393,75025,.77,.18);
            check.add(dense(c.mesh,s,28657,17711,.21,.47),b,{});
            refs.push_back(b);
        }
        cout<<name<<" switches="<<count(swaps.begin(),swaps.end(),true)<<endl;
        check.print("refDelta");
        vector<MotionStats> methods(9);
        for(unsigned rep=0;rep<128;rep++) for(int j=0;j<steps;j++){
            auto& site=sites[j];
            uint32_t seed=4*(rep+32768);
            for(int arm=0;arm<9;arm++){
                Work w;
                Result r;
                if(arm==0) r=estimate(c.mesh,site,true,16,2,seed,w.cost,false,24);
                else if(arm==1) r=selected(c,site,64,0,seed,w);
                else r=guided(c,site,arm==3?64:16,arm<4?0:16,seed,w,arm!=4,true,arm==6,arm>=7,arm==8);
                methods[arm].record(w,r,refs[j],j,swaps[j]);
            }
        }
        int k=0;
        for(auto name:{"prefix24","point64","split-point16","split-point64","mis16","score16","stable16","coherent16","joint16"})
            methods[k++].report(name);
    }
    return 0;
}
