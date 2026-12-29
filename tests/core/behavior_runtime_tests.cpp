#include "core/behavior/digital.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::core::behavior;
using G=Gesture;
struct Trace: Sink{
    std::vector<Event> log;
    void emit(Event e) override {log.push_back(e);}
    void expect(std::initializer_list<Event> expected){
        if(log.size()!=expected.size())throw std::runtime_error("wrong edge count");
        for(auto it=expected.begin();it!=expected.end();++it){
            const auto& e=log[it-expected.begin()];
            if(e.at!=it->at||e.target!=it->target||e.down!=it->down||e.notches!=it->notches)
                throw std::runtime_error("wrong edge order/time");
        }
        log.clear();
    }
};
int main(){
    Trace t;
    auto frame=[&](DigitalRuntime& r,Time at,int x,int y=0){int v[]{x,y};r.sample(at*ms,v,t);};
    DigitalRuntime mixed({1,2,1,{{0,0,G::Press},{0,1,G::Hold,false,700*ms}},{{0,0}}});
    auto flags=[&](int first,int second){
        auto active=mixed.recognized();
        if(active.size()!=2 || active[0]!=first || active[1]!=second)
            throw std::runtime_error("wrong contributing subscriptions");
    };
    frame(mixed,0,1,1);flags(1,0);
    mixed.advance(700*ms,t);flags(1,1);
    frame(mixed,710,0,1);flags(0,1);
    mixed.disconnect(720*ms,t);flags(0,0);
    t.expect({{0,0,true},{720*ms,0,false}});
    DigitalRuntime hold({2,2,1,{{0,0,G::Press},{1,1,G::Press}},{{0,0},{1,0}}});
    frame(hold,0,1);frame(hold,10,1,1);frame(hold,11,0,1);frame(hold,30,0);
    t.expect({{0,0,true},{30*ms,0,false}});
    DigitalRuntime repeat({1,2,1,{{0,0,G::Press},{0,1,G::Press}},{{0,0,true,10}}});
    frame(repeat,0,1,1);frame(repeat,5,0,1);frame(repeat,8,0);repeat.advance(110*ms,t);
    frame(repeat,112,1);repeat.advance(4'000*ms,t);
    t.expect({{0,0,true},{50*ms,0,false},{100*ms,0,true},{112*ms,0,false}});
    frame(repeat,4100,0);frame(repeat,4110,1);repeat.disconnect(4120*ms,t);repeat.advance(5000*ms,t);
    t.expect({{4110*ms,0,true},{4120*ms,0,false}});
    DigitalRuntime release({1,2,1,{{0,0,G::Release,false,350*ms}},{{0,0}}});
    frame(release,0,1);frame(release,40,0);release.advance(390*ms,t);
    t.expect({{40*ms,0,true},{390*ms,0,false}});
    DigitalRuntime zones({2,2,2,{{0,0,G::Range,false,0,0,5000},{1,0,G::Range,false,0,5000,8000}},{{0,0},{1,1}}});
    frame(zones,0,0);frame(zones,1,20);frame(zones,2,5000);frame(zones,3,8000);frame(zones,4,8001);
    t.expect({{ms,0,true},{2*ms,0,false},{2*ms,1,true},{4*ms,1,false}});
    DigitalRuntime timed({3,2,3,{{0,0,G::Press,true},{1,0,G::Hold,false,400*ms},{2,0,G::Hold,false,650*ms}},{{0,0},{1,1},{2,2}}});
    frame(timed,0,1);timed.advance(700*ms,t);frame(timed,710,0);
    t.expect({{400*ms,1,true},{650*ms,2,true},{710*ms,1,false},{710*ms,2,false}});
    frame(timed,800,1);frame(timed,840,0);timed.advance(900*ms,t);
    t.expect({{840*ms,0,true},{841*ms,0,false}});
    DigitalRuntime pair({2,2,2,{{0,0,G::Press,true},{1,0,G::Double,false,200*ms}},{{0,0},{1,1}}});
    frame(pair,0,1);frame(pair,30,0);frame(pair,230,1);frame(pair,250,0);pair.advance(500*ms,t);
    t.expect({{230*ms,1,true},{231*ms,1,false}});
    Input chord{0,0,G::Chord};chord.members={1};
    DigitalRuntime wheel({1,2,1,{chord},{{0,0,false,3,-2}}});
    frame(wheel,0,1);frame(wheel,5,1,1);frame(wheel,1006,1,0);
    t.expect({{5*ms,0,false,-2},{338333333,0,false,-2},{671666666,0,false,-2},{1005*ms,0,false,-2}});
    try {DigitalRuntime bad({1,2,1,{{0,0,G::Press}},{{0,1}}});return 1;}catch(const std::invalid_argument&){}
    std::cout<<"PASS: gestures, endpoints, merged owners, deadlines, disconnect, wheel and invalid plans\n";
}
