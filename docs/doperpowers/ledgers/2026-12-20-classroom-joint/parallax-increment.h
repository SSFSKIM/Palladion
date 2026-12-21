#pragma once
// Private stock I4 experiment after parallax-soft.h. The only sharing
// across versions is from the previous paid cache, not Sample::images.
// See time-resolve.h and classroom-ink/transfer.h for the exact arithmetic.
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <iostream>
#include <vector>

namespace room::refine::increment_detail {
namespace tr=ink::transfer_detail;
using U=std::uint32_t;
using Word=std::uint64_t;
using Key=std::array<Word,3>;
constexpr int N=nearby::steps;
static_assert(N==24&&sizeof(V)==sizeof(Key));

struct Meter {
    size_t calls=0,local=0,fromPrior=0,fresh=0,probes=0,compares=0;
};
struct Work {
    Meter views,terms;
    size_t pixels=0,runs=0,visible=0,dirty=0,dirtyRuns=0,dirtyViews=0;
    size_t aligned=0,alignedViews=0,priorTerms=0,priorViews=0;
    size_t alignedBoth=0,alignedLitBoth=0,folds=0,adds=0,oldRefs=0,advances=0;
    size_t relocated=0,transient=0,litComposites=0;
};

// Separate dictionaries for AgX evaluations and for weighted resolved
// terms. A hash selects a chain only. Values are indexed from one; zero
// means absent. Prior IDs are comparison tokens, never pointers. Every
// new directory is independently usable after the donor is destroyed.
struct Memo {
    struct Entry {Key key; V value; U next,prior;};
    std::array<U,4096> heads{};
    std::vector<Entry> entries;
    size_t heap()const{return entries.capacity()*sizeof(Entry);}
    static U bucket(Key k){
        Word x=k[0]^std::rotl(k[1],21)^std::rotl(k[2],42);
        x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
        x=(x^(x>>27))*0x94d049bb133111ebULL;
        return U(x^(x>>31))&4095;
    }
    U find(Key k,Meter& bill)const{
        ++bill.probes;
        for(U i=heads[bucket(k)];i;i=entries[i-1].next){
            ++bill.compares;
            if(entries[i-1].key==k)return i;
        }
        return 0;
    }
    U obtain(Key key,const Memo* old,Key donor,auto compute,Meter& bill,Work& work){
        ++bill.calls;
        if(auto here=find(key,bill)){++bill.local;return here;}
        const U previous=old?old->find(donor,bill):0;
        if(previous)++bill.fromPrior;else ++bill.fresh;
        V value=previous?old->entries[previous-1].value:compute();
        U& head=heads[bucket(key)];
        if(entries.size()==entries.capacity()){
            work.relocated+=heap();
            work.transient=std::max(work.transient,heap());
        }
        entries.push_back({key,value,head,previous});
        head=U(entries.size());
        return head;
    }
    U prior(U id)const{return id?entries[id-1].prior:0;}
    V value(U id)const{return entries[id-1].value;}
};

struct Ref {U part[2]; U length;};
struct Sequence {
    std::array<Ref,N> refs;
    std::array<Ref,N> old;
    std::array<bool,N> lit;
    std::array<int,N> priorLit{};
    int n=0;
};
struct Cache {
    Memo views,terms;
    std::array<U,sweep::count+1> offset{};
    std::vector<Ref> order;
    Image out;

    size_t bytes()const{
        return sizeof(*this)+views.heap()+terms.heap()+order.capacity()*sizeof(Ref)
               +out.data.capacity()*sizeof(Image::Site);
    }

