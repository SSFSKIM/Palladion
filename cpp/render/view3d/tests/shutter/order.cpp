#include "oracle.h"
using namespace trial;
struct Cost {
    I runReads=0,claims=0,nonempty=0,compares=0,shifts=0,keys=0,merge=0;
};
struct Attempt {
    U fixed=0,current=0;
    vector<Picture> picture;
};
struct Index {
    vector<U> heads,refs;
    U demand=0;
    Index(const Input& in,Batch a,Batch b,U cap,Cost& c):heads(4*in.pixels),refs(cap){
        auto each=[&](auto fn){
            for(Batch batch:{a,b}) for(U i=batch.start;i<batch.start+batch.size;i++){
                auto s=in.spans[i];
                c.runReads++;
                for(U k=0;k<s.len();k++) fn(s.lane()+4*k,i);
            }
        };
        each([&](U lane,U){heads[lane]++; c.claims++;});
        for(U& h:heads) if(h) {
            U n=h; h=demand<<8; demand+=n;
            c.nonempty++;
            assert(n<=limit && demand<(1u<<24));
        }
        if(demand>cap) return;
        each([&](U lane,U id){
            U old=heads[lane]++;
            refs.at((old>>8)+(old&255))=id;
        });
        for(U lane=0;lane<heads.size();lane++){
            U base=heads[lane]>>8,n=heads[lane]&255;
            for(U k=1;k<n;k++){
                U id=refs[base+k],p=k;
                Key v=get(in,lane,id,c);
                while(p){
                    U prev=refs[base+p-1];
                    c.compares++;
                    if(!(v<get(in,lane,prev,c))) break;
                    refs[base+p]=prev; p--; c.shifts++;
                }
                refs[base+p]=id;
            }
        }
    }
    static Key get(const Input& in,U lane,U id,Cost& c) {
        c.keys++;
        auto s=in.spans.at(id);
        assert(lane>=s.lane() && (lane-s.lane())%4==0 && (lane-s.lane())/4<s.len());
        return {s.depth(lane),s.tag};
    }
    Key at(const Input& in,U lane,U i,Cost& c) const {
        return get(in,lane,refs.at((heads[lane]>>8)+i),c);
    }
};
Attempt run(const Input& in,bool shared,U fixedCap,U cap,Cost& c){
    Attempt result;
    optional<Index> prefix;
    if(shared) {
        prefix.emplace(in,in.fixed,Batch{},fixedCap,c);
        result.fixed=prefix->demand;
    }
    vector<Picture> image(in.pixels);
    Stack stack;
    for(U j=0;j<8;j++){
        Index now(in,shared?Batch{}:in.fixed,in.movers[j],cap,c);
        result.current=max(now.demand,result.current);
        if(result.fixed>fixedCap || now.demand>cap) continue;
        for(U i=0;i<4*in.pixels;i++){
            U n=shared?prefix->heads[i]&255:0,m=now.heads[i]&255;
            U x=0,y=0;
            stack.clear();
            while(x<n || y<m) {
                Key l{},r{};
                if(x<n) l=prefix->at(in,i,x,c);
                if(y<m) r=now.at(in,i,y,c);
                c.merge+=x<n && y<m;
                if(y==m || (x<n && l<r)) { stack.push_back(l); x++; }
                else { stack.push_back(r); y++; }
            }
            assert(is_sorted(stack.begin(),stack.end()));
            fold(image[i/4],j,i%4,stack);
        }
    }
    if(result.fixed<=fixedCap && result.current<=cap) result.picture=move(image);
    return result;
}

vector<Picture> exercise(string name,const Input& in) {
    Oracle oracle(in);
    if(name=="deep"){
        assert(oracle.peak==74 && oracle.picture[0].id==1 && oracle.picture[1].id==7);
        assert(oracle.picture[0].count==74*8 && oracle.hidden>=73 && oracle.ties>=9);
    }
    cout<<name<<" pixels="<<in.pixels<<" spans="<<in.spans.size()<<" fixed="<<in.fixed.hits
        <<" total="<<oracle.raw<<" peak="<<oracle.peak<<" ties="<<oracle.ties
        <<" hidden="<<oracle.hidden<<" late="<<oracle.late<<endl;
    for(bool shared:{false,true}) {
        U a=shared?in.fixed.hits:0,b=in.cap(shared);
        Cost spent;
        auto bad=run(in,shared,a-unsigned(a>1),b-unsigned(b>1),spent);
        assert(bad.picture.empty());
        assert(bad.fixed==a && bad.current==(name=="frozen" && shared?0:b));
        Cost c;
        auto ok=run(in,shared,bad.fixed,max(1u,bad.current),c);
        assert(ok.picture==oracle.picture);
        assert(c.claims==(shared?oracle.raw-7*in.fixed.hits:oracle.raw));
        cout<<(shared?"share":"fresh")<<" cap="<<a<<"+"<<b<<" readSpans="<<c.runReads
            <<" claims="<<c.claims<<" nonempty="<<c.nonempty<<" compares="<<c.compares
            <<" shifts="<<c.shifts<<" merge="<<c.merge<<" keyFetch="<<c.keys
            <<" retryClaims="<<spent.claims+c.claims<<endl;
    }
    return oracle.picture;
}
int main() {
    auto d=exercise("deep",deep());
    auto m=exercise("movers",scene(17));
    auto f=exercise("frozen",scene(17,true));
    U diff=0;
    for(U i=0;i<m.size();i++){
        assert(m[i].id==f[i].id);
        diff+=m[i].code!=f[i].code;
    }
    assert(diff>0);
    cout<<"frozenCodes="<<diff<<endl;
}
