#pragma once
constexpr Pattern reflected{{1,-1,7,5,3,-7,-3,-5},{-7,3,1,7,-3,-1,5,-5},198};
vector<t0::SamplePosition> locations(const Pattern& p) {
    vector<t0::SamplePosition> pts;
    for(int j=0;j<8;j++) for(int i=0;i<4;i++) {
        auto q=p.at(j,i);
        pts.push_back({float(q.x),float(q.y)});
    }
    return pts;
}
// Each orientation gets one shift in every sign quadrant. The four
// absolute sub-strata on either side of zero are permuted independently.
Pattern choose() {
    auto train=directions(false,false),still=directions(false,true);
    train.insert(train.end(),still.begin(),still.end());
    mt19937 rng(47201);
    Pattern best;
    double score=1e9;
    for(int t=0;t<2048;++t) {
        auto shuffle=[&](auto& a){
            for(int j=int(a.size())-1;j>0;--j) swap(a[j],a[rng()%(j+1)]);
        };
        array<int,8> slots={0,1,2,3,4,5,6,7};
        array<array<int,4>,4> offsets;
        shuffle(slots);
        for(auto& a:offsets) {a={1,3,5,7};shuffle(a);}
        Pattern p;
        for(int j=0;j<8;++j) {
            int k=slots[j];
            if(k&4) p.mirror|=1u<<j;
            p.u[j]=(k&1?1:-1)*offsets[k&1][k/2];
            p.v[j]=(k&2?1:-1)*offsets[2+((k>>1)&1)][(k&1)+(k>>2)*2];
        }
        double e=measure(cloud(p,.5),train).score();
        if(e<score) {best=p;score=e;}
    }
    return best;
}
struct Layout {
    Pattern p;
    array<t0::SamplePattern,8> samples;
    bool shared=false;
    Layout(Pattern scheme,bool together):p(scheme),shared(together) {
        auto pts=locations(p);
        for(int j=0;j<8;++j) {
            if(shared && j) samples[j]=samples[0];
            else if(shared) samples[j]=t0::make_pattern(pts);
            else samples[j]=t0::make_pattern(span(pts).subspan(j*4,4));
        }
    }
    int bit(int j,int lane)const{return samples[j].bits.at(shared?4*j+lane:lane);}
    void log()const {
        p.print();
        cout<<"oneMask="<<shared<<" edge64";
        for(int j=0;j<(shared?1:8);++j) cout<<" "<<t0::single_edge_error(samples[j],256);
        cout<<endl;
        measure(cloud(p,0),directions(true,false)).print("left");
        strips(cloud(p,0));
    }
};
void patterns(){
    try {t0::make_pattern(locations(reflected));}
    catch(const invalid_argument& ex){cout<<"prior rejected: "<<ex.what()<<endl;}
    Layout(original,false).log();
    Layout(reflected,false).log();
    Layout(choose(),true).log();
}
