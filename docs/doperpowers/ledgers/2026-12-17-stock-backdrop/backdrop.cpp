// Mesh backdrop only at sites supplied by the 9af172a26 overlay census.
// Keep four lanes separate throughout. No overlay reconstruction.
#include "../2026-12-17-shot-ggx/world.h"

constexpr double sx[]={.375,.875,.125,.625},sy[]={.125,.375,.625,.875};
struct Ray {
    Film centre{},point{};
    vector<int> order;
    V code{};
};
struct Span {
    double light=0,weight=0,code=0,point=0,bytes=0;
    bool changed=false;
    void compare(const Ray& a,const Ray& b){
        auto quant=[](double u){return round(u);};
        light=max(light,peak(a.centre.L-b.centre.L));
        weight=max(weight,abs(a.centre.w-b.centre.w));
        code=max(code,peak(a.code-b.code));
        point=max(point,peak(a.point.code()-b.point.code()));
        bytes=max(bytes,peak(each(a.code,quant)-each(b.code,quant)));
        changed|=a.order!=b.order;
    }
    void report()const{
        cout<<light<<"/"<<weight<<"/"<<code<<"/"<<bytes<<"/"<<point<<"/"<<changed;
    }
};
struct Check {
    int collections=0,tests=0,hits=0,visible=0;
    double zError=0,normalError=0,lightingError=0;
    Span all;
    void site(const World& w,int frame,int x,int y,int after){
        Ray r[32];
        vector<Face> faces;
        Stack stack,control;
        for(int k=0;k<8;k++){
            Camera cam(w,320,frame+k/16.);
            cam.collect(x,y,faces);++collections;
            V centre=cam.ray(x+.5,y+.5);
            for(int j=0;j<4;j++){
                V dir=cam.ray(x+sx[j],y+sy[j]);
                stackAt(faces,dir,false,stack);
                stackAt(faces,dir,true,control);
                assert(stack.size()==control.size());
                tests+=faces.size();hits+=stack.size();
                Ray& q=r[4*k+j];
                double trans=1;
                for(size_t i=0;i<stack.size();i++){
                    auto a=stack[i],b=control[i];
                    assert(a.at==b.at);
                    zError=max(zError,abs(a.z-b.z));
                    normalError=max(normalError,peak(a.normal-b.normal));
                    if(!trans)continue;
                    ++visible;
                    auto& face=faces[a.at];
                    auto m=face.draw->m;
                    q.order.push_back(face.front?a.draw:-a.draw);
                    V n{};
                    double z=face.plane(centre,n,true);
                    assert(z>0);
                    double weight=trans*m.opacity;
                    q.centre.add({shade(m,n,normalize(centre)*(-1)).total(),1},weight);
                    q.point.add({shade(m,b.normal,normalize(dir)*(-1)).total(),1},weight);
                    trans*=1-m.opacity;
                }
                q.code=q.centre.code();
                lightingError=max(lightingError,peak(q.code-q.point.code()));
            }
        }
        Span any,space,time,boundary,across;
        for(int a=0;a<32;a++)for(int b=a+1;b<32;b++){
            any.compare(r[a],r[b]);all.compare(r[a],r[b]);
            if(a/4==b/4)space.compare(r[a],r[b]);
            if(a%4==b%4)time.compare(r[a],r[b]);
            if(a/4==after-1&&b/4==after){
                across.compare(r[a],r[b]);
                if(a%4==b%4)boundary.compare(r[a],r[b]);
            }
        }
        cout<<"f "<<frame<<" xy "<<x<<","<<y<<" k "<<after-1<<"->"<<after<<" first";
        if(r[0].order.empty())cout<<" bg";
        for(auto id:r[0].order)cout<<" "<<id;
        auto v=r[0].code;
        cout<<" code "<<v.x<<","<<v.y<<","<<v.z<<" any ";any.report();
        cout<<" space "<<space.code<<" time "<<time.code<<" boundary ";boundary.report();
        cout<<" across ";across.report();cout<<"\n";
        if(any.changed){
            for(int k=0;k<8;k++){
                cout<<" k "<<k;
                for(int j=0;j<4;j++){
                    auto& q=r[4*k+j];cout<<" [";
                    for(auto id:q.order)cout<<id<<",";
                    cout<<"]:"<<q.code.x<<","<<q.code.y<<","<<q.code.z;
                }
                cout<<"\n";
            }
        }
    }
    void report()const{
        cout<<"withinSiteMax ";all.report();
        cout<<" collections "<<collections<<" testsPerMethod "<<tests<<" hits "<<hits
            <<" visible "<<visible<<" depthCheck "<<zError<<" normalCheck "<<normalError
            <<" centreVsPoint "<<lightingError<<endl;
        assert(collections==32*8&&zError<1e-6&&normalError<1e-6);
    }
};
int main(int argc,char** argv){
    if(argc!=2||string(argv[1])!="backdrop")return 2;
    cout<<setprecision(9);
    World w;
    Check check;
    for(int i=0;i<13;i++)for(int y:{173,174})check.site(w,7+9*i,25+23*i,y,5);
    for(int i=0;i<3;i++)for(int y:{173,174})check.site(w,22+36*i,64+92*i,y,3);
    check.report();
}
