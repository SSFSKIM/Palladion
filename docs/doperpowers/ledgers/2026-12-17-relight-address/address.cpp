// Keep factors in capture order. Publish a 32-bit address per scheduled op.
#define ADDRESS_STUDY
#include "../2026-12-17-relight-order/order.cpp"

namespace links {
constexpr U mask28=(1u<<28)-1;
struct Run{U start,n;};
static_assert(sizeof(Run)==8);
struct Packed {
    vector<Factor> factors;
    vector<U> words;
    vector<Run> runs;
    U capacity;
    I demand=0;
    bool failed=false;
    explicit Packed(U n,U cap):factors(n),capacity(cap){}
    bool add(const Program& p,const vector<U>& ids,const vector<U>& origin){
        // Complete-pixel reservation model; a rejected range publishes
        // nothing. All later attempts still report their exact demand.
        assert(p.op.size()==origin.size() && p.op.size()<=16384);
        demand+=p.op.size();
        if(demand>capacity || factors.size()>I(mask28)+1){failed=true;return false;}
        runs.push_back({U(words.size()),U(p.op.size())});
        for(U k=0;k<p.op.size();k++){
            U id=ids[origin[k]],tag=p.op[k].tag;
            assert(id<=mask28);
            auto& f=factors.at(id);
            U end=(tag>>4)&15,active=tag&15;
            assert((f.tag>>16)==(tag>>16) && (active&f.tag)==active && !(end&~active));
            // Each original hit occurs exactly once in each covered
            // lane. Hence the tie-close bits belong to the *source*.
            f.tag|=end<<5; // bit 4 remains available for original facing
            words.push_back((active<<28)|id);
        }
        return true;
    }
    void replay(U pixel,int edit,PixelResult expected)const{
        assert(!failed && demand==I(words.size()));
        auto range=runs.at(pixel);
        assert(range.n<=16384 && uint64_t(range.start)+range.n<=words.size());
        State s[4]{};
        for(U k=0;k<range.n;k++){
            U op=words[range.start+k];
            auto f=factors.at(op&mask28);auto color=shade(f,edit);
            for(int j=0;j<4;j++)if((op>>(28+j))&1u)
                s[j].emit(f.tag>>16,color,(f.tag>>(5+j))&1u);
        }
        for(int j=0;j<4;j++)assert(!s[j].current && s[j].acc==expected[j] && s[j].acc.pack()==expected[j].pack());
    }
};
struct Visit {
    U face,pixel,ordinal;
    auto operator<=>(const Visit&)const=default;
};
struct Price {
    I pixels=0,n=0,m=0,extra=0,peak=0,checks=0,steps=0;
    I copied=0,index=0,face=0,local=0;
    void show()const{
        I h=pixels*8,raw=h+36*n,warm=h+20*n+4*m,copy=h+20*m;
        cout<<"raw "<<n<<" program "<<m<<" extra "<<extra<<" pixels "<<pixels
            <<" maxOps "<<peak<<" checked "<<checks<<endl;
        cout<<"factorBytes raw "<<raw<<" direct "<<copy<<" address "<<warm
            <<" peakCopy "<<raw+copy<<" peakAddress "<<raw+h+4*m<<endl;
        cout<<"rounds "<<steps<<" sector64 direct "<<copied<<" index "<<index<<" captureFace "<<face
            <<" captureLocal "<<local<<endl;
        // This uses the observed N as if already available, not a cold forecast.
        for(I div:{0,1024,64,1}){
            I cap=n+(div?(n+div-1)/div:0);
            cout<<"cap "<<cap<<" refused "<<(m>cap)<<" planBytes "<<h+4*cap
                <<" peak "<<raw+h+4*cap<<endl;
        }
    }
} price;
struct Sectors {
    array<I,64> q{};
    int n=0;
    void touch(I i,I bytes){
        I a=i*bytes/64,b=(i*bytes+bytes-1)/64;
        q[n++]=a;if(a!=b)q[n++]=b;
    }
    I count(){
        sort(q.begin(),q.begin()+n);
        return unique(q.begin(),q.begin()+n)-q.begin();
    }
};
void consume(const vector<Pixel>& stripe){
    assert(stripe.size()%32==0);
    vector<Visit> order;
    vector<vector<U>> ids(stripe.size());
    vector<U> start(stripe.size());
    for(U pixel=0;pixel<stripe.size();pixel++){
        const auto& a=stripe[pixel].list;
        ids[pixel].resize(a.size());
        start[pixel]=order.size();
        for(U j=0;j<a.size();j++)order.push_back({a[j].ba>>7,pixel,j});
    }
    // Serial stripes, face then pixel inside each. An address-isomorphic
    // slice of a global factor buffer, not a GPU scheduling claim.
    sort(order.begin(),order.end());
    Packed program(order.size(),4*order.size());
    vector<U> byPixel(order.size());
    for(U i=0;i<order.size();i++){
        auto [face,pixel,j]=order[i];
        auto f=make(stripe[pixel].list[j]);
        f.tag|=(i&1)<<4;
        program.factors[i]=f;
        ids[pixel][j]=i;
        byPixel[i]=start[pixel]+j;
    }
    Compiler compile;Program p;vector<U> origin;
    for(U i=0;i<stripe.size();i++){
        auto& a=stripe[i].list;
        origin.clear();
        assert(compile.build(a,p,U(4*a.size()),&origin));
        assert(program.add(p,ids[i],origin));
        price.peak=max(price.peak,I(p.op.size()));
        if(!a.empty())for(int e=0;e<3;e++){
            program.replay(i,e,masked(p,e));++price.checks;
        }
    }
    for(U base=0;base<stripe.size();base+=32){
        for(U k=0;;k++){
            Sectors packed,refs,faces,local;
            for(U j=0;j<32;j++){
                auto r=program.runs[base+j];
                if(k>=r.n)continue;
                I off=price.m+r.start+k;
                U id=program.words[r.start+k]&mask28;
                packed.touch(off,20);refs.touch(off,4);
                faces.touch(price.n+id,20);local.touch(price.n+byPixel[id],20);
            }
            if(!refs.n)break;
            ++price.steps;
            price.copied+=packed.count();price.index+=refs.count();
            price.face+=faces.count();price.local+=local.count();
        }
    }
    price.n+=order.size();price.m+=program.words.size();price.pixels+=stripe.size();
    price.extra+=program.words.size()-order.size();
}
void failure(){
    // A late split after a successfully patched first pixel. Simulate
    // abandonment and check that the retained raw path still reads every
    // original mask, facing bit and current draw.
    List a={{.5f,0,0,1,127,0,15},{.5f,0,0,1,0,127,15}},b=a;
    b[1].sx=.125f;
    for(U cap:{4u,5u}){
        Packed program(4,cap);
        Compiler c;Program p;vector<U> origins;
        for(U j=0;j<2;j++){
            auto& l=j?b:a;
            vector<U> ids{j,j+2};
            for(U i=0;i<2;i++){
                program.factors[ids[i]]=make(l[i]);
                program.factors[ids[i]].tag|=i<<4;
            }
            origins.clear();assert(c.build(l,p,8,&origins));
            bool ok=program.add(p,ids,origins);
            assert(ok==(!j||cap==5));
        }
        assert(program.demand==5 && program.failed==(cap==4));
        if(!program.failed)for(U j=0;j<2;j++){
            assert(c.build(j?b:a,p,8));
            for(int e:{0,2})program.replay(j,e,masked(p,e));
        }
        for(U j=0;j<2;j++)for(U i=0;i<2;i++){
            auto f=program.factors[j+2*i],fresh=make((j?b:a)[i]);
            assert((f.tag&~(15u<<5))==(fresh.tag|(i<<4)));
            for(int e:{0,2})assert(shade(f,e)==shade(fresh,e));
        }
    }
    cout<<"guard and late tie OK"<<endl;
}
}
int main(){
    using namespace links;
    failure();
    for(int width:{320,1920}){
        Counts w;Waves waves(w);Routes routes;
        price={};sum={};pose(width,0,w,waves,routes);
        cout<<"width "<<width<<endl;price.show();
    }
    cout<<"OK"<<endl;
}