    void site(int i,auto get,const nearby::Lights& lights,const Cache* previous,Work& work){
        check(i>=0&&i<sweep::count&&i==int(work.pixels),"site order");
        ++work.pixels;
        Sequence seq;
        ink::State state{};
        Word paint=0;
        int length=0;
        double w=0;
        V sum[2]{};
        auto close=[&]{
            const int r=seq.n++;
            const bool lit=w>0;
            seq.lit[r]=lit;
            seq.refs[r].length=U(length);seq.old[r].length=U(length);
            const double fraction=w/length;
            for(int c=0;c<2;++c){
                U view=0;
                if(lit){
                    const V linear=sum[c]/w;
                    const auto key=std::bit_cast<Key>(linear);
                    view=views.obtain(key,previous?&previous->views:nullptr,key,
                                      [&]{return tr::film(linear);},work.views,work);
                }
                // The raw paint word includes alpha, but not taps. Taps
                // determine boundaries, not over(). The tone ID names
                // all three normalized radiance operands bit for bit.
                auto key=[&](U v)->Key{
                    return {paint,std::bit_cast<Word>(fraction),(Word(length)<<32)|v};
                };
                const U priorView=views.prior(view);
                seq.priorLit[r]+=priorView!=0;
                auto compute=[&]{
                    const double duration=double(length)/N;
                    if(state.a==1)return tr::decode(state.o)*duration;
                    V backdrop=tr::sky()*(1-fraction);
                    if(lit){
                        ++work.litComposites;
                        backdrop+=views.value(view)*fraction;
                    }
                    return tr::over(state,backdrop)*duration;
                };
                const auto* donor=previous&&(!lit||priorView)?&previous->terms:nullptr;
                const U term=terms.obtain(key(view),donor,key(priorView),compute,work.terms,work);
                seq.refs[r].part[c]=term;
                seq.old[r].part[c]=terms.prior(term);
            }
            length=0;w=0;sum[0]={};sum[1]={};
        };
        for(int j=0;j<N;++j){
            const auto& raw=get(j);
            const auto s=sweep::read(raw).screen;
            if(length&&!(s==state))close();
            if(!length){
                state=s;
                paint=std::bit_cast<Word>(std::array<std::uint16_t,4>{
                    raw.raw[0],raw.raw[1],raw.raw[2],raw.raw[3]});
            }
            if(s.a!=1){
                ++work.visible;
                const auto& x=lights[j];
                w+=tr::weight(x.alpha);
                sum[0]+=x.base;sum[1]+=x.edit;
            }
            ++length;
        }
        close();
        publish(i,seq,previous,work);
    }

