#pragma once
// FP32 arithmetic starts with the completed aperture, not its discovery.
// All packet formats are distinct experiments, never selected on a hit.
namespace single {
struct P {
    float x,y,z;
    P operator+(P b)const{return {x+b.x,y+b.y,z+b.z};}
    P operator-(P b)const{return {x-b.x,y-b.y,z-b.z};}
    P operator*(float s)const{return {x*s,y*s,z*s};}
};
P cast(V a){return {float(a.x),float(a.y),float(a.z)};}
float dot(P a,P b){return a.x*b.x+a.y*b.y+a.z*b.z;}
float len2(P a){return dot(a,a);}
P cross(P a,P b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float angle(P a,P b){
    float l=sqrt(len2(cross(a,b))),c=dot(a,b);
    return l<1e-6f&&c>0?1.f:atan2(l,c)/l;
}
V shade(const Boundary& e,const Site& s) {
    if(e.empty())return {};
    P p=cast(s.p),q=cast(s.view);
    float c=q.z,c2=c*c,alpha=float(s.alpha),A=alpha*alpha;
    float fc=1-c,f4=fc*fc*fc*fc,F=.04f+.96f*fc*f4;
    float g2=c2*(1-A)+A;
    float gain=3*F*c*c2/(numbers::pi_v<float>*A*sqrt(g2));
    float beta=c*(1-.5f*c2*(1-A)/g2)-2.4f*c2*f4/F;
    q.z=0;
    auto bend=[&](P d){
        float t=dot(q,d);
        return (d*t+q*((len2(d)-t*t)/c2))*(.5f*c);
    };
    auto g=[&](P d){
        P w=(d-q*dot(q,d))*(.5f/alpha);
        return P{w.x,w.y,1.f};
    };
    float matte=0,gloss=0;
    for(auto edge:e) {
        P a=(cast(edge.a)-p)*(1/float(H)),b=(cast(edge.b)-p)*(1/float(H));
        P u{a.x,a.y,1.f},v{b.x,b.y,1.f};
        float inv=1/sqrt(len2(u)*len2(v));
        matte+=.5f*cross(a,b).z*inv*angle(u*(1/sqrt(len2(u))),v*(1/sqrt(len2(v))));
        a=a+q*(1/c);b=b+q*(1/c);
        u=g(a);v=g(b);
        float x=1/sqrt(len2(u)),y=1/sqrt(len2(v));
        P m=u*x,n=v*y,d=b-a;
        float I=angle(m,n),L=x*y*I;
        float plus=.5f*len2(m+n),minus=.5f*len2(m-n);
        float k=minus<.001f?1.f/3+minus*(2.f/15+minus*2.f/35):(I-1)/minus;
        float flux=.25f*x*y*cross(bend(a*x+b*y)*((I+1)/plus)+bend(a*x-b*y)*k,d).z;
        float first=-2*A*cross(q,d).z*L/(c2*c2);
        gloss+=(.5f*cross(a,b).z*L+beta*first)+flux;
    }
    P rgb=cast(s.base)*(matte*12*.96f/numbers::pi_v<float>);
    float y=gain*gloss;
    return {rgb.x+y,rgb.y+y,rgb.z+y};
}
struct Packet {
    vector<uint8_t> data;
    int bits;
    Packet(const vector<Trap>& cells,int width):bits(width) {
        for(auto t:cells)for(double x:{t.a,t.b,t.la,t.lb,t.ha,t.hb}) {
            assert(abs(x)<=R+1e-8);
            uint32_t b=bits==32?bit_cast<uint32_t>(float(x)):
                uint32_t(round(clamp((x+R)/(2*R),0.,1.)*((1u<<bits)-1)));
            for(int i=0;i<bits;i+=8)data.push_back(uint8_t(b>>i));
        }
    }
    vector<Trap> open() const {
        size_t pos=0;
        auto read=[&]()->double{
            uint32_t b=0;
            for(int i=0;i<bits;i+=8)b|=uint32_t(data.at(pos++))<<i;
            if(bits==32)return bit_cast<float>(b);
            return float((double(b)/((1u<<bits)-1)-.5)*(2*R));
        };
        vector<Trap> out;
        while(pos<data.size()){
            Trap t{read(),read(),read(),read(),read(),read()};
            if(t.a<t.b&&(t.la<t.ha||t.lb<t.hb))out.push_back(t);
        }
        return out;
    }
};
struct Compare {
    array<Scores,5> scores;
    array<long,3> payload{},lost{};
    array<Stat,3> unrounded;
    long verified=0;
    template<class Clip>
    void add(const vector<Trap>& source,const vector<Trap>& fresh,Clip clip,
             Site s,V hue,V ref,int i,bool kept,bool newSite,bool hit,bool initial) {
        auto original=clip(source);
        V control=lit(skew::correct(original,s).full,hue);
        scores[0].record(control,ref,i,0,kept,newSite);
        scores[1].record(lit(shade(original,s),hue),ref,i,0,kept,newSite);
        for(int j=0;j<3;j++){
            int bits=32-8*j;
            Packet p(source,bits);
            auto t=p.open();
            if(initial)payload[j]+=p.data.size();
            lost[j]+=source.size()-t.size();
            V v=lit(shade(clip(t),s),hue);
            if(hit){
                Packet q(fresh,bits);
                assert(p.data==q.data&&same(v,lit(shade(clip(q.open()),s),hue)));
                ++verified;
            }
            scores[j+2].record(v,ref,i,0,kept,newSite);
            unrounded[j].add(norm(Film{v,1}.code()-Film{control,1}.code()));
        }
    }
    void print(string label)const{
        cout<<label<<" verified "<<verified<<" n "<<scores[0].code.a.size()<<"\n";
        cout<<"method linearRMS codeRMS code99 codeMax adjErrRMS revealRMS negativeFrac\n";
        for(int j=0;j<5;j++)scores[j].print(array<string,5>{"double","fp32","f32packet","u24","u16"}[j]);
        cout<<"bits payloadB droppedTraps deltaVsDoubleContinuousRMS Max\n";
        for(int j=0;j<3;j++)cout<<32-8*j<<" "<<payload[j]<<" "<<lost[j]<<" "<<unrounded[j].rms()<<" "<<unrounded[j].pct(1)<<"\n";
        cout<<flush;
    }
};
// A thin slit transmits a sharp moving glint. Independent direct quadrature
// over the exact slit, no winding events, packet coordinates or angle code.
V slitOracle(Trap t,const Site& s,int n) {
    V sum;
    double h=(t.ha-t.la)/(2*n),w=(t.b-t.a)*.5;
    for(int j=0;j<n;j++)for(double y:{-.861136311594053,-.339981043584856,.339981043584856,.861136311594053})
        for(double x:{-.577350269189626,.577350269189626}){
            double a=t.a+w*(1+x),b=t.la+h*(2*j+1+y);
            sum=sum+s.density(V{a,b,H}-s.p)*((abs(y)>.5?.347854845137454:.652145154862546)*h*w);
        }
    return sum;
}
int thin() {
    for(double c:{.96,.35})for(double gap:{.000020,.00028}) {
        Compare r;
        Stat delta;
        for(int i=0;i<120;i++) {
            double center=.21+.000011*i;
            V view{sqrt(1-c*c),0,c};
            Site s{{.194+.034*i/119.+H*view.x/c,.09,0},view,{},.002};
            Trap slit{center-.5*gap,center+.5*gap,-R,-R,R,R};
            V hue{64,64,64};
            V ref=lit(slitOracle(slit,s,2048),hue);
            delta.add(norm(ref-lit(slitOracle(slit,s,1024),hue)));
            r.add({slit},{slit},[](const vector<Trap>& t){return skew::quad(t);},
                  s,hue,ref,0,i>0,false,false,true);
        }
        cout<<"cos "<<c<<" gap "<<gap<<" oracleDelta "<<delta.rms()<<"\n";
        r.print("slit");
    }
    return 0;
}
} // namespace single
