#pragma once
constexpr int width=24,height=16,frames=96;
using Pixel=array<double,4>;
// U8 left on full 30fps grid. Motion in pixels per frame.
// Same trajectory, two relative phases of the very same striped plane.
Ring pose(double t,bool together) {
    double x=5.875+t/8,y=8.125+.625*sin(2*pi*t/24);
    return {x,y,4.625,6,.875,together?x-4.625:.09375-t*.25};
}
struct Metric {
    double sum=0,ss=0,delta=0,peak=0,jump=0,before=0,after=0;
    int n=0,pairs=0,large=0,px=0,py=0,frame=0;
    void add(double e,double prev,bool active,bool adjacent,int x,int y,int f) {
        if(active) {
            n++;sum+=e;ss+=e*e;large+=abs(e)>4;
            if(abs(e)>abs(peak)) {peak=e;px=x;py=y;frame=f;}
        }
        if(adjacent && f) {
            pairs++;double d=e-prev;delta+=d*d;
            if(abs(d)>jump) {jump=abs(d);before=prev;after=e;}
        }
    }
    void print(string label) const {
        cout<<label<<" n="<<n<<" mean="<<sum/n<<" rms="<<sqrt(ss/n)
            <<" over4="<<large<<" peak="<<peak<<" at="<<px<<","<<py<<","<<frame
            <<" pairs="<<pairs<<" adj="<<sqrt(delta/pairs)<<" jump="<<jump
            <<" signed="<<before<<":"<<after<<endl;
    }
};
struct Census {
    int edges=0,m4=0,lostMean=0,fallback=0,wrong=0,dark=0,bright=0,denseN=0;
    double areaErr=0,refine=0,litErr=0,conditionalErr=0;
    double bias=0,absErr=0,shortfall=0;
    int conditionalN=0;
    void observe(Ring g,int x,int y,Step m,Areas a) {
        if(a.ink==0 || a.ink==1) {
            require(!m.fallback(),"fallback away from edge");
            return;
        }
        edges++;
        m4+=m.b==15;
        lostMean+=m.n==64;
        if(m.fallback()) {
            fallback++;
            double e=m.estimate-exposedBright(a);
            bias+=e;absErr+=abs(e);
            wrong+=abs(e)>.25;
            dark+=e<-.25;bright+=e>.25;
            shortfall+=1-a.ink;
        }
        if(m.fallback() || edges%191==1) {
            denseN++;
            auto b=dense(g,x,y,4096),c=dense(g,x,y,8192);
            areaErr=max(areaErr,abs(c.ink-a.ink));
            litErr=max(litErr,abs(c.brightClear-a.brightClear));
            refine=max({refine,abs(c.ink-b.ink),abs(c.brightClear-b.brightClear)});
            if(m.fallback()) {
                conditionalN++;
                conditionalErr=max(conditionalErr,abs(exposedBright(c)-exposedBright(a)));
            }
        }
    }
};
Pixel resolve(const array<Step,8>& m,const array<Areas,8>& a) {
    Pixel p{};
    for(int j=0,k;j<8;j=k) {
        k=j+1;
        while(k<8 && m[j].n==m[k].n && m[j].b==m[k].b) ++k;
        double q=0,u=0;
        for(int i=j;i<k;i++) {
            q+=m[i].estimate/(k-j);
            u+=exposedBright(a[i])/(k-j);
        }
        double alpha=m[j].n/64.;
        p[0]+=(k-j)*closeRun(alpha,q)/8;
        p[1]+=(k-j)*closeRun(alpha,m[j].fallback()?u:q)/8;
        p[2]+=(k-j)*closeRun(alpha,u)/8;
        for(int i=j;i<k;i++) p[3]+=closeRun(a[i].ink,u)/8;
    }
    for(auto& v:p) v=255*enc(v);
    return p;
}
void run(bool lock) {
    Census c;
    array<Metric,5> metrics{};
    int switches=0,concealed=0,worse=0,any=0,peakStreak=0;
    for(int y=0;y<height;y++) for(int x=0;x<width;x++) {
        bool was=false,previousEdge=false;
        array<double,5> prev{};
        int streak=0;
        for(int f=0;f<frames;f++) {
            array<Step,8> m;
            array<Areas,8> a;
            bool hit=false,edge=false;
            for(int j=0;j<8;j++) {
                auto g=pose(f+j/8.,lock);
                m[j]=sample4(g,x,y);
                a[j]=area(g,x,y);
                c.observe(g,x,y,m[j],a[j]);
                hit|=m[j].fallback();
                edge|=a[j].ink>0 && a[j].ink<1;
            }
            auto p=resolve(m,a);
            array<double,5> e{p[0]-p[1],p[1]-p[2],p[2]-p[3],p[0]-p[3],p[0]-p[1]};
            for(int i=0;i<5;i++)
                metrics[i].add(e[i],prev[i],i==4?hit:edge,i==4?(hit||was):(edge||previousEdge),x,y,f);
            any+=hit;
            switches+=f && was!=hit;
            concealed+=abs(e[0])>4 && abs(e[3])<=4;
            worse+=hit && abs(p[1]-p[3])>abs(e[3])+1e-8;
            streak=abs(e[0])>4?streak+1:0;
            peakStreak=max(peakStreak,streak);
            prev=e;was=hit;previousEdge=edge;
        }
    }
    cout<<(lock?"together":"opposed")<<" poses="<<width*height*frames*8
        <<" edge="<<c.edges<<" all4="<<c.m4<<" sampledFull="<<c.lostMean
        <<" fallback="<<c.fallback<<" gtQuarter="<<c.wrong<<" dark="<<c.dark<<" bright="<<c.bright
        <<" signed="<<c.bias/c.fallback<<" abs="<<c.absErr/c.fallback<<" exposed="<<c.shortfall/c.fallback<<endl;
    cout<<"dense="<<c.denseN<<" fallbackChecked="<<c.conditionalN<<" areaErr="<<c.areaErr
        <<" litErr="<<c.litErr<<" refine="<<c.refine<<" conditionalErr="<<c.conditionalErr<<endl;
    cout<<"hitFrames="<<any<<" entryExit="<<switches<<" concealed="<<concealed
        <<" replaceWorse="<<worse<<" longestOver4="<<peakStreak<<endl;
    array<string,5> names{"fallback","otherQ","mean","total","fallbackOnly"};
    for(int i=0;i<5;i++) metrics[i].print(names[i]);
    require(c.fallback && c.fallback==c.conditionalN && c.m4==c.lostMean+c.fallback,"fallback count");
    require(c.areaErr<1e-5 && c.litErr<1e-5 && c.refine<3e-5 && c.conditionalErr<.002,"dense control");
}
