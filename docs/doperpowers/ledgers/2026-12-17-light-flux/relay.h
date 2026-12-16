#pragma once
// One ideal mirror relay. Ceiling at M and lamp at Z facing the ceiling.
// Compute only the one-reflection contribution, no direct term.
namespace relay {
constexpr double M=3.3,Z=2*M-H;
struct Rect {
    double left,right,low,high;
    bool has(V q)const{return q.x>=left&&q.x<=right&&q.y>=low&&q.y<=high;}
    bool empty()const{return left>=right||low>=high;}
    Rect intersect(Rect r)const{
        return {max(left,r.left),min(right,r.right),max(low,r.low),min(high,r.high)};
    }
};
struct Card {
    V o,n,t;
    double w,h;
    Card(double x,double y,double z,double a,double w,double h):
        o{x,y,z},n{cos(a),sin(a),0},t{-sin(a),cos(a),0},w(w),h(h){}
    bool blocks(V a,V b) const {
        if((o.z-a.z)*(o.z-b.z)>=0)return false;
        auto d=a+(b-a)*((o.z-a.z)/(b.z-a.z))-o;
        return abs(dot(n,d))<=w&&abs(dot(t,d))<=h;
    }
};
struct Physical {
    vector<Card> cards;
    Rect mirror,lamp;
    V eye;
    Physical(int f,int edit) {
        double r=f/(frames-1.);
        double a=1.36-.74*r,b=.16*sin(5*r);
        mirror={a-.58,a+.58,b-.5,b+.5};
        double x=(edit?-.41:-.04)-(edit?.96:.31)*r;
        double y=(edit?.13:-.16)+.16*r;
        lamp={x-.72,x+.72,y-.67,y+.67};
        eye={4.12+.25*edit+.2*r,-.26+.31*r,2.78};
        // One below the lamp, one near the fold affecting both legs, two
        // over the lamp. All finite: rays can go around their end caps.
        cards.emplace_back(1.97-.14*r,.18,.83,.17+.52*r,.048,.62);
        cards.emplace_back(1.23-.53*r,-.19+.31*r,3.07,1.08-.19*r,.041,.55);
        cards.emplace_back(.25-.93*r,-.32+.38*r,1.87,.82+.4*r,.062,.44);
        cards.emplace_back(.10-.72*r,.52-.25*r,2.16,.27-.32*r,.035,.67);
        cards.emplace_back(2.52+.80*r,-.14,.49,.15,.078,.62);
    }
    V bounce(V p,V q)const{
        // Similar triangles, using actual distances on both legs.
        return p+(V{q.x,q.y,H}-p)*(M/(M+M-Z));
    }
    bool seen(V p) const {
        for(auto c:cards)if(c.blocks(p,eye))return false;
        return true;
    }
    int test(V p,V q,long& tests)const{
        V m=bounce(p,q);q.z=Z;
        if(!mirror.has(m))return 1;
        for(auto c:cards){++tests;if(c.blocks(p,m))return 2;}
        for(auto c:cards)if(c.o.z>Z){++tests;if(c.blocks(m,q))return 3;}
        return 0;
    }
    Rect window(V p) const {
        double r=H/M;
        return lamp.intersect({p.x+(mirror.left-p.x)*r,p.x+(mirror.right-p.x)*r,
                               p.y+(mirror.low-p.y)*r,p.y+(mirror.high-p.y)*r});
    }
    Mesh unfold(V offset,bool omit=false) const {
        Mesh m;
        for(auto c:cards) {
            auto a=c.n*c.w,b=c.t*c.h;
            V v=c.o-a-b-offset;
            m.quad(v,a*2,b*2);
            if(c.o.z>Z&&!omit) {
                v.z=2*M-c.o.z;
                m.quad(v,a*2,b*2);
            }
        }
        // No BVH or ordering work for these triangles; only Patch reads them.
        return m;
    }
};
vector<Trap> cropLight(const vector<Trap>& cells,Rect w,V shift,long& splits) {
    vector<Trap> out;
    if(w.empty())return out;
    for(auto r:cells) {
        double x=r.a+shift.x,y=r.b+shift.x;
        double a=max(w.left,x),b=min(w.right,y);
        if(a>=b)continue;
        double lo=r.la+shift.y,hi=r.ha+shift.y;
        double kl=(r.lb-r.la)/(r.b-r.a),kh=(r.hb-r.ha)/(r.b-r.a);
        vector<double> cut{a,b};
        for(double z:{w.low,w.high})for(auto [v,k]:{pair{lo,kl},pair{hi,kh}}) {
            if(k==0)continue;
            double u=x+(z-v)/k;
            if(a<u&&u<b)cut.push_back(u);
        }
        sort(cut.begin(),cut.end());
        auto top=[&](double u){return min(w.high,hi+(u-x)*kh);};
        auto bottom=[&](double u){return max(w.low,lo+(u-x)*kl);};
        for(size_t i=1;i<cut.size();i++){
            ++splits;
            double l=cut[i-1],h=cut[i],u=(l+h)/2;
            if(l<h&&bottom(u)<top(u))out.push_back({l,h,bottom(l),bottom(h),top(l),top(h)});
        }
    }
    return out;
}
// Independent physical oracle. At fixed emitter coordinate, each signed
// card test on either 3-D leg is affine along the other coordinate. Intersect
// directly there, not against an unfolded triangle or the cached outline.
V oracle(const Physical& g,const Site& s,int steps,bool vertical) {
    V sum;
    double start=vertical?g.lamp.left:g.lamp.low,end=vertical?g.lamp.right:g.lamp.high;
    for(int i=0;i<steps;i++){
        double u=start+(i+.5)*(end-start)/steps;
        V q=vertical?V{u,g.lamp.low,Z}:V{g.lamp.left,u,Z};
        V r=vertical?V{u,g.lamp.high,Z}:V{g.lamp.right,u,Z};
        V a=g.bounce(s.p,q),b=g.bounce(s.p,r);
        auto clip=[](Span& t,double x,double y,double lo,double hi) {
            if(x==y){if(x<lo||x>hi)t={1,0};return;}
            double l=(lo-x)/(y-x),h=(hi-x)/(y-x);
            t.first=max(t.first,min(l,h));t.second=min(t.second,max(l,h));
        };
        Span window{0,1};
        clip(window,a.x,b.x,g.mirror.left,g.mirror.right);
        clip(window,a.y,b.y,g.mirror.low,g.mirror.high);
        if(window.first>=window.second)continue;
        vector<Span> cut;
        auto section=[&](Card c,V x,V y){
            Span t=window;
            clip(t,dot(c.n,x-c.o),dot(c.n,y-c.o),-c.w,c.w);
            clip(t,dot(c.t,x-c.o),dot(c.t,y-c.o),-c.h,c.h);
            if(t.first<t.second)cut.push_back(t);
        };
        for(auto c:g.cards){
            double d=c.o.z/M,e=(M-c.o.z)/(M-Z);
            section(c,s.p+(a-s.p)*d,s.p+(b-s.p)*d);
            if(c.o.z>Z)section(c,a+(q-a)*e,b+(r-b)*e);
        }
        sort(cut.begin(),cut.end());
        double pos=window.first,len=sqrt(length2(r-q));
        auto add=[&](double finish){
            if(finish<=pos)return;
            int n=int(ceil((finish-pos)*len/(.5*s.alpha*H)));
            double h=(finish-pos)/(2*n);
            for(int j=0;j<n;j++)for(auto [node,weight]:{
                    pair{.339981043584856,.652145154862546},pair{.861136311594053,.347854845137454}})
                for(int sign:{-1,1}){
                    V l=q+(r-q)*(pos+h*(2*j+1+sign*node));
                    V m=g.bounce(s.p,l),d=m-s.p;
                    // Radiance is constant under ideal specular reflection;
                    // use the incident direction and the total optical distance.
                    double path=sqrt(length2(d))+sqrt(length2(m-l));
                    sum=sum+s.density(unit(d)*path)*(weight*h*len);
                }
        };
        for(auto [l,h]:cut){add(l);pos=max(pos,h);}
        add(window.second);
    }
    return sum*((end-start)/steps);
}

// Strong point control: sample only the exact lamp/mirror intersection;
// half the draws target the moving GGX peak. Test both real segments.
struct Guide {
    Cdf g;
    double lo,hi;
    double at(double u) const{
        double z=g.f(lo)+u*(g.f(hi)-g.f(lo));
        return g.center+g.w*(z-.5)/sqrt(z*(1-z));
    }
    double pdf(double x)const{return g.pdf(x)*(g.f(R)-g.f(-R))/(g.f(hi)-g.f(lo));}
};
V points(const Physical& scene,const Site& s,Rect w,unsigned seed,int n,long& tests,long& shaded) {
    if(w.empty())return {};
    V o=mirror(s),rgb;
    Guide x{{o.x,2*s.alpha*H},w.left,w.right};
    n/=2;
    for(int pass:{0,1})for(int i=0;i<n;i++){
        double u=scramble(i,n,mix(seed+2*pass)),v=scramble(reverseBits(i,n),n,mix(seed+2*pass+1));
        double a=pass?x.at(u):w.left+(w.right-w.left)*u;
        Guide y{{o.y,numbers::pi/4*hypot(x.g.w,a-o.x)},w.low,w.high};
        V l{a,pass?y.at(v):w.low+(w.high-w.low)*v,H};
        if(scene.test(s.p,l,tests))continue;
        ++shaded;
        double pdf=1/((w.right-w.left)*(w.high-w.low))+x.pdf(l.x)*y.pdf(l.y);
        rgb=rgb+s.density(l-s.p)/(n*pdf);
    }
    return rgb;
}
int trial(bool omit,bool oblique=false,bool reduced=false) {
    Cache cache[frames][N];
    Survey setup,cold;
    Stat scan,cuts,angles,tests64,brdf64,tests1024,brdf1024;
    long bytes=0,verified=0;
    long classes[4]{};
    for(int edit:{0,1}){
        skew::Stats corrected;
        single::Compare precision;
        bool prev[N]{};
        int active=0,empty=0,hits=0,escaped=0,miss=0,dis=0,builds=0,falseReuse=0;
        array<Scores,4> score;
        Stat energy,stale;
        for(int f=0;f<frames;f++){
            Physical scene(f,edit);
            optional<Patch> patch[2];
            Meter init[2];
            bool charged[2]{};
            for(int i=0;i<N;i++) {
                V p=receiver(i);
                bool seen=scene.seen(p),kept=prev[i]&&seen,fresh=f&&!prev[i]&&seen;
                prev[i]=seen;
                if(!seen)continue;
                ++active;dis+=fresh;
                assert(p.x+(scene.mirror.left-p.x)*Z/M>scene.lamp.right);
                Rect w=scene.window(p);
                bool outside=!w.empty()&&(w.left<-R||w.right>R||w.low<-R||w.high>R);
                escaped+=outside;
                V shift=outside?V{.5*(scene.lamp.left+scene.lamp.right),.5*(scene.lamp.low+scene.lamp.high),0}:V{};
                auto& slot=cache[f][i].piece;
                bool hit=slot&&!outside&&!w.empty();
                vector<Trap> rebuilt;
                if(!w.empty()) {
                    auto& acc=patch[outside];
                    // Use exactly the same recipe even on hits for the audit.
                    if(!acc)acc.emplace(scene.unfold(shift,omit),receiver(0)-shift,receiver(N-1)-shift,init[outside]);
                    Meter solveCost;
                    rebuilt=solve(*acc,p-shift,solveCost);
                    if(!hit){
                        ++miss;
                        if(!charged[outside]) {
                            setup.add(init[outside]);++builds;charged[outside]=true;
                        }
                        cold.add(solveCost);
                    }else ++hits;
                    if(!edit) {
                        assert(!outside);
                        slot=rebuilt;bytes+=rebuilt.size()*sizeof(Trap);
                    }
                } else ++empty;
                Site s{p,unit(scene.eye-p),edit?V{.071,.13,.21}:V{.019,.03,.046},edit?.038:.024};
                V hue=edit?V{.67,.91,1.64}:V{1.36,1.03,.69};
                long splits=0;
                auto& source=hit?*slot:rebuilt;
                auto clipped=cropLight(source,w,shift,splits);
                Meter flux;
                V rgb=lit(proxy(clipped,s,flux),hue);
                scan.add(source.size());cuts.add(splits);angles.add(flux.angles);
                if(hit) {
                    long q=0;Meter other;
                    V now=lit(proxy(cropLight(rebuilt,w,shift,q),s,other),hue);
                    assert(same(rgb,now)&&same(packed(rgb),packed(now)));
                    ++verified;
                }
                if(outside&&slot) {
                    long q=0;Meter other;
                    V wrong=lit(proxy(cropLight(*slot,w,{},q),s,other),hue);
                    stale.add(norm(packed(rgb)-packed(wrong)));
                    falseReuse+=!same(packed(rgb),packed(wrong));
                }
                for(int j=0;j<1024;j++) {
                    double u=rand01(2*j+4096*i),v=rand01(2*j+1+4096*i);
                    V q{scene.lamp.left+u*(scene.lamp.right-scene.lamp.left),
                        scene.lamp.low+v*(scene.lamp.high-scene.lamp.low),Z};
                    long discard=0;
                    int k=scene.test(p,q,discard);++classes[k];
                    int count=0;
                    for(auto a:clipped)count+=a.inside(q);
                    if(count!=(k==0)){
                        cerr<<"FAIL reflected ray vs aperture f="<<f<<" i="<<i<<" j="<<j
                            <<" status="<<k<<" count="<<count<<"\n";
                        return 1;
                    }
                }
                auto ref=lit(oracle(scene,s,8192,true),hue);
                energy.add(norm(ref));
                if(reduced) {
                    precision.add(source,rebuilt,[&](const vector<Trap>& t){
                        long discarded=0;return skew::quad(cropLight(t,w,shift,discarded));
                    },s,hue,ref,i,kept,fresh,hit,!edit);
                    continue;
                }
                if(oblique) {
                    corrected.add(skew::quad(clipped),s,hue,ref,i,kept,fresh);
                    continue;
                }
                score[0].record(lit(oracle(scene,s,4096,false),hue),ref,i,0,kept,fresh);
                score[1].record(rgb,ref,i,0,kept,fresh);
                for(int j=0;j<reps;j++)for(int n:{64,1024}) {
                    long tests=0,shaded=0;
                    V x=lit(points(scene,s,w,4*(i*reps+j),n,tests,shaded),hue);
                    (n==64?tests64:tests1024).add(tests);
                    (n==64?brdf64:brdf1024).add(shaded);
                    score[n==64?2:3].record(x,ref,i,j,kept,fresh);
                }
            }
        }
        cout<<setprecision(7)<<"edit="<<edit<<" active="<<active<<" reveal="<<dis<<" empty_window="<<empty
            <<" escaped="<<escaped<<" hit="<<hits<<" miss="<<miss<<" builds="<<builds<<" energy="<<energy.rms()<<"\n";
        if(reduced){precision.print("relay");continue;}
        if(oblique){corrected.print("relay");continue;}
        if(!stale.a.empty())cout<<"uncertified changed "<<falseReuse<<"/"<<stale.a.size()<<" RMS "<<stale.rms()<<" max "<<stale.pct(1)<<"\n";
        cout<<"method linearRMS codeRMS code99 codeMax adjErrRMS revealRMS negativeFrac\n";
        for(int j=0;j<4;j++)score[j].print(array<string,4>{"refDelta","flux","point64","point1024"}[j]);
        cout<<flush;
    }
    if(oblique||reduced)return 0;
    cout<<"verified "<<verified<<" payload "<<bytes<<" directory "<<sizeof(cache)<<" physical open/mirror/outbound/return";
    for(auto n:classes)cout<<" "<<n;
    cout<<"\nmean/p99 source splits angles tests64 shaded64 tests1024 shaded1024\n"<<setprecision(2);
    for(auto r:{&scan,&cuts,&angles,&tests64,&brdf64,&tests1024,&brdf1024})cout<<" "<<r->avg()<<"/"<<r->pct(.99);
    cout<<"\nmean/p99 candidates varying projected pairs slabs lineVisits compares cells tests atan brdf boxes tris scratchB faces inserts keyCmp unculled\n";
    setup.print("setup");cold.print("miss");
    return 0;
}
} // namespace relay
