#pragma once
// ACTIVE1. Information is acquired in camera 111. Camera 171 is not built
// until after every candidate set has been frozen.
namespace fit {
constexpr int budget=8,batch=256,reps=16;
struct Pool {
    vector<Camera> cams;
    explicit Pool(const World& w):cams(cameras(w,51,111)){}
    Point at(int j)const{
        Point a;
        a.p.collect(cams,j%320,3+8*(j/320),a.faces);
        assert(!a.p.tied);
        return a;
    }
};
struct Ledger {
    long sites=0,faces=0,terms=0,sums=0,refs=0,films=0,probes=0,score=0,labels=0;
    void geometry(const Point& a){
        ++sites;faces+=a.faces;terms+=2*a.p.factors.size();
    }
    void cost(const Point& a,int n){
        if(a.p.refs){sums+=a.p.factors.size()*n;refs+=a.p.refs*n;films+=n;}
    }
    void add(const Ledger& x){
        sites+=x.sites;faces+=x.faces;terms+=x.terms;sums+=x.sums;refs+=x.refs;
        films+=x.films;probes+=x.probes;score+=x.score;labels+=x.labels;
    }
    void report()const{
        cout<<" sites "<<sites<<" faces "<<faces<<" cosines "<<terms<<" hitSums "<<sums
            <<" refs "<<refs<<" films "<<films<<" classProbes "<<probes
            <<" rankOps "<<score<<" observed "<<labels;
    }
};
struct Row {
    int index;
    vector<uint32_t> colors;
    vector<uint8_t> classes;
    int gap=0;
    bool informative=false;
    Row(int j,const Point& a,Pair l,const Candidates& ids,Ledger& w):index(j){
        w.geometry(a);w.cost(a,int(ids.size()));
        Factors f;f.build(a.p,l);
        vector<uint32_t> unique;
        for(int id:ids){
            uint32_t code=a.p.refs?pack(f.predict(a.p,power(id))):pack(encode(background));
            colors.push_back(code);
            size_t k=0;
            for(;k<unique.size();k++){++w.probes;if(unique[k]==code)break;}
            if(k==unique.size())unique.push_back(code);
            assert(k<256);
            classes.push_back(uint8_t(k));
        }
        informative=unique.size()>1;
        for(int b:{0,8,16}){
            int x=(colors.front()>>b)&255,y=(colors.back()>>b)&255;
            gap=max(gap,abs(x-y));
        }
    }
};
struct Outcome {
    Candidates ids;
    Ledger work;
    int n1=0,n4=0;
    long spread=0,multiple=0;
    double diameter=0;
};
enum Method { Blind,Ends,Exact };
struct Trial {
    vector<Row> rows;
    Ledger build;
    long interesting=0,hidden=0;
    Trial(const Pool& pool,const vector<int>& order,int start,int n,Pair l,const Candidates& ids){
        for(int i=start;i<start+n;i++){
            auto& r=rows.emplace_back(order[i],pool.at(order[i]),l,ids,build);
            interesting+=r.informative;hidden+=r.informative&&!r.gap;
        }
    }
    Outcome observe(const Pool& pool,Pair l,const Candidates& ids,Method how,bool corrupt=false)const{
        Outcome out;
        auto& w=out.work;
        Candidates live(ids.size());iota(live.begin(),live.end(),0);
        vector<bool> used(rows.size());
        // Model alternatives independently. Only Exact may rank on all
        // colours. Blind never inspects unobserved geometry. Ends uses
        // just first and last predictions, rebuilding on selected sites.
        if(how==Exact)w=build;
        if(how==Ends){
            for(auto& r:rows){
                auto a=pool.at(r.index);
                w.geometry(a);w.cost(a,2);
            }
        }
        Count oracle;
        for(int q=0;q<budget&&!live.empty();q++){
            int choice=-1,best=10000000;
            for(int j=0;j<int(rows.size());j++)if(!used[j]){
                if(how==Blind||live.size()==1){choice=j;break;}
                auto& r=rows[j];
                int score=0;
                if(how==Ends){score=-r.gap;++w.score;}
                else{
                    // Minimize largest class, then expected survivors for
                    // a uniform prior. Ties keep the blind order.
                    array<int,81> count{};
                    int worst=0,sqsum=0;
                    for(int k:live){
                        ++w.score;
                        int t=++count.at(r.classes[k]);
                        worst=max(worst,t);sqsum+=2*t-1;
                    }
                    score=10000*worst+sqsum;
                }
                if(score<best){best=score;choice=j;}
            }
            assert(choice>=0&&!used[choice]);used[choice]=true;
            auto& row=rows[choice];auto a=pool.at(row.index);
            uint32_t obs=a.p.refs?pack(code(fresh(a.p,l,power(truthId),oracle))):pack(encode(background));
            ++w.labels;
            if(corrupt&&q==budget-1){
                assert(live.size()==1);obs^=1u;
            }
            Factors f;
            if(how!=Exact){
                w.geometry(a);w.cost(a,live.size());f.build(a.p,l);
            }
            Candidates keep;
            for(int k:live){
                uint32_t y=how==Exact?row.colors[k]:a.p.refs?pack(f.predict(a.p,power(ids[k]))):pack(encode(background));
                if(obs==y)keep.push_back(k);
            }
            live.swap(keep);
            if(q==0)out.n1=int(live.size());
            if(q==3)out.n4=int(live.size());
        }
        for(int k:live)out.ids.push_back(ids[k]);
        if(!corrupt)assert(binary_search(out.ids.begin(),out.ids.end(),truthId));
        return out;
    }
};
struct Set {
    string name;
    vector<Outcome> trials;
    void report()const{
        Ledger total;
        long n1=0,n4=0,n8=0,one=0,pix=0,mult=0;
        int lo=10000,hi=0;double diam=0,maxDiam=0;
        for(auto& t:trials){
            total.add(t.work);
            int n=t.ids.size();
            lo=min(lo,n);hi=max(hi,n);
            n1+=t.n1;n4+=t.n4;n8+=n;one+=n==1;pix+=t.spread;mult+=t.multiple;
            diam+=t.diameter;maxDiam=max(maxDiam,t.diameter);
        }
        double count=trials.size();
        cout<<name<<" paths "<<count<<" meanLeft "<<n1/count<<"/"<<n4/count<<"/"<<n8/count
            <<" range "<<lo<<"/"<<hi<<" unique "<<one<<" reverseAmb "<<pix/count
            <<" gt1 "<<mult/count<<" diamMean "<<diam/count<<" diamWorst "<<maxDiam<<" total";
        total.report();cout<<endl;
    }
};
struct Experiment {
    Pair lamps{.0007};
    array<Set,4> result;
    string tag;
    explicit Experiment(string name):tag(name){
        result[0].name="blind";result[1].name="ends";result[2].name="exact";result[3].name="dense";
    }
    void plan(const Pool& pool,const Candidates& ids,const vector<int>& order){
        assert(ids.size()<=81);
        for(int j=0;j<reps;j++){
            Trial t(pool,order,j*batch,batch,lamps,ids);
            for(auto h:{Blind,Ends,Exact})result[h].trials.push_back(t.observe(pool,lamps,ids,h));
        }
        Trial all(pool,order,0,order.size(),lamps,ids);
        result[3].trials.push_back(all.observe(pool,lamps,ids,Exact));
        // Distinguish pool limitations from selection limitations. This
        // post-plan diagnostic sees every second-view observation.
        Count labels;
        vector<bool> left(ids.size(),true);
        for(auto& r:all.rows){
            auto a=pool.at(r.index);
            if(!a.p.refs)continue;
            uint32_t y=pack(code(fresh(a.p,lamps,power(truthId),labels)));
            for(int i=0;i<int(ids.size());i++)if(r.colors[i]!=y)left[i]=false;
        }
        cout<<tag<<" start "<<ids.size()<<" rows "<<all.rows.size()<<" separating "<<all.interesting
            <<" splitInsideOnly "<<all.hidden<<" allLabelsLeft "<<count(left.begin(),left.end(),true);
        labels.print();
    }
    void report()const{cout<<tag<<"\n";for(auto& a:result)a.report();}
};
void validate(const World& w,Experiment& a,Experiment& b){
    auto cut=capture(w,171);
    Candidates needed;
    for(auto trial:{&a,&b})for(auto& arm:trial->result)for(auto& o:arm.trials)
        for(int id:o.ids)needed.push_back(id);
    sort(needed.begin(),needed.end());needed.erase(unique(needed.begin(),needed.end()),needed.end());
    Count count;
    vector<V> colors(side*side);
    for(auto& site:cut){
        for(int id:needed)colors[id]=code(fresh(site.p,a.lamps,power(id),count));
        for(auto trial:{&a,&b})for(auto& arm:trial->result)for(auto& o:arm.trials){
            V lo=scalar(256),hi{};
            for(int id:o.ids){
                V v=colors[id];
                lo={min(lo.x,v.x),min(lo.y,v.y),min(lo.z,v.z)};
                hi={max(hi.x,v.x),max(hi.y,v.y),max(hi.z,v.z)};
            }
            o.spread+=pack(lo)!=pack(hi);
            o.multiple+=peak(bytes(hi)-bytes(lo))>1;
            o.diameter=max(o.diameter,peak(hi-lo));
        }
    }
    cout<<"reverse unique "<<needed.size();count.print();
    a.report();b.report();
}
void active(World& w){
    Candidates flat,full,wide;
    Pair l(.0007),control(.65);
    {
        auto first=capture(w,51);Count labels;
        for(auto& a:first)a.target=pack(code(fresh(a.p,l,power(truthId),labels)));
        flat=scan(first,l,true,1);full=scan(first,l,false,1);
        for(auto& a:first)a.target=pack(code(fresh(a.p,control,power(truthId),labels)));
        wide=scan(first,control,false,1);
        assert(flat.size()==76&&full.size()==2&&wide.size()==1);
    }
    Pool pool(w);
    vector<int> order(23*320);iota(order.begin(),order.end(),0);
    sort(order.begin(),order.end(),[](int a,int b){return shuffleKey(a)<shuffleKey(b);});
    Experiment a("floor"),b("full");
    a.plan(pool,flat,order);b.plan(pool,full,order);
    Trial guard(pool,order,0,budget,control,wide);
    auto invalid=guard.observe(pool,control,wide,Blind,true);
    assert(invalid.work.labels==budget&&invalid.ids.empty());
    cout<<"contradiction initial "<<wide.size()<<" after4 "<<invalid.n4<<" left "<<invalid.ids.size();
    invalid.work.report();cout<<endl;
    validate(w,a,b);
}
} // namespace fit
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="active")return 2;
    cout<<setprecision(8);
    World w;fit::active(w);
}
