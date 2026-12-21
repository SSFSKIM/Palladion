#pragma once
// Synthetic overlay steps only. Same package, view, resource binding
// and render settings. No snapshot or stock builder in the predicate.
#include "palladion/ir/snapshot.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace pqevent {
namespace check_detail {
namespace s=palladion::schema;
using Bytes=std::vector<std::uint8_t>;
inline void require(bool ok,const char* reason){
    if(!ok)throw std::runtime_error(reason);
}
inline auto map(float dx){
    const float m[6]={1,0,0,1,dx,0};
    return std::make_unique<s::Affine2f>(flatbuffers::span<const float,6>(m));
}
inline void resource(s::Draw2DT& draw,std::uint8_t suffix){
    std::uint8_t bytes[32]{};
    bytes[0]=17;bytes[31]=suffix;
    s::PathGeometryT g;
    g.path=std::make_unique<s::Hash256>(flatbuffers::span<const std::uint8_t,32>(bytes));
    draw.geometry.Set(std::move(g));
}
inline auto draw(bool stroke){
    auto d=std::make_unique<s::Draw2DT>();
    d->entity=stroke?43:17;
    d->transform=map(0.f);
    d->opacity=.75f;
    s::SolidPaintT paint;
    paint.color=std::make_unique<s::Vec4f>(.25f,.5f,.75f,1.f);
    d->paint.Set(std::move(paint));
    if(stroke){
        resource(*d,9);
        d->scene_map=map(-0.f);
        d->stroke=std::make_unique<s::StrokeT>();
        d->stroke->width=.5f;
        d->stroke->join=s::LineJoin::Miter;
        d->stroke->cap=s::LineCap::Butt;
        d->stroke->miter_limit=4.f;
    }else{
        s::InlinePathT path;
        path.verbs={0,1,2,4};
        path.points={s::Vec2f(0,0),s::Vec2f(1,0),s::Vec2f(1,1),s::Vec2f(-0.f,1)};
        d->geometry.Set(std::move(path));
    }
    return d;
}
using Edit=void (*)(s::OverlayStepT&);
inline Bytes pack(Edit edit,bool defaults=true){
    s::OverlayStepT step;
    step.draws.push_back(draw(false));
    step.draws.push_back(draw(true));
    edit(step);
    flatbuffers::FlatBufferBuilder b;
    b.ForceDefaults(defaults);
    b.Finish(s::OverlayStep::Pack(b,&step));
    return Bytes(b.GetBufferPointer(),b.GetBufferPointer()+b.GetSize());
}
inline const s::OverlayStep& root(const Bytes& bytes){
    return *flatbuffers::GetRoot<s::OverlayStep>(bytes.data());
}
} // namespace check_detail

template<class Same>
inline void eventControls(Same same){
    namespace d=check_detail;
    namespace s=palladion::schema;
    using Step=s::OverlayStepT;
    auto none=[](Step&){};
    const auto a=d::pack(none),copy=d::pack(none),other=d::pack(none,false);
    const auto entity=d::pack([](Step& x){x.draws[1]->entity=0;});
    const auto empty=d::pack([](Step& x){x.draws.clear();});
    auto equal=[&](const d::Bytes& l,const d::Bytes& r){
        return same(d::root(l),d::root(r));
    };
    d::require(a!=other&&equal(a,copy)&&equal(a,other)&&equal(other,a),
               "event identity depends on storage or default encoding");
    d::require(equal(empty,d::pack([](Step& x){x.draws.clear();}))&&!equal(a,empty),
               "lost empty overlay");
    d::require(!equal(a,entity)&&!equal(entity,a),"borrowed an opening across an entity-only change");
    auto different=[&](d::Edit edit,const char* message){
        const auto b=d::pack(edit);
        d::require(!equal(a,b)&&!equal(b,a),message);
    };
    different([](Step& x){std::swap(x.draws[0],x.draws[1]);},"lost draw order");
    different([](Step& x){x.draws.pop_back();},"lost draw count");
    different([](Step& x){x.draws[0]->fill_rule=s::FillRule::EvenOdd;},"lost fill rule");
    different([](Step& x){x.draws[1]->opacity=std::nextafter(.75f,1.f);},"lost opacity bit");
    different([](Step& x){x.draws[0]->paint.AsSolidPaint()->color=
        std::make_unique<s::Vec4f>(.25f,.5f,.75f,.5f);},"lost paint alpha");
    different([](Step& x){x.draws[0]->transform=d::map(-0.f);},"lost transform zero sign");
    different([](Step& x){x.draws[1]->scene_map=d::map(+0.f);},"lost scene-map zero sign");
    different([](Step& x){x.draws[1]->scene_map.reset();},"lost scene-map presence");
    different([](Step& x){x.draws[1]->stroke.reset();},"lost stroke presence");
    different([](Step& x){x.draws[1]->stroke->width=std::nextafter(.5f,1.f);},"lost stroke width");
    different([](Step& x){x.draws[1]->stroke->cap=s::LineCap::Round;},"lost stroke cap");
    different([](Step& x){x.draws[1]->stroke->join=s::LineJoin::Bevel;},"lost stroke join");
    different([](Step& x){x.draws[1]->stroke->miter_limit=5.f;},"lost miter limit");
    different([](Step& x){d::resource(*x.draws[1],10);},"lost resource tail");
    different([](Step& x){d::resource(*x.draws[0],9);},"lost geometry variant");
    different([](Step& x){x.draws[0]->geometry.AsInlinePath()->points.back()=s::Vec2f(+0.f,1);},
              "lost inline point zero sign");
    different([](Step& x){x.draws[0]->geometry.AsInlinePath()->verbs.pop_back();},"lost close verb");
    different([](Step& x){
        auto& path=*x.draws[0]->geometry.AsInlinePath();
        path.verbs={0,2,1,4};
    },"lost inline topology");
    // Equality of the returning A with the first A cannot erase the
    // intervening owner and empty states. Preserve original slot indices.
    const std::array<const d::Bytes*,4> states{&a,&entity,&empty,&copy};
    unsigned changes=1;
    auto state=[&](int j)->const d::Bytes&{return *states[j<3?0:j<8?1:j<12?2:3];};
    for(int j=1;j<16;++j)if(!equal(state(j-1),state(j)))changes|=1u<<j;
    d::require(changes==0x1109u,"held or returning overlay event lost");
    std::cout<<"eventControls independent=1 defaults=1 entity=1 order=1 signedZero=1"
             <<" stroke=1 sceneMap=1 resource=1 inline=1 empty=1 starts=0,3,8,12\n";
}
} // namespace pqevent
