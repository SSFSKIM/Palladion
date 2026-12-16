// Rerender with a moved screen as well as a relit material and changed view.
// Charge the *washer* aperture once; never carry a screen result across edits.
bool winding(const Boundary& e,V p) {
    int n=0;
    for(auto [a,b]:e) {
        if((a.x>p.x)==(b.x>p.x))continue;
        double y=a.y+(b.y-a.y)*((p.x-a.x)/(b.x-a.x));
        if(y<p.y)n+=a.x<b.x?1:-1;
    }
    assert(n==0||n==1);
    return n==1;
}
int revision(bool omit,bool oblique=false,bool reduced=false) {
    Cache history[frames][N];
    array<Stat,9> work;
    long payload=0,verified=0,comparisons=0;
    Survey setup,cold,point,fast,highWork;
    Stat screenTests;
    for(int edit:{0,1}) {
        skew::Stats corrected;
        single::Compare precision;
        int shift=edit*9;
        bool prev[N]{};
        int seen=0,hits=0,missFrames=0,reveal=0;
        array<Scores,6> scores;
        for(int f=0;f<frames;f++) {
            Mesh m=frame(f,false),world=frame(f,true,shift);
            Meter s0;
            Patch patch(m,receiver(0),receiver(N-1),s0);
            bool publish=false;
            for(int i=0;i<N;i++) {
                double t=f/(frames-1.);
                V p=receiver(i),eye{(edit?5.6:4.48)+.16*t,-.22+.42*t,H};
                V hue=edit?V{.61,.96,1.82}:V{1.4,1.08,.87};
                Site site{p,unit(eye-p),edit?V{.10,.16,.27}:V{.016,.024,.038},edit?.065:.024};
                Cost c;
                bool alive=!world.blocked(p,eye-p,c);
                bool kept=prev[i]&&alive,fresh=f&&!prev[i]&&alive;
                prev[i]=alive;
                if(!alive)continue;
                ++seen;reveal+=fresh;
                auto& old=history[f][i].piece;
                Meter discover;
                auto cells=solve(patch,p,discover);
                bool hit=old.has_value();
                if(hit)++hits;
                else {cold.add(discover);publish=true;}
                if(!edit){old=cells;payload+=cells.size()*sizeof(Trap);}
                Bars a(f+shift,0,p),b(f+shift,1,p);
                auto resolve=[&](const vector<Trap>& cells,CountEdges& e){
                    auto x=a.clip(contour(cells,e),e);
                    return omit?x:b.clip(x,e);
                };
                CountEdges e;
                auto outline=resolve(old?*old:cells,e);
                auto answer=integrate(outline,site,e);
                if(hit) {
                    CountEdges audit;
                    auto z=integrate(resolve(cells,audit),site,audit);
                    assert(same(z.flux,answer.flux)&&same(z.centroid,answer.centroid)&&same(z.linear,answer.linear));
                    assert(same(packed(lit(z.linear,hue)),packed(lit(answer.linear,hue))));
                    ++verified;
                }
                double area=0;
                for(auto edge:outline)area+=.5*cross(edge.a,edge.b).z;
                assert(area>=-1e-9&&area<=sq(2*R)+1e-9);
                for(int k=0;k<2048;k++) {
                    V l{R*(2*rand01(2*k+4096*i)-1),R*(2*rand01(2*k+1+4096*i)-1),H};
                    bool open=!world.blocked(p,l-p,c);
                    if(open!=winding(outline,l)) {
                        cerr<<"FAIL outline vs ray f="<<f<<" i="<<i<<" k="<<k<<"\n";
                        return 1;
                    }
                    assert(open==(!a.blocked(l)&&!b.blocked(l)&&!m.blocked(p,l-p,c)));
                    ++comparisons;
                }
                int j=0;
                for(auto x:{e.vertical,e.visits,e.slots,e.crossings,e.compares,e.out,2*e.out,e.brdf,e.peak})
                    work[j++].add(x);
                V ref=lit(reference(world,site,8192),hue);
                if(reduced) {
                    precision.add(old?*old:cells,cells,[&](const vector<Trap>& t){
                        CountEdges tmp;return resolve(t,tmp);
                    },site,hue,ref,i,kept,fresh,hit,!edit);
                    continue;
                }
                if(oblique) {
                    corrected.add(outline,site,hue,ref,i,kept,fresh);
                    continue;
                }
                auto record=[&](int k,V value,int r=0){
                    scores[k].record(lit(value,hue),ref,i,r,kept,fresh);
                };
                record(0,reference(world,site,4096));
                record(1,answer.flux);record(2,answer.centroid);record(3,answer.linear);
                for(int r=0;r<reps;r++) {
                    Meter cost;
                    unsigned seed=4*(i*reps+r);
                    auto rgb=sample(world,site,nullptr,64,seed,cost,false);
                    record(4,rgb,r);
                    point.add(cost);
                    int tests=0;
                    auto screen=[&](V l){
                        ++tests;
                        if(a.blocked(l))return true;
                        ++tests;
                        return b.blocked(l);
                    };
                    Meter accel,high;
                    assert(same(rgb,sample(m,site,nullptr,64,seed,accel,false,screen)));
                    fast.add(accel);screenTests.add(tests);
                    record(5,sample(m,site,nullptr,1024,seed,high,false,screen),r);
                    highWork.add(high);
                }
            }
            if(publish){setup.add(s0);++missFrames;}
        }
        cout<<"edit "<<edit<<" seen "<<seen<<" newly_visible "<<reveal<<" hits "<<hits
            <<" setup_frames "<<missFrames<<"\n";
        if(reduced){precision.print("screen");continue;}
        if(oblique){corrected.print("screen");continue;}
        cout<<"method linearRMS codeRMS code99 codeMax adjErrRMS revealRMS negativeFrac\n";
        for(int k=0;k<6;k++)scores[k].print(array<string,6>{
            "refDelta","flux","centroid","affine","point64","point1024"}[k]);
        cout<<flush;
    }
    if(oblique||reduced)return 0;
    cout<<"ray_checks "<<comparisons<<" hit_checks "<<verified<<" retained "<<payload
        <<" directory "<<sizeof(history)<<"\n";
    cout<<setprecision(2)<<"seamEnds visits slots crossings compares out angles allBrdf scratchB (mean/p99)\n";
    for(auto& s:work)cout<<" "<<s.avg()<<"/"<<s.pct(.99);
    cout<<"\nmean/p99 candidates varying projected pairs slabs lineVisits compares cells tests atan brdf boxes tris scratchB faces inserts keyCmp unculled\n";
    setup.print("setup");cold.print("miss");point.print("point64");
    fast.print("fast64");highWork.print("fast1024");
    cout<<"fast64 family tests "<<screenTests.avg()<<"/"<<screenTests.pct(.99)<<"\n";
    return 0;
}