    void publish(int i,const Sequence& seq,const Cache* prev,Work& work){
        work.runs+=seq.n;
        const U first=prev?prev->offset[i]:0,end=prev?prev->offset[i+1]:0;
        bool held[2]={bool(prev),bool(prev)};
        U pos=0,start=0,p=first;
        size_t aligned=0,alignedViews=0,priorTerms=0,priorViews=0,viewsHere=0;
        size_t both=0,litBoth=0;
        for(int r=0;r<seq.n;++r){
            const auto ref=seq.refs[r];
            if(order.size()==order.capacity()){
                const auto n=order.capacity()*sizeof(Ref);
                work.relocated+=n;
                work.transient=std::max(work.transient,n);
            }
            order.push_back(ref);
            while(p<end&&start<pos){
                start+=prev->order[p++].length;
                ++work.advances;
            }
            // A match at the same start has the same duration by key.
            // Keep it distinct from borrowing another site's equal term.
            const bool match=p<end&&start==pos;
            if(match)++work.oldRefs;
            viewsHere+=2*seq.lit[r];
            priorViews+=seq.priorLit[r];
            const auto before=aligned;
            for(int c=0;c<2;++c){
                const U origin=seq.old[r].part[c];
                priorTerms+=origin!=0;
                if(match&&origin==prev->order[p].part[c]){
                    ++aligned;
                    alignedViews+=seq.lit[r];
                }else held[c]=false;
            }
            if(aligned==before+2){++both;litBoth+=seq.lit[r];}
            pos+=ref.length;
        }
        check(pos==N,"incomplete exposure");
        offset[i+1]=U(order.size());
        if(!held[0]||!held[1]){
            ++work.dirty; work.dirtyRuns+=seq.n; work.dirtyViews+=viewsHere;
            work.alignedBoth+=both; work.alignedLitBoth+=litBoth;
            work.aligned+=aligned; work.alignedViews+=alignedViews;
            work.priorTerms+=priorTerms; work.priorViews+=priorViews;
        }

        auto& dst=out.data[i];
        for(int c=0;c<2;++c){
            auto& linear=c?dst.edit:dst.base;
            auto& codes=c?dst.codes.edit:dst.codes.base;
            if(held[c]){
                const auto& old=prev->out.data[i];
                linear=c?old.edit:old.base;
                codes=c?old.codes.edit:old.codes.base;
            }else{
                // Never subtract an old term or fold a suffix as a
                // subtotal. Re-add each weighted term in current order.
                ++work.folds;
                work.adds+=seq.n;
                linear={};
                for(int r=0;r<seq.n;++r)linear+=terms.value(seq.refs[r].part[c]);
                codes=tr::codes(linear);
            }
        }
    }
};

inline void build(Cache& dst,const nearby::Sample& sample,int f,const Cache* prior,Work& work){
    for(int j=0;j<N;++j)check(sample.src.tick(f,2*j+1)==
        (200+f)*sweep::duration+(2*j+1)*(sweep::duration/48),"wrong stock midpoint");
    for(int i=0;i<sweep::count;++i){
        dst.site(i,[&](int j)->const auto&{return sample.src.at(i,f,2*j+1);},
                 sample.light[f][i],prior,work);
    }
    check(work.runs==dst.order.size()&&work.pixels==sweep::count&&
          work.terms.calls==2*work.runs&&work.views.calls<=work.terms.calls&&
          work.aligned<=work.priorTerms&&work.alignedViews<=work.priorViews&&
          2*work.alignedBoth<=work.aligned&&2*work.alignedLitBoth<=work.alignedViews&&
          work.views.fresh+work.priorViews<=work.dirtyViews&&
          work.terms.fresh+work.priorTerms<=2*work.dirtyRuns,
          "incremental film accounting");
}

inline void report(int r,int f,const Cache& dst,const Work& b,size_t held){
    // These are logical operand sizes and capacities, not measured
    // traffic or process memory. A view counts ONE AgX RGB evaluation.
    const size_t poses=b.pixels*N;
    auto memo=[&](const char* name,const Memo& m,const Meter& bill){
        check(bill.calls==bill.local+bill.fromPrior+bill.fresh&&
              m.entries.size()==bill.fromPrior+bill.fresh,"incremental memo accounting");
        std::cout<<"incrementTable r="<<r<<" frame="<<200+f<<" cold="<<!held<<" kind="<<name
                 <<" requests="<<bill.calls<<" local="<<bill.local<<" copied="<<bill.fromPrior
                 <<" fresh="<<bill.fresh<<" lookups="<<bill.probes<<" comparisons="<<bill.compares
                 <<" keyCompareBound_B="<<2*bill.compares*sizeof(Key)<<" donorValue_B="<<bill.fromPrior*sizeof(V)
                 <<" hashes="<<bill.probes+m.entries.size()<<" headReadBound_B="<<(bill.probes+m.entries.size())*sizeof(U)
                 <<" headWrites_B="<<m.entries.size()*sizeof(U)
                 <<" entryWrite_B="<<m.entries.size()*sizeof(Memo::Entry)
                 <<" heads_B="<<sizeof(m.heads)<<" capacity_B="<<m.heap()<<'\n';
    };
    memo("film",dst.views,b.views);
    memo("term",dst.terms,b.terms);
    std::cout<<"increment24 r="<<r<<" frame="<<200+f<<" cold="<<!held
             <<" sites="<<b.pixels<<" poses="<<poses<<" comparisons="<<poses-b.pixels
             <<" lightAdds="<<b.visible<<" runs="<<b.runs<<" stockViews="<<b.views.calls
             <<" dirtySites="<<b.dirty<<" dirtyRuns="<<b.dirtyRuns
             <<" alignedBothRuns="<<b.alignedBoth<<" alignedLitBothRuns="<<b.alignedLitBoth
             <<" dirtyViews="<<b.dirtyViews<<" alignedTerms="<<b.aligned
             <<" alignedViews="<<b.alignedViews<<" priorTermsDirty="<<b.priorTerms
             <<" priorViewsDirty="<<b.priorViews<<" newViews="<<b.views.fresh
             <<" newTerms="<<b.terms.fresh<<" heldColours="<<2*b.pixels-b.folds
             <<" refolds="<<b.folds<<" orderedAdds="<<b.adds<<'\n';
    const size_t picture=dst.out.data.capacity()*sizeof(Image::Site);
    const size_t scratch=sizeof(Sequence)+2*sizeof(ink::State)+3*sizeof(V)+sizeof(Work);
    std::cout<<"incrementStorage r="<<r<<" frame="<<200+f<<" cold="<<!held
             <<" ticks_B="<<N*sizeof(int64_t)<<" raw_B="<<poses*16
             <<" paintKey_B="<<b.runs*sizeof(Word)<<" toneRead_B="<<b.litComposites*sizeof(V)
             <<" light_B="<<b.visible*(2*sizeof(V)+sizeof(double))
             <<" priorRefRead_B="<<(b.advances+2*b.oldRefs)*sizeof(U)
             <<" priorOffsetRead_B="<<(held?2*b.pixels*sizeof(U):0)
             <<" offsetsWritten_B="<<b.pixels*sizeof(U)<<" orderWrite_B="<<dst.order.size()*sizeof(Ref)
             <<" contributionRead_B="<<b.adds*sizeof(V)
             <<" heldRead_B="<<(2*b.pixels-b.folds)*2*sizeof(V)
             <<" pictureWrite_B="<<b.pixels*sizeof(Image::Site)
             <<" relocated_B="<<b.relocated<<" prior_B="<<held<<" picture_B="<<picture
             <<" remainingCache_B="<<dst.bytes()-picture<<" retained_B="<<dst.bytes()
             <<" namedScratch_B="<<scratch<<" growthExtraBound_B="<<b.transient
             <<" phaseBound_B="<<held+dst.bytes()+b.transient+scratch<<'\n';
}

inline void exact(const Image::Site& a,const Image::Site& b){
    check(same(a.base,b.base)&&same(a.edit,b.edit)&&same(a.codes.base,b.codes.base)&&
          same(a.codes.edit,b.codes.edit),"incremental run changed a component");
}

// Compare with the original chronological resolver, never an algebraic
// rearrangement. These controls use the same half-to-State conversion as
// the panel, including tap-only changes which can split a highlight.
inline void controls(){
    using Slab=std::array<pqbeam::Record,N>;
    using Lights=nearby::Lights;
    auto reference=[](const Slab& screen,const Lights& lights){
        ink::TimeRuns tape(N);
        ink::TimeBill bill;
        for(int j=0;j<N;++j)tape.add(sweep::read(screen[j]).screen,lights[j],bill);
        return Image::Site{tape.finish(bill),tape.closedBase,tape.closedEdit};
    };
    auto compare=[&](const Slab& a,const Lights& x,const Slab& b,const Lights& y,auto verify){
        Cache donor,next;
        Work first,edit;
        donor.site(0,[&](int j)->const auto&{return a[j];},x,nullptr,first);
        next.site(0,[&](int j)->const auto&{return b[j];},y,&donor,edit);
        exact(donor.out.data[0],reference(a,x));
        exact(next.out.data[0],reference(b,y));
        verify(first,edit);
    };
    Slab raw{};
    Lights light{};
    for(int j=0;j<N;++j){
        light[j].alpha=1;
        light[j].base=light[j].edit={.25,.5,1};
        raw[j].raw[3]=0x3800; // half covered
        if(j>=8&&j<16)raw[j].raw[4]=0x3c00;
    }
    light[10].base.x=16;
    auto edit=light;
    edit[10].edit.y=12; // change only the edit colour of the middle run
    compare(raw,light,raw,edit,[](const Work& a,const Work& b){
        check(a.runs==3&&b.dirty==1&&b.aligned==5&&b.views.fresh==1&&b.folds==1,
              "lost independent run or colour");
    });
    auto merged=raw;
    for(auto& r:merged)r.raw[4]=0;
    auto splice=[](const Work& a,const Work& b){
        check(a.runs!=b.runs&&b.dirty==1,"tap-only split or merge missed");
    };
    compare(raw,light,merged,light,splice);
    compare(merged,light,raw,light,splice);
    auto paint=raw;
    for(int j=8;j<16;++j)paint[j].raw[0]=0x3400;
    compare(raw,light,paint,light,[](const Work&,const Work& b){
        check(b.dirty==1&&b.aligned==4&&!b.views.fresh&&b.terms.fresh,
              "tone-only reuse missed");
    });
    // Same multiset of terms, different left-to-right accumulation.
    for(auto& r:paint)r.raw[3]=0x3c00;
    for(int j=0;j<N;++j)paint[j].raw[0]=j==0?0x3c00:(j%2?1:2);
    auto reversed=paint;
    std::reverse(reversed.begin(),reversed.end());
    compare(paint,light,reversed,light,[](const Work&,const Work& b){
        check(b.dirty==1&&b.runs==N&&!b.views.calls&&!b.terms.fresh,"reordered runs");
    });
    Lights sky{};
    compare(merged,sky,merged,light,[](const Work& a,const Work& b){
        check(a.views.calls==0&&b.views.fresh==2&&b.dirty==1,"sky acquired light");
    });
    compare(merged,light,merged,light,[](const Work&,const Work& b){
        check(!b.dirty&&!b.folds&&!b.views.fresh&&!b.terms.fresh,"unchanged site recomputed");
    });
    auto partial=light;
    for(auto& x:partial){
        x.alpha=.5;x.base=x.base*.5;x.edit=x.edit*.5;
    }
    compare(merged,light,merged,partial,[](const Work&,const Work& b){
        check(!b.views.fresh&&b.terms.fresh==2&&b.folds==2,"lost sky fraction");
    });
    // Equal exact-real totals, but summing the two half-ULPs first
    // changes the actual normalized operand. Never sort the radiances.
    Lights round{};
    for(auto& x:round)x.alpha=1;
    round[0].base.x=1;
    round[1].base.x=round[2].base.x=0x1p-53;
    auto other=round;
    std::swap(other[0],other[2]);
    compare(merged,round,merged,other,[](const Work&,const Work& b){
        check(b.views.fresh==1&&b.folds==1,"chronological sum collapsed");
    });
    std::cout<<"incrementControls taps=1 split=1 merge=1 colourOnly=1 paintOnly=1"
             <<" order=1 sky=1 held=1 fraction=1 halfUlp=1 exact=1\n";
}
} // namespace room::refine::increment_detail

namespace room::refine {
inline void increment(int r,int f,const nearby::Sample& prior,const nearby::Sample& now){
    namespace inc=increment_detail;
    check(r>=1&&r<=5&&f>=0&&f<2,"incremental version");
    if(r==1&&!f)inc::controls();
    inc::Cache old;
    {
        inc::Work cold;
        inc::build(old,prior,f,nullptr,cold);
        inc::report(r,f,old,cold,0);
    }
    inc::Cache current;
    inc::Work update;
    inc::build(current,now,f,&old,update);
    inc::report(r,f,current,update,old.bytes());

    // Both versions are sealed. The image oracles first enter here.
    old.out.compare(prior.images[f]);
    current.out.compare(now.images[f]);
    std::cout<<"incrementExact r="<<r<<" frame="<<200+f
             <<" priorComponents="<<12*sweep::count<<" newComponents="<<12*sweep::count
             <<" auditRead_B="<<4*sweep::count*sizeof(Image::Site)<<" mismatches=0\n";
}
} // namespace room::refine
