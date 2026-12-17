int compare(bool broken){
    Split test(-1,1);
    DiskWork foil;
    if(broken)test.add(Poly(.5525,.0525,.5525,false));
    else circles(test,Poly(.75,-.25,.75,false),Poly(0,0,0,false),0,0,.1,foil);
    test.sort();
    double mass=0;
    for(int j=1;j<test.n;j++){
        double a=test.times[j-1],b=test.times[j];
        if(abs(sq(.5*(a+b))-.25)<.1)mass+=b-a;
    }
    double expected=2*(sqrt(.35)-sqrt(.15));
    cout<<"two disjoint visits "<<mass<<" expected "<<expected<<endl;
    if(abs(mass-expected)>1e-9){cerr<<"FAIL missing disk crossings\n";return 1;}
    // Original sites plus a blind set, including a different base decal
    // motion and opposite yaw sweep. Audit the largest 4-piece miss with
    // a higher independent point rate, not only another fitted estimate.
    for(bool blind:{false,true}) {
        array<Result,6> scores;
        array<DiskWork,6> cost{};
        int wf=0,wi=0;
        double worst=-1,angle=blind?-.127:.15;
        V current,corrected,reference;
        array<double,3> worstCode{};
        for(int f=0;f<F;f++)for(int i:blind?array{2,5,15}:array{1,7,12}){
            Stack stack(f,blind?0:2,2);stack.thin=true;
            Input in(stack,i,angle);
            Sweep high(in,false,0);high.quartic=true;
            V truth=high.sweep(16);
            int id=0;
            V original;
            for(int n:{2,4,8})for(bool geometric:{false,true}) {
                Sweep trial(in,false,1e-7);trial.quartic=geometric;
                V value=trial.sweep(n);
                scores[id].add(trial,value,truth,f,i);
                cost[id].evals+=trial.disk.evals;
                cost[id].visits+=trial.disk.visits;
                cost[id].solves+=trial.disk.solves;
                if(!geometric)original=value;
                else{
                    double miss=sqrt(length2(code(original)-code(truth))/3);
                    worstCode[n==2?0:n==4?1:2]=max(worstCode[n==2?0:n==4?1:2],miss);
                    if(n==4&&miss>worst){
                        worst=miss;current=original;corrected=value;
                        reference=truth;wf=f;wi=i;
                    }
                }
                ++id;
            }
        }
        cout<<"blind "<<blind<<" worstFrame "<<wf<<" site "<<wi<<" originalPeak "<<worst<<endl;
        Stack stack(wf,blind?0:2,2);stack.thin=true;
        Input in(stack,wi,angle);
        Counters c;
        V x=direct(in,16381,c),y=direct(in,65537,c);
        auto error=[&](V v){return sqrt(length2(code(v)-code(y))/3);};
        cout<<"vs65537: delta16381 "<<error(x)<<" original4 "<<error(current)
            <<" corrected4 "<<error(corrected)<<" corrected16 "<<error(reference)<<" visits "<<c.nodes<<"\n";
        for(int i=0;i<6;i++) {
            scores[i].print(array<string,6>{"old2","disk2","old4","disk4","old8","disk8"}[i]);
            auto d=cost[i];
            if(i%2)cout<<" disks "<<d.visits<<" solves "<<d.solves<<" polyEvals "<<d.evals<<"\n";
        }
    }
    return 0;
}
