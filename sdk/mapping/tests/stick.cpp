#include "core/mapping/stick_transform.h"

using namespace mapper::core::stick_transform;
int main(){
    Stick stick;
    stick.center={.1,0};
    stick.ends={1,.8,1,1};
    if(stick.evaluate({.1,0}).position.length()!=0)return 1;
    if(std::abs(stick.evaluate({.9,0}).output.x-1)>1e-10)return 2;
    stick={};
    stick.dead={20,10};
    stick.end={60,30};
    auto travel=stick.evaluate({.4,0});
    if(std::abs(travel.position.x-.25)>1e-10||std::abs(travel.output.x-.125)>1e-10)return 3;
    stick.shape=Shape::Ellipse;
    if(stick.evaluate({0,.1}).position.length()>1e-10)return 4;
    stick.shape=Shape::Axial;
    travel=stick.evaluate({.1,.55});
    if(travel.output.x||std::abs(travel.output.y-.5)>1e-10)return 5;
    stick.flipY=true;
    stick.set_domain(false,true,true,false);
    if(stick.end_stop!=180||stick.evaluate({0,-1}).output.y!=1)return 6;
    stick.set_domain(true,true,true,true);
    if(stick.end_stop)return 7;
}
