// Integrate the *integer layer count* over the emitter by summing signed
// changes of a horizontal-then-vertical visibility query. This does not
// multiply mean transmittances and call the result an occlusion integral.
struct Mean {
    double n=0;
    int step=0,root=0;
};
Mean average(const Scene& m,const Indexed& topo,const Profile& profile,V p,
             bool omit=false){
    Mean out{double(profile.root),0,profile.root};
    for(auto mark:profile.edges) {
        auto e=topo.edges[mark.id];
        V a=(project(p,m.v[e.a])-corner)/(2*sizeL);
        V b=(project(p,m.v[e.b])-corner)/(2*sizeL);
        double w=mark.jump;
        out.step=gcd(out.step,abs(mark.jump));
        if(!omit&&(a.y<=0)!=(b.y<=0)) {
            double x=a.x+(b.x-a.x)*(-a.y/(b.y-a.y));
            if(x>=0&&x<1)out.n+=(a.y<b.y?-w:w)*(1-x);
        }
        // Signed area above a clipped segment = dx times mean height to top.
        double l=0,h=1;
        for(int k:{0,1}){
            double v=axis(a,k),d=axis(b-a,k);
            if(!d)continue; // bin already tested intersection with the square
            double x=-v/d,y=(1-v)/d;
            l=max(l,min(x,y));h=min(h,max(x,y));
        }
        if(l<h)out.n+=w*(b.x-a.x)*(h-l)*(1-a.y-(b.y-a.y)*(l+h)*.5);
    }
    if(!omit)assert(out.n>=-1e-8);
    out.n=max(0.,out.n);
    return out;
}
constexpr int sites=64,repeats=16,layers=8;
constexpr int rough=4181,fine=17711,total=rough+fine;
int probe(int i){return (397*i+53)%S;}
V lattice(int i){
    bool coarse=i<rough;
    if(!coarse)i-=rough;
    int n=coarse?rough:fine,stride=coarse?2584:10946;
    return corner+V{2*sizeL*(i+(coarse?.17:.69))/n,
        2*sizeL*((i*stride)%n+(coarse?.81:.39))/n,0};
}
struct Trial {
    array<double,total> dense;
    array<Mean,layers> mean;
    array<double,layers> opacity;
    array<array<array<int,16>,layers>,repeats> small;
    array<array<Hits,layers>,repeats> big;
    Trial(){dense.fill(1);}
    // Linearize each draw's transfer between attainable counts on either
    // side of its mean. Product derivative, not a fit to the evaluated rays.
    struct Control {double t;array<double,layers> dt;};
    Control linearize()const{
        Control c{1,{}};
        for(int d=0;d<layers;d++){
            auto [mu,step,root]=mean[d];
            double beta=1-opacity[d],t=pow(beta,root),s=0;
            if(step) {
                int low=root%step;
                low+=max(0,int(floor((mu-low)/step)))*step;
                s=pow(beta,low)*(pow(beta,step)-1)/step;
                t=pow(beta,low)+s*(mu-low);
            }
            assert(t>=0&&t<=1+1e-8);
            for(int j=0;j<d;j++)c.dt[j]*=t;
            c.dt[d]=c.t*s;
            c.t*=t;
        }
        return c;
    }
};
struct Score {
    double sum=0,mse=0,temp=0;
    int n=0,nt=0,negative=0;
    vector<double> errors;
    V prev[sites][repeats]{};
    void add(V v,V truth,int f,int j,int rep=0) {
        auto packed=[](V x){return each(Film{x,1}.code(),[](double t){return floor(t+.5);});};
        assert(isfinite(length2(v)));
        V e=packed(v)-packed(truth);
        ++n;negative+=min({v.x,v.y,v.z})<0;
        sum+=length2(v-truth)/3;mse+=length2(e)/3;
        errors.push_back(sqrt(length2(e)/3));
        if(f){++nt;temp+=length2(e-prev[j][rep])/3;}
        prev[j][rep]=e;
    }
    void print(string label){
        sort(errors.begin(),errors.end());
        cout<<label<<" "<<sqrt(sum/n)<<" "<<sqrt(mse/n)<<" "<<errors[ceil(n*.99)-1]
            <<" "<<errors.back()<<" "<<sqrt(temp/nt)<<" "<<negative<<"\n";
    }
};
int quality(bool omit){
    auto draws=model::scene();
    auto trial=make_unique<array<Trial,sites*poses>>();
    Work overhead,s16,s64;
    long open=0,wide=0,changing=0,compound=0,edges=0;
    for(int d=0;d<layers;d++) {
        auto& draw=draws[d];
        Indexed topo(draw.mesh,overhead);
        int count=draw.kind==model::Motion::Static?1:poses;
        for(int k=0;k<count;k++) {
            Scene scene(draw,(49+k)/60.,overhead);
            array<Profile,S> active;
            bin(scene,topo,active,overhead,true);
            for(int j=0;j<sites;j++) {
                int index=probe(j);
                V p=ground(index);
                auto& prof=active[index];
                auto mean=average(scene,topo,prof,p,omit);
                if(omit&&!prof.edges.empty()) {
                    auto expected=average(scene,topo,prof,p);
                    if(abs(mean.n-expected.n)>1e-7) {
                        // Check which value agrees with an independent dense ray count.
                        double reference=0;
                        for(int i=rough;i<total;i++)reference+=scene.layers(p,lattice(i),overhead.pointBox,overhead.pointTri);
                        reference/=fine;
                        if(abs(reference-mean.n)>.01&&abs(reference-expected.n)<.002){
                            cerr<<"FAIL missing perimeter crossings, got "<<mean.n<<" rays "<<reference<<"\n";
                            return 1;
                        }
                    }
                }
                edges+=prof.edges.size();
                array<array<int,16>,repeats> small;
                array<Hits,repeats> big;
                for(int r=0;r<repeats;r++){
                    array<V,16> x;array<V,K> y;
                    for(int i=0;i<16;i++)x[i]=light(index,i,2+r,16);
                    for(int i=0;i<K;i++)y[i]=light(index,i,2+r,K);
                    small[r]=lookup(scene,topo,prof,p,x,s16,false);
                    big[r]=lookup(scene,topo,prof,p,y,s64,false);
                }
                array<double,total> attenuation;
                double avg=0;
                for(int i=0;i<total;i++) {
                    int n=scene.layers(p,lattice(i),overhead.pointBox,overhead.pointTri);
                    if(i>=rough)avg+=n;
                    attenuation[i]=pow(1.-draw.opacity,n);
                }
                if(!omit&&abs(avg/fine-mean.n)>.004) {
                    cerr<<"FAIL layer mean "<<d<<" "<<k<<" "<<index<<" expected near "
                        <<avg/fine<<" got "<<mean.n<<"\n";return 1;
                }
                for(int f=k;f<(count==1?poses:k+1);f++) {
                    auto& t=(*trial)[f*sites+j];
                    for(int i=0;i<total;i++)t.dense[i]*=attenuation[i];
                    t.opacity[d]=draw.opacity;t.mean[d]=mean;
                    for(int r=0;r<repeats;r++){t.small[r][d]=small[r];t.big[r][d]=big[r];}
                }
            }
        }
    }
    array<Score,6> scores;
    double area=4*sizeL*sizeL*8;
    for(int f=0;f<poses;f++)for(int j=0;j<sites;j++){
        auto& t=(*trial)[f*sites+j];
        int n=0;
        for(auto s:t.mean){n+=s.step!=0;wide+=s.step>1;open+=s.n==0;}
        changing+=n>0;compound+=n>1;
        int index=probe(j);
        auto eye=model::camera_eye((49+f)/60.);
        V p=ground(index);
        Site s{p,unit(V{eye.x,eye.y,eye.z}-p),{.18,.18,.18},.81};
        V ref,check;
        for(int i=0;i<total;i++) {
            V v=s.density(lattice(i)-p)*(t.dense[i]*area);
            if(i<rough)check=check+v/rough;else ref=ref+v/fine;
        }
        scores[0].add(check,ref,f,j);
        auto fit=t.linearize();
        V center=s.density(V{lx,ly,H}-p)*area;
        scores[1].add(center*fit.t,ref,f,j);
        auto evaluate=[&](const auto& hits,int rep,int arm) {
            int n=hits[0].size();
            V sum;double residual=0;
            for(int i=0;i<n;i++){
                double transmission=1;
                for(int d=0;d<layers;d++){
                    int k=hits[d][i];assert(k>=0);
                    for(int a=0;a<k;a++)transmission*=1-t.opacity[d];
                    residual+=fit.dt[d]*(t.mean[d].n-k);
                }
                sum=sum+s.density(light(index,i,2+rep,n)-p)*(area*transmission/n);
            }
            scores[arm].add(sum,ref,f,j,rep);
            scores[arm+1].add(sum+center*(residual/n),ref,f,j,rep);
        };
        for(int r=0;r<repeats;r++){
            evaluate(t.small[r],r,2);evaluate(t.big[r],r,4);
        }
    }
    cout<<"sites "<<sites*poses<<" varying "<<changing<<" compound "<<compound<<" openLayers "<<open
        <<" stepAboveOne "<<wide<<" segments "<<edges<<" refs "<<overhead.pointBox<<" "<<overhead.pointTri<<"\n";
    cout<<"tests16 "<<s16.tests<<" tests64 "<<s64.tests<<" bottom "<<s16.bottom
        <<" samples "<<s16.samples<<" "<<s64.samples<<"\n";
    cout<<fixed<<setprecision(8)<<"method linearRMS codeRMS code99 codeMax adjacentRMS negatives\n";
    for(int i=0;i<6;i++)scores[i].print(array<string,6>{"refDelta","noPoints","point16","control16","point64","control64"}[i]);
    return 0;
}
