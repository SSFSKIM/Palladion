// Pair-local only: validated SDK snapshots, one package and resolver,
// identical view and render settings. Compare fields, not FlatBuffer
// placement or a digest. Unlike a colour-only key, include entity.
#pragma once
#include "event_check.h"
#include "palladion/render/tier0/overlay.h"
#include <bit>
#include <cstring>
#include <span>

namespace palladion::render::tier0 {
// The same overlay.cpp with a SHA-guarded iteration domain.
void event_lists(std::span<const schema::OverlayStep* const> events,
                 const schema::FrameSnapshot&,int,int,const PathResource&,float,OverlayLists&);
}

namespace pqevent {
namespace s=palladion::schema;
namespace t=palladion::render::tier0;
static_assert(s::Geometry2D::MAX==s::Geometry2D::InlinePath&&
              s::Paint2D::MAX==s::Paint2D::SolidPaint);

struct Proof {
    size_t pairs=0,ordinals=0,fields=0,vectors=0;
    template<class T> bool fixed(const T* a,const T* b){
        if(!a||!b)return a==b;
        fields+=2*sizeof(T);
        return std::memcmp(a,b,sizeof(T))==0;
    }
    template<class V> bool array(const V* a,const V* b,size_t width){
        const size_t n=a?a->size():0,m=b?b->size():0;
        fields+=8;
        if(n!=m||!n)return n==m;
        vectors+=2*n*width;
        return std::memcmp(a->Data(),b->Data(),n*width)==0;
    }
    static uint32_t word(float f){return std::bit_cast<uint32_t>(f);}
    bool geometry(const s::Draw2D& a,const s::Draw2D& b){
        ++ordinals;
        fields+=4;
        if(a.geometry_type()!=b.geometry_type()||a.fill_rule()!=b.fill_rule()||
           !fixed(a.transform(),b.transform())||!fixed(a.scene_map(),b.scene_map()))return false;
        const auto* l=a.stroke();const auto* r=b.stroke();
        if(bool(l)!=bool(r))return false;
        if(l){
            fields+=20;
            if(word(l->width())!=word(r->width())||l->join()!=r->join()||l->cap()!=r->cap()||
               word(l->miter_limit())!=word(r->miter_limit()))return false;
        }
        if(auto x=a.geometry_as_PathGeometry())
            return fixed(x->path(),b.geometry_as_PathGeometry()->path());
        const auto* x=a.geometry_as_InlinePath();
        const auto* y=b.geometry_as_InlinePath();
        return x&&y&&array(x->verbs(),y->verbs(),1)&&array(x->points(),y->points(),sizeof(s::Vec2f));
    }
    bool paint(const s::Draw2D& a,const s::Draw2D& b){
        fields+=10;
        const auto* l=a.paint_as_SolidPaint();const auto* r=b.paint_as_SolidPaint();
        return l&&r&&word(a.opacity())==word(b.opacity())&&fixed(l->color(),r->color());
    }
    bool same(const s::OverlayStep& a,const s::OverlayStep& b){
        ++pairs;fields+=8;
        const auto* x=a.draws();const auto* y=b.draws();
        const auto n=x?x->size():0;
        if(n!=(y?y->size():0))return false;
        for(uint32_t k=0;k<n;++k){
            const auto& l=*x->Get(k);const auto& r=*y->Get(k);
            fields+=8;
            if(l.entity()!=r.entity()||!geometry(l,r)||!paint(l,r))return false;
        }
        return true;
    }
};

// After seal, price a possible same-ordinal geometry cache only on
// transitions not already absorbed by whole-pose suppression. Updated
// paints and owners would have to be bound independently. An ordinal
// miss is conservative. Expanded points are not flattened segments.
inline void census(int frame,const s::FrameSnapshot& snap,const t::OverlayLists& lists){
    const auto* steps=snap.overlay()->steps();
    Proof whole,draw;
    size_t transitions=0,compared=0,matched=0,stroke=0,strokeHits=0,points=0,hits=0;
    size_t samePaint=0,sameEntity=0;
    for(uint32_t j=1;j<steps->size();++j){
        const auto& a=*steps->Get(j-1);const auto& b=*steps->Get(j);
        if(whole.same(a,b))continue;
        ++transitions;
        const auto* old=a.draws();
        const auto& expanded=lists.steps.at(j).draws;
        for(uint32_t k=0;k<expanded.size();++k){
            ++compared;
            const auto& now=*b.draws()->Get(k);
            stroke+=now.stroke()!=nullptr;
            const size_t n=expanded[k].path->points().size();
            points+=n;
            if(!old||k>=old->size()||!draw.geometry(*old->Get(k),now))continue;
            ++matched;hits+=n;
            strokeHits+=now.stroke()!=nullptr;
            samePaint+=draw.paint(*old->Get(k),now);
            draw.fields+=8;
            sameEntity+=old->Get(k)->entity()==now.entity();
        }
    }
    std::cout<<"eventCensus frame="<<frame<<" changes="<<transitions<<" draws="<<compared
             <<" geometry_hits="<<matched<<" strokes="<<stroke<<" stroke_hits="<<strokeHits
             <<" expanded_points="<<points<<" hit_points="<<hits<<" same_paint="<<samePaint
             <<" same_entity="<<sameEntity<<" field_B="<<draw.fields<<" vector_B="<<draw.vectors<<'\n';
}
} // namespace pqevent
