#include "compact.h"

int main(int argc,char** argv)try{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::cout<<std::setprecision(15);
    room::check(argc==6||argc==7,"expected COLD PATCH1 PATCH2 FRESH1 FRESH2 [NEW_PREVIEW_DIR]");
    room::revision::checkControls();
    room::revision::refillControls();
    room::revision::lightControls();
    pqbeam::storeControls();
    room::chain::checkControls();
    const room::World w(std::cin);
    room::chain::Audit a,b,c;
    room::chain::Resident state(argv[1]);
    room::chain::start(w,state,a);
    state.seal("A");
    room::chain::update(w,state,b,argv[2],"B");
    state.seal("B");
    const room::chain::Resident savedB(state); // deep copy for audit only
    room::chain::update(w,state,c,argv[3],"C");
    state.seal("C");
    std::cout<<"compactAuditOnly snapshotB="<<savedB.bytes()
             <<" masksB="<<b.maskBytes()<<" masksC="<<c.maskBytes()<<std::endl;
    if(argc==7){
        room::check(std::filesystem::create_directory(argv[6]),"need new preview directory");
        room::chain::preview(savedB,"B",argv[6]);
        room::chain::preview(state,"C",argv[6]);
    }
    room::chain::verify(w,argv[1],argv[4],argv[5],savedB,state,a,b,c);
    std::cout<<"PASS compact sites="<<state.source.size()<<" revisions=2\n";
}catch(const std::exception& e){
    std::cerr<<"FAIL classroom compact: "<<e.what()<<'\n';
    return 1;
}
