#include "../outlines/sample.h"
#include <random>
#include "../projection/search.h"
#include "pattern.cpp"
namespace t0=palladion::render::tier0;
#include "../screen/classes.h"
#include "tree.h"
#include "motion.h"
#include "colour.h"
#include "bound.h"
#include "orbit.h"

void check() {
    // One binary16 ULP above 1/4 in premultiplied encoded colour. Every
    // pose has identical opacity, label coverage and point alphas.
    Stream a,b;
    for(int j=0;j<8;++j) {
        a[j]={.25,.5,0x55555555u,5,j<4?.015625:12.};
        b[j]=a[j];
        if(j>=4) b[j].pm+=1./4096;
    }
    I calls=0;
    double split=active(b,calls);
    double held=active(a,calls);
    double change=abs(blend(b,calls)-blend(a,calls));
    cout<<"held="<<held<<" split="<<split<<" blendedDelta="<<change<<endl;
    if(abs(split-held)<10 || change>.1) throw runtime_error("exposure jumps on one half step");
    // A disjoint swap must keep its hard separation. The two halves
    // have the same PM and equal counts, but no exposed point in common.
    for(int j=4;j<8;++j) {a[j].field=0xaaaaaaaau;a[j].b=10;}
    double direct=active(a,calls),other=blend(a,calls);
    if(abs(other-direct)>1e-8 || abs(other-held)<10) throw runtime_error("pooled disjoint supports");
    reverse(a.begin(),a.end());
    if(abs(blend(a,calls)-other)>1e-8) throw runtime_error("asymmetric split");
}
int main(int argc,char** argv) {
    cout<<setprecision(8);
    try {
        if(argc!=2) return 2;
        string stage=argv[1];
        if(stage=="check") check();
        else if(stage=="motion") trials();
        else if(stage=="colour") colour();
        else if(stage=="limits") limits();
        else if(stage=="orbit") orbitStudy();
        else if(stage=="dense") denseOrbit();
        else return 2;
    } catch(const exception& e) {cerr<<e.what()<<endl;return 1;}
}
