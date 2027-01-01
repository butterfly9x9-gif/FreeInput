#pragma once
#include "config/json_view.h"
#include "core/behavior/plan.h"
#include <map>
#include <set>

// Field and parameter decoders shared by the existing handoff and offline import.
// A Layout only borrows the immutable descriptor passed to its constructor.
namespace mapper::config::fields {
using json::View;
using std::string;
using core::behavior::Component;
using core::behavior::Source;
using core::behavior::Motion;
using core::behavior::Stick;
using core::behavior::TouchInput;
using core::behavior::Channel;
inline std::optional<core::geometry::Band<double>> hold_band(View v){
    if(!v.p)return {};
    if(v.list().size()!=2||!v.at(0).get<json::Number>()||!v.at(1).get<json::Number>())
        throw std::invalid_argument("invalid holdBand");
    return core::geometry::Band<double>{v.at(0).num(),v.at(1).num()};
}
struct Layout {
    std::map<string,int> buttons;
    std::shared_ptr<const core::behavior::ControlContext> controls;
    std::map<string,View> groups,calibration;
    std::set<string> single;
    bool generic;
    double aspect;
    View surface;
    explicit Layout(View doc);
    Component field(string id)const;
    Source source(const string& id)const;
    Motion motion(View p)const;
    static void add_region(core::geometry::Regions& regions,View r);
    Stick stick(const string& id,View p,const Source& source)const;
    TouchInput touch(View p)const;
    TouchInput touch_region(View area,View op)const;
    Channel channel(View item)const;
};
core::filters::Requests scripts(View,core::filters::Target);
core::behavior::Stage stage(View);
core::behavior::Motion::GestureRule posture(unsigned direction,View settings);
bool upgrade_mouse_path(json::Value::Object& path);
core::behavior::Route configure_target(core::behavior::Route,View settings,const string& transfer,double limit,bool scalar);
int direction(const string&);
}
