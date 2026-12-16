// Numerical controls: omissions must fail for visibility, flux or residuals.
int checks(string omit) {
    auto expect=[](bool good,string what) {
        if(!good) throw runtime_error("FAIL "+what);
    };
    Mesh m;
    // Opposite facing overlapping rectangles as viewed from the receiver.
    // Bottom half, left half and a very thin vertical stripe in the upper right.
    m.quad({-2,-2,H/2},{4,0,0},{0,2,0});
    m.quad({-1,-1,H/4},{0,2,0},{1,0,0});
    m.quad({.25,-1,H/2},{.00005,0,0},{0,2,0});
    m.finish();
    Meter w;
    Patch p(m,{},{},w);
    auto t=solve(p,{},w,omit=="winding");
    double area=0;
    for(auto r:t) area+=r.area();
    cout<<setprecision(14)<<"open area "<<area<<" expected "<<R*(R-.0001)<<endl;
    expect(abs(area-R*(R-.0001))<1e-11,"winding: overlap, reverse facing or thin gap");
    // Integral of a unit peak (1+x²+y²)^-2 on [-1,1]^2 from its four equal edges.
    Trap box{-1,1,-1,-1,1,1};
    double got=kernel(box,{},1.,{},omit=="flux");
    expect(abs(got-2*sqrt(2.)*atan(1/sqrt(2.)))<1e-12,"edge flux");
    int classified=0;
    Cost c;
    for(bool screen:{false,true}) for(int f:{0,5,11}) {
        auto world=frame(f,screen);
        Patch patch(world,receiver(0),receiver(N-1),w);
        for(int i=0;i<N;i++) {
            V x=receiver(i);
            auto traps=solve(patch,x,w);
            for(int j=0;j<1024;j++) {
                V l{R*(2*rand01(2*j+4000*i)-1),R*(2*rand01(2*j+1+4000*i)-1),H};
                int count=0;
                for(auto r:traps) count+=r.inside(l);
                expect(count==!world.blocked(x,l-x,c),"triangle ray vs winding");
                classified++;
            }
        }
    }
    // A deliberately poor approximation still must integrate to the true result.
    Site s{{},unit({.41,.16,1}),{.15,.12,.10},.13};
    vector<Trap> open{{-R,R,-R,-R,R,R}};
    Mesh clear;
    auto truth=reference(clear,s,256);
    auto approx=proxy(open,s,w);
    auto correction=sample(clear,s,&open,65536,181,w,true);
    auto corrected=approx+(omit=="residual"?V{}:correction);
    cout<<"proxy err "<<norm(approx-truth)<<" corrected "<<norm(corrected-truth)<<endl;
    expect(norm(corrected-truth)<2e-5,"residual failed to remove bias");
    cout<<"PASS "<<classified<<" point classifications; overlap, flux, residual\n";
    return 0;
}
