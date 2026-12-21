#pragma once
// Private equal-weight CPU study after classroom-ink/transfer.h.
// NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0);
// retain 01fd2283d:perf/c11/library/classroom/LICENSE.txt and AgX notice.
#include <bit>
#include <optional>

namespace room::ink {
struct TimeBill {
    long pixels=0,steps=0,comparisons=0,runs=0,opaque=0,clear=0,views=0;
    long expected=0,singletons=0,longest=0;
    RunBill audit8;
    void print(const char* label,long repeats=0)const{
        check(steps==expected&&comparisons+repeats==steps-pixels&&pixels<=runs&&runs<=steps&&
              views+opaque<=runs&&clear+opaque<=runs&&singletons<=runs&&
              audit8.steps==8*audit8.pixels&&audit8.pixels<=pixels,"time resolve accounting");
        std::cout<<"timeResolve "<<label<<" pixels="<<pixels<<" steps="<<steps
                 <<" comparisons="<<comparisons<<" runs="<<runs<<" singleton="<<singletons
                 <<" longest="<<longest<<" opaque="<<opaque<<" clear="<<clear
                 <<" skyOnly="<<runs-opaque-views<<" viewsPerColour="<<views
                 <<" repeats="<<repeats<<" checked8="<<audit8.pixels<<" audit8ViewsPerColour="<<audit8.views<<'\n';
    }
};

// The caller submits selected records in increasing time order, one
// stream per pixel, frame and arm. A pose can change the light without
// breaking the run. Only consecutive equal decoded stock tuples pool.
class TimeRuns {
    int samples,used=0,length=0;
    State current{};
    double w=0;
    V base{},edit{};
    std::optional<Runs> audit8;

    static bool exact(V a,V b){
        for(int k=0;k<3;++k)
            if(std::bit_cast<std::uint64_t>(a[k])!=std::bit_cast<std::uint64_t>(b[k]))return false;
        return true;
    }
    void close(TimeBill& bill,auto& view){
        namespace t=transfer_detail;
        ++bill.runs;
        bill.longest=std::max(bill.longest,long(length));
        bill.singletons+=length==1;
        bill.opaque+=current.a==1;
        bill.clear+=current.a==0;
        bill.views+=current.a!=1&&w>0;
        auto resolve=[&](V sum){
            if(current.a==1)return t::decode(current.o);
            V backdrop=t::sky()*(1-w/length);
            if(w>0)backdrop+=view(sum/w)*(w/length);
            return t::over(current,backdrop);
        };
        // Resolve the entire run before weighting; never resolve eight
        // at a time, even if the input arrives in eight-record chunks.
        double duration=double(length)/samples;
        closedBase+=resolve(base)*duration;
        closedEdit+=resolve(edit)*duration;
        length=0;w=0;base={};edit={};
    }

public:
    V closedBase{},closedEdit{};
    explicit TimeRuns(int n):samples(n){
        check(n>=1&&n<=128,"unsupported shutter count");
        if(n==8)audit8.emplace();
    }
    void add(const State& s,const Light& x,TimeBill& bill){
        add(s,x,bill,transfer_detail::film);
    }
    void add(const State& s,const Light& x,TimeBill& bill,auto& view){
        check(used<samples,"excess shutter step");
        if(audit8)audit8->add(s,x,bill.audit8);
        if(length){
            ++bill.comparisons;
            if(!(s==current))close(bill,view);
        }
        if(!length)current=s;
        if(s.a!=1){
            w+=transfer_detail::weight(x.alpha);
            base+=x.base;edit+=x.edit;
        }
        ++length;++used;++bill.steps;
    }
    Value finish(TimeBill& bill){return finish(bill,transfer_detail::film);}
    Value finish(TimeBill& bill,auto& view){
        check(used==samples&&length,"incomplete or closed shutter");
        close(bill,view);
        ++bill.pixels;bill.expected+=samples;
        Value v{transfer_detail::codes(closedBase),transfer_detail::codes(closedEdit)};
        if(audit8){
            auto old=audit8->finish(bill.audit8);
            check(exact(old.base,v.base)&&exact(old.edit,v.edit)&&
                  exact(audit8->closedBase,closedBase)&&exact(audit8->closedEdit,closedEdit),
                  "eight-step colour or linear drift");
        }
        return v;
    }
};

inline void timeControls(){
    namespace t=transfer_detail;
    V ink{.125,.5,.75};
    State a=state(ink,1,.5,3),b=state(ink,1,.5,12),cover=state(ink,1,1,15);
    Light x{},y{};
    x.alpha=.5;x.base={.125,.25,.5};x.edit={.5,.25,.125};
    y.alpha=1;y.base={8,4,2};y.edit={2,4,8};
    for(int n:{8,16,32,64,128}){
        // Explicit durations, not boundaries inferred via State equality.
        // A/B differ only in point alpha. The returning A must not merge.
        int first=n/4-1,second=n/2-first,last=n/2-2;
        TimeRuns r(n);
        TimeBill work;
        for(int i=0;i<first;++i)r.add(a,x,work);
        for(int i=0;i<second;++i)r.add(b,{},work);
        r.add(a,y,work);
        for(int i=0;i<last;++i)r.add(cover,y,work);
        r.add({}, {},work);
        auto v=r.finish(work);
        auto expected=[&](V u,V bright){
            V blend=t::over(a,(t::sky()+t::film(u*2))*.5)*first;
            blend+=t::over(b,t::sky())*second;
            blend+=t::over(a,t::film(bright));
            blend+=t::decode(ink)*last;
            return (blend+t::sky())/n;
        };
        auto l=expected(x.base,y.base),h=expected(x.edit,y.edit);
        check(work.runs==5&&work.opaque==1&&work.views==2&&work.clear==1&&
              work.comparisons==n-1&&peak(r.closedBase-l)<1e-13&&peak(r.closedEdit-h)<1e-13&&
              peak(v.base-t::codes(l))<1e-10&&peak(v.edit-t::codes(h))<1e-10,
              "wrong variable-duration run transfer");
        // A constant overlay with changing light must pool across the
        // entire shutter. With these dyadics both means are exact.
        TimeRuns all(n);
        TimeBill one;
        for(int i=0;i<n;++i)all.add({},i<n/2?x:y,one);
        all.finish(one);
        V mean=t::sky()*.25+t::film((x.base+y.base)/1.5)*.75;
        check(one.runs==1&&one.longest==n&&one.views==1&&peak(all.closedBase-mean)<1e-13,
              "exposure split into independent chunks");
    }
    TimeRuns shortRun(128);
    TimeBill work;
    for(int i=0;i<127;++i)shortRun.add({},x,work);
    bool rejected=false;
    try{shortRun.finish(work);}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"incomplete shutter accepted");
    std::cout<<"timeControls extents=8,16,32,64,128 pointSplit=1 returning=1 fullSpan=1 shortRejected=1"
             <<" streamBytes="<<sizeof(TimeRuns)<<" auditSlotBytes="<<sizeof(std::optional<Runs>)<<'\n';
}
} // namespace room::ink
