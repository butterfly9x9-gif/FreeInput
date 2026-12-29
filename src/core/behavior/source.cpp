#include "core/behavior/source.h"

namespace mapper::core::behavior {
namespace {
double read_at(std::span<const int> a,int i){return size_t(i)<a.size()?a[i]:0;}
}
double Component::read(const Observation& f)const{
    double v=0;
    switch(field){
    case Field::Button:v=read_at(f.keys,index);break;
    case Field::Hat:v=(int(read_at(f.hats,index))>>bit)&1;break;
    case Field::Axis:v=read_at(f.axes,index);v/=v<0?32768:32767;break;
    case Field::Trigger:if(size_t(index)<f.axes.size())v=(f.axes[index]+32768.)/65535.;break;
    case Field::Motion:for(double a:f.gyro)if(std::abs(a)>.1)v=1;break;
    default:break;
    }
    return half?std::max(0.,half*v):v;
}
Vec Source::pair(const Observation& f)const{
    auto get=[&](int i){return parts[i].read(f);};
    auto diff=[&](int i,int j,bool same){return same?get(i):std::max(0.,get(j))-std::max(0.,get(i));};
    switch(kind){
    case Kind::Combined:return {diff(1,2,sameX),diff(0,3,sameY)};
    case Kind::Opposed:return {diff(0,1,sameX),0};
    case Kind::Trigger:return {std::max(0.,get(0)),0};
    default:return {get(0),get(1)};
    }
}
double Source::scalar(const Observation& f)const{
    const auto v=pair(f);
    // A rail occupies exactly one pair of seats. Its sign belongs to the seat.
    return kind==Kind::Combined&&parts[1].field==Field::None&&parts[2].field==Field::None?v.y:v.x;
}
bool Source::engaged(const Observation& f)const{
    return (contact&&!f.fingers.empty())||pair(f).length()>=.5;
}
// One normalized displacement is one turn. Overlapping subscriptions
// describe the same movement, so only retain the strongest increment.
void ActionSignal::include_turns(Vec turns){
    const Vec angle{360*turns.x,360*turns.y};
    if(stronger(angle,degrees))degrees=angle;
}
void ActionSignal::include(Signal v){
    auto& lane=v.angular?rate:control;
    if(stronger(v.v,lane.v))lane.v=v.v;
    lane.angular=v.angular;
    if(v.pressed)lane.absolute=v.absolute;
    lane.pressed|=v.pressed;
    lane.directions|=v.directions;
    lane.touch_click|=v.touch_click;
    lane.touching|=v.touching;
}
}
