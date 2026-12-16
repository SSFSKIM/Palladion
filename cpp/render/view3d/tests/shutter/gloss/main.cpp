#include "study.h"
#include "reuse.h"

void checks(){
    Material gray{{.2,.2,.2},{},1,.5};
    auto aligned=shade(gray,sun,sun);
    assert(abs(aligned.spec.x-3*.04/(4*kPi*.0625))<1e-10);
    auto dark=shade(gray,sun*(-1),sun*(-1));
    assert(dark.spec.x==0 && abs(dark.other.x-.08*(.96*.2+.04))<1e-10);
    assert(abs(Film{}.code().x-12.75)<1e-8);
}
void rayCheck(const World& world){
    Camera cam(world,320,17.);
    vector<Face> faces;
    Stack a,b;
    int hits=0;
    auto agree=[&](auto& u,auto& v){
        assert(u.size()==v.size());
        for(size_t j=0;j<u.size();j++){
            assert(u[j].draw==v[j].draw && abs(u[j].z-v[j].z)<1e-6);
            assert(peak(u[j].normal-v[j].normal)<1e-7);
            hits++;
        }
    };
    for(int i=0;i<8000;i++){
        int x=(i*139)%320,y=(i*67+i/320)%180;
        cam.collect(x,y,faces);
        V ray=cam.ray(x+.193,y+.537);
        stackAt(faces,ray,true,a);stackAt(faces,ray,false,b);agree(a,b);
        if(i<12){
            faces.clear();
            for(auto& pose:cam.poses) for(auto f:pose.d->faces) {
                Face t(pose,f);
                if(t.front || pose.d->m.opacity!=1) faces.push_back(t);
            }
            stackAt(faces,ray,true,b);agree(a,b);
        }
    }
    assert(hits>5000);
    cout<<"direct and plane hits="<<hits<<endl;
}
int main(int argc,char** argv){
    checks();
    World world;
    cout<<setprecision(8);
    if(argc==2 && string(argv[1])=="check") {prefixTest();rayCheck(world);checkTransport(world);}
    else if(argc==5 && string(argv[1])=="full") census(world,stoi(argv[2]),stoi(argv[3]),stoi(argv[4]));
    else if(argc==6 && string(argv[1])=="study") study(world,stoi(argv[2]),stoi(argv[3]),stoi(argv[4]),stoi(argv[5]));
    else if(argc==5 && string(argv[1])=="transport") transport(world,stoi(argv[2]),stoi(argv[3]),stoi(argv[4]));
    else if(argc==7 && string(argv[1])=="reuse")
        reuse(world,stoi(argv[2]),stoi(argv[3]),stoi(argv[4]),stoi(argv[5]),stoi(argv[6]));
    else return 2;
}
