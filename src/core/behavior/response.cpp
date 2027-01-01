#include "core/behavior/response.h"

namespace mapper::core::behavior {
double Curve::apply(double t)const{
    t=std::clamp(t,0.,1.);
    if(knots.empty()||t==0||t==1)return t;
    auto at=[&](double x){
        size_t i=1;
        while(i+1<knots.size()&&knots[i].x<x)++i;
        double u=(x-knots[i-1].x)/std::max(1e-8,knots[i].x-knots[i-1].x);
        if(!knots[i].smooth)return std::lerp(knots[i-1].y,knots[i].y,std::clamp(u,0.,1.));
        return response_segment::between(knots,i-1,u,!bounded&&i==1,!bounded&&i+1==knots.size(),bounded);
    };
    if(!inverse)return at(t);
    double lo=0,hi=1;
    for(int i=0;i<24;i++){
        double m=(lo+hi)/2;
        if(at(m)<t)lo=m;else hi=m;
    }
    return (lo+hi)/2;
}
}
