#pragma once
// Include after 2026-12-17-shot-ggx/world.h. 320-wide mesh-only witnesses.
// No imported axis guard, silhouette edges or assumptions about their IDs.
namespace ballLight {
using Point=std::array<double,2>;
constexpr Point lanes[]={{.375,.125},{.875,.375},{.125,.625},{.625,.875}};
constexpr V up{0,0,1};
inline void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Bill {
    long fixedTests=0,fixedShades=0,boxes=0,triangles=0,topLights=0,floorLights=0;
    long poses=0,faces=0,clips=0,fans=0,highLights=0,lowLights=0;
    double minNV=1,maxNV=-1,minNL=1,maxNL=-1;
    void print()const{
        cout<<"fixed tests="<<fixedTests<<" shades="<<fixedShades<<" centroid boxes="<<boxes
            <<" tri="<<triangles<<" sphereLights="<<topLights<<" floorLights="<<floorLights<<"\n";
        cout<<"clip poses="<<poses<<" faces="<<faces<<" clips="<<clips<<" fans="<<fans
            <<" highLights="<<highLights<<" lowLights="<<lowLights
            <<" sampledNV="<<minNV<<","<<maxNV<<" sampledNL="<<minNL<<","<<maxNL<<"\n";
    }
};
inline V display(V s){
    require(isfinite(dot2(s)),"nonfinite ball light");
    return Film{s,1}.code();
}
inline void rgb(const char* label,V a){
    cout<<" "<<label<<"="<<a.x<<","<<a.y<<","<<a.z;
}
inline void report(const char* label,V light,V truth){
    V a=display(light),d=a-display(truth);
    cout<<label;rgb("rgb",a);rgb("signed",d);
    cout<<" peak="<<peak(d)<<" bytes="<<int(floor(a.x+.5))<<","<<int(floor(a.y+.5))
        <<","<<int(floor(a.z+.5))<<"\n";
}

struct Fixed {
    V rgb{};
    double fraction=0,nv1=-1,nl1=-2;
};
inline Fixed fixed(const Camera& c,int x,int y,Bill& work){
    vector<Face> candidates;
    Stack hits;
    Fixed out;
    c.collect(x,y,candidates);
    for(int k=0;k<4;k++){
        V ray=c.ray(x+lanes[k][0],y+lanes[k][1]);
        stackAt(candidates,ray,true,hits);
        work.fixedTests+=candidates.size();
        require(!hits.empty()&&(hits.front().draw==1||hits.front().draw==5),
                "other foreground on admitted ray");
        auto& h=hits.front();
        V v=normalize(ray)*(-1);
        const auto& mat=candidates[h.at].draw->m;
        require(mat.opacity==1,"nonopaque witness");
        out.rgb=out.rgb+shade(mat,h.normal,v).total()*.25;
        ++work.fixedShades;
        if(h.draw==5){
            out.fraction+=.25;
            if(k==1){out.nv1=dot(h.normal,v);out.nl1=dot(h.normal,sun);}
        }
    }
    return out;
}
// An actual full-scene refusal, never an isolated colour at this pixel.
inline void negative(const World& world,int f,int x,int y){
    Camera c(world,320,f);
    vector<Face> candidates;
    Stack hits;
    c.collect(x,y,candidates);
    bool found=false;
    for(int k:{2,3,0,1}){
        V r=c.ray(x+lanes[k][0],y+lanes[k][1]);
        stackAt(candidates,r,true,hits);
        double wave=0,ball=0;
        for(auto& hit:hits){
            if(!wave&&hit.draw==6)wave=hit.z;
            if(!ball&&hit.draw==5)ball=hit.z;
        }
        if(wave>0&&wave<ball){
            V p=c.eye+r*wave;
            require(c.eye.y>3&&r.y<0&&p.y<=3+1e-8,"wave domain");
            double entry=(3-c.eye.y)/r.y;
            cout<<"sphere decline "<<f<<":"<<x<<","<<y<<" lane="<<k
                <<" depthAtY3="<<entry<<" zAtY3="<<c.eye.z+entry*r.z
                <<" waveDepth="<<wave<<" waveY="<<p.y<<" ballDepth="<<ball
                <<" nearest="<<hits.front().draw<<"\n";
            found=true;break;
        }
    }
    require(found,"lost wave before sphere");
}

// Candidate: closest front triangle at the area centroid, using only the
// original sphere's object-space BVH. The floor can be shaded virtually.
inline bool normalAt(const Pose& pose,V ray,V& normal,Bill& work){
    V o=pose.local(pose.origin*(-1)),d=pose.local(ray);
    const auto& draw=*pose.d;
    double best=100;
    auto visit=[&](auto&& self,int i)->void{
        const auto& box=draw.boxes[i];++work.boxes;
        double lo=.1,hi=best;
        auto slab=[&](double a,double b,double p,double v){
            a-=1e-10;b+=1e-10;
            if(abs(v)<1e-15)return p>=a&&p<=b;
            double l=(a-p)/v,h=(b-p)/v;
            if(l>h)swap(l,h);
            lo=max(lo,l);hi=min(hi,h);return lo<=hi;
        };
        if(!slab(box.lo.x,box.hi.x,o.x,d.x)||!slab(box.lo.y,box.hi.y,o.y,d.y)
           ||!slab(box.lo.z,box.hi.z,o.z,d.z))return;
        if(box.right){self(self,i+1);self(self,box.right);return;}
        for(int k=box.begin;k<box.end;k++){
            ++work.triangles;
            Face face(pose,draw.faces[k]);
            if(!face.front)continue;
            V n;
            double z=face.direct(ray,n);
            if(z>=.1&&z<best){best=z;normal=n;}
        }
    };
    visit(visit,0);
    return best<100;
}
inline bool estimate(const Camera& c,int x,int y,double a,Point center,V& out,Bill& work){
    if(!(a>=-1e-10&&a<=1+1e-10))return false;
    a=clamp(a,0.,1.);
    if(a<1e-12)a=0;
    if(a>1-1e-12)a=1;
    auto in=[](double v){return v>=-1e-6&&v<=1+1e-6;};
    out={};
    if(a>0){
        if(!in(center[0])||!in(center[1]))return false;
        V ray=c.ray(x+center[0],y+center[1]),n;
        if(!normalAt(c.poses[4],ray,n,work))return false;
        out=shade(c.poses[4].d->m,n,normalize(ray)*(-1)).total()*a;
        ++work.topLights;
    }
    if(a<1){
        double sx=a?(.5-a*center[0])/(1-a):.5;
        double sy=a?(.5-a*center[1])/(1-a):.5;
        if(!in(sx)||!in(sy))return false;
        V v=normalize(c.ray(x+sx,y+sy))*(-1);
        out=out+shade(c.poses[0].d->m,up,v).total()*(1-a);
        ++work.floorLights;
    }
    return true;
}

// Reference: project and clip every front triangle independently of the
// candidate and of its centroid lookup. Affinely interpolate normal/depth
// in screen coordinates; the reciprocal-depth denominator cancels on
// normalization. No assumption of persistent ownership across poses.
struct Node {
    double x,y;
    V n;
    Node operator+(Node b)const{return {x+b.x,y+b.y,n+b.n};}
    Node operator*(double k)const{return {x*k,y*k,n*k};}
};
struct Polygon {
    Node p[12];
    int size=0;
    void push(Node a){require(size<12,"clip overflow");p[size++]=a;}
    template<class F> void clip(const Polygon& src,F distance){
        size=0;
        if(!src.size)return;
        Node a=src.p[src.size-1];
        double da=distance(a);
        for(int i=0;i<src.size;i++){
            Node b=src.p[i];
            double db=distance(b);
            if((da<0)!=(db<0)){
                double t=da/(da-db);
                push(a*(1-t)+b*t);
            }
            if(db>=0)push(b);
            a=b;da=db;
        }
    }
};
struct Reference {
    const Camera& c;
    int x,y;
    Bill& work;
    V high{},low{};
    double area=0,mx=0,my=0;
    V difference(Node p,long& count)const{
        V v=normalize(c.ray(x+p.x,y+p.y))*(-1),n=normalize(p.n);
        work.minNV=min(work.minNV,dot(n,v));work.maxNV=max(work.maxNV,dot(n,v));
        work.minNL=min(work.minNL,dot(n,sun));work.maxNL=max(work.maxNL,dot(n,sun));
        count+=2;
        return shade(c.poses[4].d->m,n,v).total()-shade(c.poses[0].d->m,up,v).total();
    }
    V mean(Node a,Node b,Node d,int level,long& count)const{
        if(level==0){
            Node center=(a+b+d)*(1./3);
            return (difference((a+center)*.5,count)+difference((b+center)*.5,count)
                    +difference((d+center)*.5,count))*(1./3);
        }
        Node e=(a+b)*.5,g=(b+d)*.5,h=(d+a)*.5;
        return (mean(a,e,h,level-1,count)+mean(e,b,g,level-1,count)
                +mean(h,g,d,level-1,count)+mean(e,g,h,level-1,count))*.25;
    }
    void integrate(){
        ++work.poses;
        // Start with the entire floor, then replace the covered light at
        // exactly the same quadrature directions on each clipped piece.
        constexpr double r=.288675134594812882;
        for(double u:{.5-r,.5+r})for(double v:{.5-r,.5+r})
            high=high+shade(c.poses[0].d->m,up,normalize(c.ray(x+u,y+v))*(-1)).total()*.25;
        low=shade(c.poses[0].d->m,up,normalize(c.ray(x+.5,y+.5))*(-1)).total();
        work.highLights+=4;++work.lowLights;
        auto project=[&](V pos,V n)->Node{
            double z=dot(pos,c.forward);
            require(z>.1&&z<100,"sphere outside clip range");
            return {c.width*.5-x+c.focal*dot(pos,c.right)/z,
                    c.height*.5-y-c.focal*dot(pos,c.up)/z,n/z};
        };
        const Pose& pose=c.poses[4];
        for(auto ids:pose.d->faces){
            ++work.faces;
            Face f(pose,ids);
            if(!f.front)continue;
            Node a=project(f.a,f.n0),b=project(f.b,f.n1),d=project(f.c,f.n2);
            if(max({a.x,b.x,d.x})<=0||min({a.x,b.x,d.x})>=1||
               max({a.y,b.y,d.y})<=0||min({a.y,b.y,d.y})>=1)continue;
            ++work.clips;
            Polygon q,s;
            q.push(a);q.push(b);q.push(d);
            s.clip(q,[](Node z){return z.x;});q.clip(s,[](Node z){return 1-z.x;});
            s.clip(q,[](Node z){return z.y;});q.clip(s,[](Node z){return 1-z.y;});
            for(int i=1;i+1<q.size;i++){
                Node o=q.p[0],v=q.p[i],u=q.p[i+1];
                double m=.5*abs((v.x-o.x)*(u.y-o.y)-(u.x-o.x)*(v.y-o.y));
                if(m==0)continue;
                ++work.fans;
                area+=m;mx+=m*(o.x+v.x+u.x)/3;my+=m*(o.y+v.y+u.y)/3;
                high=high+mean(o,v,u,2,work.highLights)*m;
                low=low+mean(o,v,u,1,work.lowLights)*m;
            }
        }
        require(area>=0&&area<=1+1e-8,"multiple covering or broken sphere projection");
    }
};
inline void study(const World& world,int frame,int x,int y,bool admitted,
                  const std::array<double,8>& area,const std::array<Point,8>& centroid){
    require(world.draws.size()==13&&world.draws[4].faces.size()==9024,"sphere mesh pin");
    if(!admitted){
        require(frame==31&&x==190&&y==122,"unexpected sphere refusal");
        negative(world,frame,x,y);
        return;
    }
    require(frame==32&&((y==138&&(x==173||x==174))||(x==181&&y==148)),
            "unexpected radiometry witness");
    Bill bill;
    V baseline{},region{},spatial{},coarse{},truth{},lower{};
    double observed=0,sparse=0,clipMass=0,goal=0,areaGap=0,momentGap=0;
    int declined=0;
    for(int j=0;j<8;j++){
        Camera cam(world,320,frame+j/15.);
        double w=(j?2.:1.)/15;
        auto four=fixed(cam,x,y,bill);
        V result;
        bool ok=estimate(cam,x,y,area[j],centroid[j],result,bill);
        if(!ok){++declined;result=four.rgb;}
        baseline=baseline+four.rgb*w;
        region=region+result*w;
        observed+=four.fraction*w;sparse+=area[j]*w;
        // Freeze the candidate before any triangle integration.
        Reference ref{cam,x,y,bill};
        ref.integrate();
        spatial=spatial+ref.high*w;coarse=coarse+ref.low*w;
        clipMass+=ref.area*w;
        areaGap=max(areaGap,abs(area[j]-ref.area));
        if(area[j]>1e-12)momentGap=max({momentGap,abs(area[j]*centroid[j][0]-ref.mx),
                                       abs(area[j]*centroid[j][1]-ref.my)});
        if(j==0||j==7){
            cout<<"sphere pose "<<frame<<":"<<x<<","<<y<<" j="<<j<<" area="<<area[j]
                <<" four="<<four.fraction<<" lane1NV="<<four.nv1<<" lane1NL="<<four.nl1
                <<" regionPeak="<<peak(display(result)-display(ref.high))<<"\n";
        }
    }
    require(areaGap<1e-8&&momentGap<1e-8,"sphere region disagrees with independent clip");
    for(int j=0;j<192;j++){
        Camera cam(world,320,frame+.5*(j+.5)/192);
        Reference ref{cam,x,y,bill};
        ref.integrate();
        truth=truth+ref.high*(1./192);lower=lower+ref.low*(1./192);goal+=ref.area/192;
    }
    if(x==181&&y==148){
        require(abs(observed-.5)<1e-10&&abs(clipMass-.6455469771)<1e-7&&
                abs(goal-.6449334526)<1e-7,"lost near-dark sphere coverage control");
    }
    cout<<"sphere light "<<frame<<":"<<x<<","<<y<<" laneMass="<<observed
        <<" sparseMass="<<sparse<<" clipMass="<<clipMass<<" M192Mass="<<goal
        <<" maxAreaDelta="<<areaGap<<" maxMomentDelta="<<momentGap
        <<" fixedFallbacks="<<declined<<"\n";
    report("M192",truth,truth);report("fixed",baseline,truth);
    report("region",region,truth);report("clipR15",spatial,truth);
    cout<<"sameClock fixed="<<peak(display(baseline)-display(spatial))
        <<" region="<<peak(display(region)-display(spatial))
        <<" sensitivityR15="<<peak(display(coarse)-display(spatial))
        <<" sensitivityM192="<<peak(display(lower)-display(truth))<<"\n";
    bill.print();
}
} // namespace ballLight
