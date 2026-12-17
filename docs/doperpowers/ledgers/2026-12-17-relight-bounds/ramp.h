#pragma once
// Can a finite slider be compiled without full evaluation at every stop?
constexpr int N=33;
struct Output {V scene;uint32_t code;};
struct Cost {
    long replays=0,refs=0,factors=0,transforms=0,bounds=0,flat=0,blocks=0,miss=0;
    Warp slots;
    void add(int count,const Pixel& p){
        replays+=count;refs+=p.refs*count;factors+=long(p.factors.size())*count;
        transforms+=count;
        slots.push(p.refs*count);
    }
    void print(const char* name){
        slots.flush();
        cout<<name<<" replay "<<replays<<" refs "<<refs<<" factors "<<factors<<" films "<<transforms
            <<" bounds "<<bounds<<" flat "<<flat<<" blocks "<<blocks<<" wrong "<<miss
            <<" pixelSlots "<<slots.slots<<"\n";
    }
};
struct Batch {
    Cost all,point,naive,bisect;
    long active=0,runs=0,changedPixels=0,blocked=0;
    void print(const char* name){
        cout<<name<<" stops "<<N<<" active "<<active<<" runs "<<runs<<" changedPixels "<<changedPixels
            <<" fallbackPixels "<<blocked<<" bytes32 "<<active*N*4<<" runBytes "<<runs*4+active*4<<"\n";
        all.print("full");point.print("point");naive.print("unchecked");bisect.print("endpoint");
    }
    void blank(){for(auto c:{&all,&point,&naive,&bisect})c->slots.push(0);}
    void eval(const Pixel& p,const Affine& a,Joint& joint,vector<Words>& colors,V from,V to){
        array<Output,N> out;
        ++active;int changes=0,failed=0;
        for(int i=0;i<N;i++){
            V e=fp((from*(N-1-i)+to*i)/(N-1));
            auto t=exact(p,e,colors);
            auto goal=joint.film.direct(t.s,t.env.w,t.env.o);
            out[i]={t.s,pack(goal)};
            if(i&&out[i].code!=out[i-1].code)++changes;
            if(!a.ok){++failed;continue;}
            assert(t.env.w==a.env.w&&peak(t.env.o-a.env.o)==0);
            if(i){
                auto d=(t.s-out[i-1].scene)*(to-from);
                assert(min({d.x,d.y,d.z})>=0);
            }
            ++point.bounds;
            Range z;
            if(!joint.enclose(a.scene(e),a.env,z)||pack(z.lo)!=pack(z.hi))++failed;
            else assert(pack(z.lo)==out[i].code);
        }
        runs+=1+changes;changedPixels+=changes!=0;
        all.add(N,p);point.add(failed,p);
        if(!a.ok){
            ++blocked;naive.add(N,p);bisect.add(N,p);return;
        }
        // Each recursion knows both endpoint outputs. Pay for the first two
        // and one new exact midpoint per failed interior span; never read an
        // interior stop to decide acceptance. Sorted endpoints per channel
        // allow red to rise even if blue falls.
        for(Cost* c:{&naive,&bisect}){
            int calls=2;
            auto visit=[&](auto&& self,int l,int h)->void{
                if(h-l<=1)return;
                bool accept=false;
                auto [u,left]=out[l];auto [v,right]=out[h];
                if(left==right){
                    if(c==&naive)accept=true;
                    else if(peak(u-v)==0){accept=true;++c->flat;}
                    else {
                        ++c->bounds;
                        V r=each(v-u,[](double x){return abs(x);});
                        Range scene{(u+v-r)*.5,(u+v+r)*.5},result;
                        if(joint.enclose(scene,a.env,result)){
                            accept=pack(result.lo)==pack(result.hi);
                            if(accept)assert(pack(result.lo)==left);
                        }
                    }
                }
                if(accept){
                    ++c->blocks;
                    for(int i=l+1;i<h;i++)c->miss+=out[i].code!=left;
                }else{
                    ++calls;
                    int m=(l+h)/2;
                    self(self,l,m);self(self,m,h);
                }
            };
            visit(visit,0,N-1);c->add(calls,p);
            assert(c==&naive||!c->miss);
        }
    }
};
// Examine both old moving pass counts without depending on compiler choices.
// Suppress final rounding in any subset of the three base and slope channels.
struct Audit {
    array<long,64> counts{};
    long refs=0,factors=0;
    int witnesses=0;
    void check(Display& d,const Affine& a,V e,int x,int y,const Pixel& p){
        if(!a.ok)return;
        auto choose=[](V rounded,V raw,int k)->V{
            return {k&1?raw.x:rounded.x,k&2?raw.y:rounded.y,k&4?raw.z:rounded.z};
        };
        uint64_t winners=0;
        for(int k=0;k<64;k++){
            Affine b=a;
            b.base=choose(a.base,a.rawBase,k);
            b.slope=choose(a.slope,a.rawSlope,k>>3);
            auto r=d.bound(b.scene(e),a.env.w,a.env.o);
            if(pack(r.lo)==pack(r.hi)){
                ++counts[k];winners|=uint64_t(1)<<k;
                if(!k){refs+=p.refs;factors+=long(p.factors.size());}
            }
        }
        if(winners&&~winners){
            if(++witnesses<=8)
                cout<<"precision witness "<<x<<" "<<y<<" factors "<<p.factors.size()
                    <<" refs "<<p.refs<<" passes "<<hex<<winners<<dec<<"\n";
        }
    }
    void print(){
        cout<<"strict factors "<<factors<<" refs "<<refs<<" precision witnesses "<<witnesses<<" counts";
        for(auto n:counts)cout<<" "<<n;
        cout<<"\n";
    }
};
void ramp(const World& w,int frame,int width,int x0,int y0,int nx,int ny){
    vector<Camera> cams;
    for(int i=0;i<8;i++)cams.emplace_back(w,width,frame+i/16.);
    Pixel p;vector<Words> colors;long visits=0;
    Display film;Joint joint{film};Batch small,broad,crossFade;Audit audit;
    cout<<"f "<<frame<<" width "<<width<<" origin "<<x0<<" "<<y0<<" size "<<nx<<" "<<ny<<endl;
    for(int y=y0;y<y0+ny;y++)for(int x=x0;x<x0+nx;x++){
        bool sample=(y-y0)%8==3;
        if(!sample&&frame==83)continue;
        p.collect(cams,x,y,visits);
        if(!p.refs){
            if(sample){small.blank();broad.blank();crossFade.blank();}
            continue;
        }
        Affine a;a.compile(p,exact(p,fp(E),colors).env);
        if(frame!=83)audit.check(film,a,frame==51?fp(E*(7.25/3)):fp({12,.7,.125}),x,y,p);
        if(!sample)continue;
        small.eval(p,a,joint,colors,E*.99,E*1.01);
        broad.eval(p,a,joint,colors,E*.75,E*1.25);
        crossFade.eval(p,a,joint,colors,{6,.7,.125},{.125,2.,8.});
    }
    if(frame!=83)audit.print();
    small.print("fine");broad.print("broad");crossFade.print("colour");
}
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="ramp")return 2;
    cout<<"compiler "<<__VERSION__<<"\n";
    controls();World w;
    ramp(w,51,320,0,0,320,180);
    ramp(w,17,1920,768,336,192,144);
    ramp(w,83,320,0,0,320,180);
}
