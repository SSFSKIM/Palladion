#pragma once
namespace residual {
struct Local {
    FlagBill bill;
    void controls(){}
    bool classify(const Camera& c,Pixel p,const vector<Face>& faces){
        return diversity::classify(c,p,faces,bill);
    }
    void print()const{
        curved::insist(!bill.sortTests,"per-query edge sort remains");
    }
};
} // namespace residual
