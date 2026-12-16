#include <gtest/gtest.h>
#include <cstring>
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/shaders/pld_shutter_trial_shaders.h"
#include "../../../../gpu/tests/builder.h"
#include "oracle.h"

namespace trial {
namespace gpu=palladion::gpu;
namespace tk=gpu::testkit;
using Trace=gpu::trace::TraceDevice;
using Report=array<U,10>;
using A=uint64_t;
struct Push {
    A spans,heads,refs,oldRefs,demand,result;
    U pixels,prefixSize,start,count,phase,capacity,prefixCap,reuse;
};
using Layout=shutter_trial::push::scatter::g;
static_assert(sizeof(Push)==Layout::size && offsetof(Push,reuse)==Layout::offset::reuse);

// Test-owned pass graph. One submission per complete attempt and no carry.
// The same preprojected stream feeds both arms; fresh revisits the prefix.
struct Kernels {
    shared_ptr<gpu::Pipeline> count,reserve,scatter,resolve;
    explicit Kernels(gpu::Device& d) {
        auto module=shutter_trial::scatter();
        auto get=[&](string name){return d.computePipeline({module,name,name});};
        count=get("csCount"); reserve=get("csReserve");
        scatter=get("csScatter"); resolve=get("csResolve");
    }
};
struct Answer {
    Report report{};
    vector<Picture> picture;
};
Report expected(const Input& in,bool share) {
    Report r{};
    r[8]=share?in.fixed.hits:0;
    for(U j=0;j<8;j++) r[j]=in.movers[j].hits+(share?0:in.fixed.hits);
    return r;
}
void submit(gpu::Device& d,Trace* trace,const Kernels& k,const Input& in,
            bool share,U a,U cap,Answer& out) {
    using gpu::testing::R,gpu::testing::W,gpu::testing::RW;
    constexpr U cs=gpu::kStageCompute;
    gpu::testing::Builder b;
    A data=in.spans.size()*sizeof(Span),laneBytes=in.pixels*16,output=in.pixels*sizeof(Picture);
    U stream=b.stream(data),demand=b.scratch(sizeof(Report)),image=b.scratch(output);
    U cur=b.scratch(laneBytes),ids=b.scratch(cap*4);
    U held=share?b.scratch(a*4):ids;
    U rb=b.readback(sizeof(Report)),picture=b.readback(output);
    b.fill(demand); b.fill(image);
    struct Phase { U step,first; };
    vector<Phase> phases;
    for(int z=share?-1:0;z<8;z++){
        U h=cur,ref=z<0?held:ids;
        phases.push_back({z<0?8u:U(z),b.fill(h)});
        b.compute({{stream,R,cs},{h,RW,cs}});
        b.compute({{h,RW,cs},{demand,RW,cs}});
        b.compute({{stream,R,cs},{h,RW,cs},{demand,R,cs},{ref,W,cs}});
        if(z>=0 && share) b.compute({{stream,R,cs},{h,R,cs},{ref,RW,cs},{demand,R,cs},
                                 {image,RW,cs},{held,R,cs}});
        else b.compute({{stream,R,cs},{h,R,cs},{ref,RW,cs},{demand,R,cs},{image,RW,cs}});
    }
    U reportCopy=b.copy(demand,rb),outputCopy=b.copy(image,picture);
    auto g=b.build();
    auto f=tk::admit(d,g);
    ASSERT_TRUE(f);
    auto bytes=f->stream(g.slots[stream].key,data);
    ASSERT_EQ(bytes.size(),data);
    memcpy(bytes.data(),in.spans.data(),data);
    auto rec=d.record(f,g);
    auto list=rec->list(0);
    ASSERT_TRUE(list)<<rec->refusal();
    ASSERT_TRUE(list->fill(0,0,sizeof(Report),0));
    ASSERT_TRUE(list->fill(1,0,output,0));
    for(auto [step,first]:phases){
        ASSERT_TRUE(list->fill(first,0,laneBytes,0));
        bool fixed=step==8;
        Batch batch=fixed?in.fixed:in.movers[step];
        U lead=share?0:in.fixed.size;
        auto dispatch=[&](U at,gpu::Pipeline* pipe,U items){
            auto e=list->compute(first+at);
            ASSERT_TRUE(e)<<rec->refusal();
            Push p{0,0,0,0,0,0,in.pixels,lead,batch.start,batch.size+lead,
                   step,fixed?a:cap,a,U(share && !fixed)};
            if(at==2) {
                p.heads=e->address(0); p.demand=e->address(1);
            } else {
                p.spans=e->address(0); p.heads=e->address(1);
                if(at==3) { p.demand=e->address(2); p.refs=e->address(3); }
                if(at==4) {
                    p.refs=e->address(2); p.demand=e->address(3);
                    p.result=e->address(4);
                    if(p.reuse) p.oldRefs=e->address(5);
                }
            }
            e->dispatch(pipe,&p,sizeof p,max(1u,(items+63)/64));
            e->end();
        };
        ASSERT_NO_FATAL_FAILURE(dispatch(1,k.count.get(),batch.size+lead));
        ASSERT_NO_FATAL_FAILURE(dispatch(2,k.reserve.get(),in.pixels));
        ASSERT_NO_FATAL_FAILURE(dispatch(3,k.scatter.get(),batch.size+lead));
        ASSERT_NO_FATAL_FAILURE(dispatch(4,k.resolve.get(),in.pixels));
    }
    ASSERT_TRUE(list->copy(reportCopy,0,0,sizeof(Report)));
    ASSERT_TRUE(list->copy(outputCopy,0,0,output));
    ASSERT_TRUE(list->end())<<rec->refusal();
    // Trace executes no code. Inject counts only; never seed a picture.
    if(trace) {
        auto slots=trace->bytes(*rec,rb);
        auto r=expected(in,share);
        ASSERT_EQ(slots.size(),sizeof r);
        memcpy(slots.data(),r.data(),sizeof r);
    }
    bool copied=false;
    rec->onSegment([&](gpu::SegmentEvent& ev){
        if(ev.completion().outcome!=gpu::Outcome::Completed) return;
        auto header=rec->readback(rb),result=rec->readback(picture);
        if(header.size()!=sizeof(Report) || result.size()!=output) return;
        memcpy(out.report.data(),header.data(),sizeof(Report));
        copied=true;
        if(trace || out.report[9] || out.report[8]>a ||
           *max_element(out.report.begin(),out.report.begin()+8)>cap) return;
        out.picture.resize(in.pixels);
        memcpy(out.picture.data(),result.data(),output);
    });
    gpu::SegmentRef ref{rec,0};
    auto serial=d.submit({&ref,1});
    ASSERT_NE(serial,0u)<<rec->refusal();
    if(trace) trace->completeAll();
    auto result=d.wait(serial);
    ASSERT_EQ(result.outcome,gpu::Outcome::Completed);
    ASSERT_TRUE(copied);
    auto need=d.need(g);
    cout<<(trace?"trace":"native")<<" shared="<<share<<" cap="<<a<<"+"<<cap
        <<" passes="<<g.passes.size()<<" scratch="<<need.scratch<<" stream="<<need.stream
        <<" readback="<<need.readback<<" total="<<need.total()<<endl;
    f->release();
}
void compareOutput(const vector<Picture>& pic,const Oracle& ref) {
    ASSERT_EQ(pic.size(),ref.picture.size());
    for(U i=0;i<pic.size();i++){
        if(pic[i]!=ref.picture[i]){
            auto x=bit_cast<array<U,8>>(pic[i]),y=bit_cast<array<U,8>>(ref.picture[i]);
            FAIL()<<"word mismatch pixel "<<i<<" got "<<::testing::PrintToString(x)
                  <<" expected "<<::testing::PrintToString(y);
        }
    }
}
void exercise(gpu::Device& d,Trace* trace) {
    Kernels k(d);
    ASSERT_TRUE(k.count && k.reserve && k.scatter && k.resolve);
    vector<Picture> moving;
    for(string name:{"deep","movers","frozen"}){
        SCOPED_TRACE(name);
        Input in=name=="deep"?deep():scene(17,name=="frozen");
        Oracle oracle(in); // certify per-lane bound even on trace
        ASSERT_LE(oracle.peak,limit);
        ASSERT_LT(in.spans.size(),1u<<24);
        cout<<"case="<<name<<" layers="<<oracle.peak<<" ties="<<oracle.ties
            <<" hidden="<<oracle.hidden<<" late="<<oracle.late<<endl;
        if(name=="deep"){
            ASSERT_EQ(oracle.peak,74u);
            ASSERT_EQ(oracle.picture.front().id,1u);
            ASSERT_EQ(oracle.picture.front().count,74u*8);
        }
        for(bool share:{false,true}) {
            SCOPED_TRACE(share);
            Report full=expected(in,share);
            ASSERT_LT(*max_element(full.begin(),full.end()),1u<<24);
            U a=full[8],b=in.cap(share);
            if(share && name=="movers"){
                // A real accepted prefix but a condemned later phase.
                Answer partial;
                ASSERT_NO_FATAL_FAILURE(submit(d,trace,k,in,true,a,b-1,partial));
                ASSERT_EQ(partial.report,full);
                ASSERT_TRUE(partial.picture.empty());
            }
            Answer first;
            ASSERT_NO_FATAL_FAILURE(submit(d,trace,k,in,share,a-U(a>1),b-U(b>1),first));
            ASSERT_EQ(first.report,full);
            ASSERT_TRUE(first.picture.empty());
            Answer retry;
            U need=max(1u,*max_element(first.report.begin(),first.report.begin()+8));
            ASSERT_NO_FATAL_FAILURE(submit(d,trace,k,in,share,first.report[8],need,retry));
            ASSERT_EQ(retry.report,full);
            if(!trace) ASSERT_NO_FATAL_FAILURE(compareOutput(retry.picture,oracle));
            else ASSERT_TRUE(retry.picture.empty());
            if(share && name=="movers") moving=trace?oracle.picture:retry.picture;
            if(share && name=="frozen") {
                auto& image=trace?oracle.picture:retry.picture;
                ASSERT_EQ(moving.size(),image.size());
                U different=0;
                for(U i=0;i<image.size();i++){
                    ASSERT_EQ(image[i].id,moving[i].id);
                    different+=image[i].code!=moving[i].code;
                }
                ASSERT_GT(different,0u);
                cout<<"frozenCodes="<<different<<endl;
            }
            ASSERT_TRUE(tk::noErrors(d));
        }
    }
}
TEST(Shutter,Trace){
    auto trace=Trace::create(gpu::DeviceClass::VulkanCore);
    ASSERT_TRUE(trace);
    ASSERT_FALSE(tk::runsKernels(trace->device()));
    ASSERT_NO_FATAL_FAILURE(exercise(trace->device(),trace.get()));
}
TEST(Shutter,DISABLED_Device){
    ASSERT_EQ(tk::executor(),"vulkan");
    ASSERT_STREQ(getenv("PALLADION_SHUTTER_VALIDATION"),"booked-l4");
    PLD_GPU_OPEN(d,tk::options());
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    ASSERT_TRUE(d->validationState().api);
    ASSERT_TRUE(tk::options().validation);
    tk::writeManifest(*d);
    ASSERT_NO_FATAL_FAILURE(exercise(*d,nullptr));
}
} // namespace trial
