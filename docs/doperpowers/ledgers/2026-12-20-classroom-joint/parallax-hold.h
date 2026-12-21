#pragma once
// After parallax-soft.h. Post-render comparison, not a light or film bill.
// A two-frame step is observable here; a temporal extremum or flicker is not.
namespace room::refine {
namespace hold_detail {
constexpr int h=sweep::height;
struct Site {
    quality::Signal stock,soft;
    bool hdr;
    quality::Signal departure()const{return soft-stock;}
};
inline Site jump(const Site& a,const Site& b){
    return {b.stock-a.stock,b.soft-a.soft,a.hdr||b.hdr};
}
inline quality::Signal signal(V codes){
    // Decode BOTH displays for Y. Never round a residual or a jump.
    return quality::make(codes,ink::transfer_detail::decode(codes/255));
}

// Pixel counts, even if several channels/axes qualify. Witness notation:
// severity@x,y,channel,axis:stock/soft (level, signed step or prominence).
struct Event {
    int n=0,last=-1,at=-1,k=0;
    char axis='t';
    double worst=0,a=0,b=0;
    void add(int i,int c,char d,double x,double y,double strength){
        if(last!=i){++n;last=i;}
        if(strength>worst){worst=strength;at=i;k=c;axis=d;a=x;b=y;}
    }
    void print(const char* label)const{
        cout<<" "<<label<<"="<<n;
        if(n){
            auto [x,y]=pixel(at);
            cout<<" "<<label<<"Peak="<<worst<<"@"<<x<<","<<y<<","<<"RGB"[k]
                <<","<<axis<<":"<<a<<"/"<<b;
        }
    }
};

// Strict spatial peaks/troughs along each axis on endpoint RGB8 or
// signed RGB8 steps. Match the same axis and channel, not adjacent peaks.
struct Extrema {
    int interior=0;
    Event added,lost,flip;
    void add(int i,const vector<Site>& s){
        ++interior;
        for(int stride:{h,1})for(int k=0;k<3;++k){
            char axis=stride==h?'x':'y';
            auto prominence=[&](auto member){
                auto get=[&](int j){return (s[j].*member).bytes[k];};
                double a=get(i-stride),c=get(i),b=get(i+stride);
                return c-clamp(c,min(a,b),max(a,b));
            };
            double a=prominence(&Site::stock),b=prominence(&Site::soft);
            if(!a&&b)added.add(i,k,axis,a,b,abs(b));
            if(a&&!b)lost.add(i,k,axis,a,b,abs(a));
            if(a*b<0)flip.add(i,k,axis,a,b,min(abs(a),abs(b)));
        }
    }
};

// Report support at one level, more than one, and the holdout study's
// 16-level contrast bin. These are descriptive, not acceptance criteria.
struct Steps {
    int threshold,stock=0,soft=0;
    Event added{},lost{},reverse{};
    void add(int i,V a,V b){
        bool x=peak(a)>=threshold,y=peak(b)>=threshold;
        stock+=x;soft+=y;
        for(int k=0;k<3;++k){
            double u=a[k],v=b[k];
            if(!x&&abs(v)>=threshold)added.add(i,k,'t',u,v,abs(v));
            if(!y&&abs(u)>=threshold)lost.add(i,k,'t',u,v,abs(u));
            double both=min(abs(u),abs(v));
            if(u*v<0&&both>=threshold)reverse.add(i,k,'t',u,v,both);
        }
    }
    void print(int r)const{
        check(stock+added.n==soft+lost.n,"jump support drift");
        cout<<"holdSteps r="<<r<<" min="<<threshold<<" stock="<<stock<<" soft="<<soft;
        added.print("introduced");lost.print("removed");reverse.print("reversed");
        cout<<'\n';
    }
};

struct Field {
    quality::Scores full;
    quality::Score hdr,other;
    Extrema spatial;
    Event shift;
    explicit Field(const vector<Site>& s){
        for(int i=0;i<count;++i){
            const auto p=pixel(i);
            auto d=s[i].departure();
            full.value.add(p,d);
            (s[i].hdr?hdr:other).add(p,d);
            for(int k=0;k<3;++k)if(abs(d.bytes[k])>1)
                shift.add(i,k,'d',s[i].stock.bytes[k],s[i].soft.bytes[k],abs(d.bytes[k]));
            if(i+h<count)full.dx.add(p,s[i+h].departure()-d);
            if(i%h+1<h)full.dy.add(p,s[i+1].departure()-d);
            if(i>=h&&i+h<count&&i%h&&i%h+1<h)spatial.add(i,s);
        }
        check(full.value.n==1440&&full.dx.n==1350&&full.dy.n==1424&&spatial.interior==1232&&
              hdr.n+other.n==count&&hdr.any+other.any==full.value.any&&shift.n==full.value.over,
              "incomplete hold field");
    }
    void print(int r,const string& name)const{
        string key=" r="+to_string(r)+" field="+name;
        full.print("hold"+key);
        hdr.print("hold"+key+" HDR");other.print("hold"+key+" remaining");
        cout<<"holdExtrema"<<key<<" interior="<<spatial.interior;
        shift.print("panelOver1");
        spatial.added.print("new");spatial.lost.print("lost");spatial.flip.print("flipped");
        cout<<'\n';
    }
};

inline void controls(){
    Site a{signal({10.49,12}),signal({10.51,11}),false};
    Site b{signal({10.49,10}),signal({10.49,14}),true};
    auto d=jump(a,b);
    Steps one{1},two{2};
    for(auto* bin:{&one,&two}){
        bin->add(0,d.stock.bytes,d.soft.bytes);
        bin->add(1,{},{-1});
        bin->add(2,{2,3},{});
    }
    check(d.hdr&&d.departure().bytes.x==-1&&d.departure().bytes.y==5&&
          one.added.n==1&&!two.added.n&&one.lost.n==1&&one.lost.k==1&&
          two.reverse.n==1&&two.reverse.worst==2,"hold jump direction or rounding");
    vector<Site> s(count);
    for(int i=0;i<h;++i)s[i].soft.bytes.x=2;
    s[h+1].stock.bytes.y=3;s[h+1].soft.bytes.y=-4;
    Field t(s);
    check(t.full.dx.sseByte==90*4+2*49&&t.full.dy.sseByte==2*49&&
          t.spatial.flip.n==1&&t.spatial.flip.at==h+1&&t.spatial.flip.worst==3,
          "hold spatial wrap or extremum sign");
}
} // namespace hold_detail

inline void holdSoft(int r,const nearby::Sample& sample,const array<vector<V>,2>& alternative){
    namespace hd=hold_detail;
    if(!r)hd::controls();
    vector<hd::Site> prior(count),frame(count);
    long reads=0;
    for(int f=0;f<2;++f){
        check(alternative[f].size()==count&&sample.images[f].data.size()==count&&
              sample.light[f].size()==count,"wrong hold panel");
        for(int i=0;i<count;++i){
            // No face IDs survive in Sample. Proxy for highlight exposure:
            // any transmitted scene sample above unit white before AgX,
            // independent of both displays. Not a chair ownership test.
            bool hdr=false;
            for(const Light& x:sample.light[f][i]){
                ++reads;
                hdr|=x.alpha>0&&max({x.base.x,x.base.y,x.base.z})>x.alpha;
            }
            frame[i]={hd::signal(sample.images[f].data[i].codes.base),hd::signal(alternative[f][i]),hdr};
            if(f)prior[i]=hd::jump(prior[i],frame[i]);
        }
        hd::Field(frame).print(r,to_string(200+f));
        if(!f)prior.swap(frame);
    }
    hd::Field(prior).print(r,"jump");
    for(int limit:{1,2,16}){
        hd::Steps steps{limit};
        for(int i=0;i<count;++i)steps.add(i,prior[i].stock.bytes,prior[i].soft.bytes);
        steps.print(r);
    }
    cout<<"holdBill r="<<r<<" gain=64 rate=24 frames=2 sites="<<count<<" lightReads="<<reads
        <<" displayDecodes="<<4*count<<" fieldCapacity_B="<<(prior.capacity()+frame.capacity())*sizeof(hd::Site)
        <<" HDR=anyPreAgXAboveUnit jumpMask=union\n";
}
} // namespace room::refine
