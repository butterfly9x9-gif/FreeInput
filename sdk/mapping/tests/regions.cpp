#include "core/geometry/regions.h"
#include <limits>

using namespace mapper::core::geometry;
int main(){
    Regions group;
    if(group.evaluate({}).directions||group.evaluate({0,-1}).directions!=1)return 1;
    if(group.evaluate({-1,1}).directions!=12)return 2;
    if(group.evaluate({std::numeric_limits<double>::infinity(),0}).gain)return 3;
    // Sector crossing zero, plus an overlapping direction.
    group.add({true,10,100,300,120,0});
    group.add({true,10,100,30,120,2});
    if(group.evaluate({.5,-.5}).directions!=3||group.evaluate({.01,0}).gain)return 4;
    if(group.evaluate({0,1}).directions||group.evaluate({1,0}).directions!=2)return 5;
    Regions quarter;
    quarter.add({true,0,100,0,90,0});
    if(quarter.evaluate({1,0}).gain||!quarter.evaluate({1,0},90).gain)return 6;
    Regions ring;
    ring.add({false,20,80});
    if(ring.evaluate({0,.2}).gain!=1||ring.evaluate({0,.8}).gain!=1)return 7;
    if(ring.evaluate({.9,0}).gain||ring.evaluate({.19,0}).gain)return 8;
    try{ring.add({false,40,40});return 9;}catch(const std::invalid_argument&){}
    if(!Region{}.whole()||Region{false,20,100}.whole()||Region{true}.whole())return 10;
}
