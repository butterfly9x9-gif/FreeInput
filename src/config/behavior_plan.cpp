#include "config/behavior_plan.h"
#include "config/behavior_fields.h"
#include "config/filter_curve.h"
#include <charconv>
#include <set>

namespace mapper::config {
namespace fields {
using namespace core::behavior;
using namespace std::string_view_literals;
using json::Value;
using std::string;
template<class T>
T named(const string& key,std::initializer_list<std::pair<std::string_view,T>> options){
    for(auto [name,value]:options)if(key==name)return value;
    throw std::invalid_argument("unknown behavior plan tag: "+key);
}
using json::View;
int index(std::string_view s,int d=0){
    int n=0;
    return std::from_chars(s.data(),s.data()+s.size(),n).ec==std::errc{}?n:d;
}
Curve curve(View p,bool gain=false){
    Curve c;
    const auto& nodes=p[gain?"nodes13":"nodes"].list();
    if(nodes.empty())return c;
    bool smooth=p["smooth"].flag();
    c.inverse=smooth&&p[gain?"inverseCurve":"inverse"].flag();
    c.knots.push_back({0,0,0,smooth});
    for(View n:nodes){
        double x=n["x"].num(),y=n["y"].num();
        if(c.inverse)std::swap(x,y);
        if(x<c.knots.back().x||x>1)throw std::invalid_argument("curve order");
        c.knots.push_back({x,y,0,smooth});
    }
    c.knots.push_back({1,1,0,smooth});
    return c;
}
Shape form(const string& name){
    if(name=="逐轴")return Shape::Axial;
    return name=="椭球"||name=="椭圆"?Shape::Ellipse:Shape::Round;
}
core::filters::Requests scripts(View p,core::filters::Target target){
    core::filters::Requests result;
    std::set<std::string> seen;
    for(View entry:p["customFilters"].list()){
        if(!entry["enabled"].flag())continue;
        auto key=entry["key"].str();
        if(key.empty()||key.size()>96||!seen.insert(key).second||seen.size()>4)
            throw std::invalid_argument("invalid filter chain");
        core::filters::Parameters args;
        core::filters::Curves curves;
        for(auto& [name,value]:entry["params"].object()){
            if(name.size()>40||args.size()+curves.size()>=16)
                throw std::invalid_argument("invalid filter parameter");
            if(View(value).get<json::Number>())args.emplace(name,View(value).num());
            else curves.emplace(name,filters::read_curve(value));
        }
        result.push_back({key,std::move(args),target,std::move(curves)});
    }
    return result;
}
Stage stage(View p){
    Stage s;
    if(!(s.on=p["on"].flag()))return s;
    s.shape=form(p["shape"].str());
    s.dead={p["dead"].num(),p["y"].num(),p["z"].num()};
    s.end={p["end"].num(),p["endY"].num(),p["endZ"].num()};
    auto axis=p["accelAxis"].str("all");
    s.per_axis=axis!="all";
    if((s.acceleration=p["accel"].flag()))for(int i=0;i<3;i++){
        string key(1,"XYZ"[i]);
        View g=!s.per_axis||key==axis?p:p["otherAccelCurves"][key];
        s.gains[i]={g["accelMin"].num(20),g["accelMax"].num(200),g["startGain22"].num(1),g["gain"].num(1),curve(g,true)};
    }
    s.custom=scripts(p,core::filters::Target::Gyro);
    bool wdp=p["filter"].flag(),peak=p["peak"].flag();
    if((s.filter=wdp||peak)){
        using core::gyro_filter::Mode;
        auto& c=s.settings;auto a=p["wdpValues"],b=p["peakValues"];
        c.parameter_version=6;c.mode=wdp?(peak?Mode::Combined:Mode::Wdp):Mode::Peak;c.peak_stop=peak;
        c.observation_window=a["observation_window"].num(20)/1000;c.reference_speed=a["reference_speed"].num(60)*rad;
        c.event_window=a["event_window"].num(190)/1000;c.reverse_time=a["reverse_time"].num(3)/1000;
        c.minimum_angle=a["minimum_angle"].num(.001)*rad;c.base_tau=a["base_tau"].num(25)/1000;
        c.mix_low=a["mix_low"].num(.65);c.mix_high=a["mix_high"].num(.9);c.rise_tau=a["rise_tau"].num(50)/1000;
        c.strength_limit=a["strength_limit"].num(.25);c.peak_tau=b["peak_tau"].num(40)/1000;
        c.brake_history=b["brake_history"].num(8)/1000;c.confirm=b["confirm"].num(3)/1000;
        c.peak_min=b["peak_min"].num(60)*rad;c.peak_limit=b["peak_limit"].num(.1);
        c.correction_limit=p["correction"].num(.3);c.validate();
    }
    return s;
}
int direction(const string& id){
    constexpr std::string_view names[]{"↑","→","↓","←"};
    for(int i=0;i<4;i++)if(id.ends_with(names[i]))return i;
    return -1;
}
Layout::Layout(View doc):surface(doc["Surface"]){
    auto device=doc["Device"].str();
    generic=device=="通用 HID";
    auto shape=doc["Board"]["touchShape"].str(device);
    aspect=shape=="DS4"?1920./942:shape=="square"||shape=="circle"?1:1920./1080;
    for(View v:doc["Board"]["single"].list())single.insert(v.str());
    int k=0;
    for(View name:doc["order"].list())buttons[name.str()]=k++;
    auto ctx=std::make_shared<ControlContext>();
    ctx->names.resize(k);
    for(auto& [name,i]:buttons)ctx->names[i]=name;
    if(!generic)ctx->analog={field("LS X"),field("LS Y"),field("RS X"),field("RS Y"),field("LT"),field("RT")};
    ctx->click=field("触摸板");
    controls=std::move(ctx);
    for(View g:doc["Board"]["bundles"].list())groups[g["id"].str()]=g;
    for(auto& [name,value]:doc["Calibration"].object())if(name.starts_with("[")){
        auto parsed=json::parse(name);View key(parsed);
        if(key.at(0).str()==device)calibration[key.at(1).str()]=value;
    }
}
Component Layout::field(string id)const{
    int sign=0;
    if(id.ends_with("+")){sign=1;id.pop_back();}
    if(id.ends_with("−")){sign=-1;id.resize(id.size()-3);}
    if(id.empty())return {};
    if(id=="陀螺仪")return {Field::Motion};
    if(auto it=buttons.find(id);it!=buttons.end())return {Field::Button,it->second,0,sign};
    int d=direction(id);
    if(d>=0)return {Field::Hat,id.starts_with("帽")?index(std::string_view(id).substr(3),1)-1:0,d,sign};
    constexpr std::string_view axes[]{"LS X","LS Y","RS X","RS Y","LT","RT"};
    for(int i=0;i<6;i++)if(id==axes[i])return {i>=4&&!generic?Field::Trigger:Field::Axis,i,0,sign};
    if(id.starts_with("HidAxis"))return {Field::Axis,index(std::string_view(id).substr(7))-1,0,sign};
    return {};
}
Source Layout::source(const string& id)const{
    Source s;
    using K=Source::Kind;
    s.contact=id=="触摸板";
    if(auto it=groups.find(id);it!=groups.end()){
        auto m=it->second["members"];
        for(int i=0;i<4;i++)s.parts[i]=field(m.at(i).str());
        auto type=it->second["shape"].str();
        s.kind=type=="trigger"?K::Trigger:type=="pair"?K::Pair:type=="axis"||type=="stick"?K::Combined:K::Opposed;
        s.sameX=s.kind==K::Combined?m.at(1).str()==m.at(2).str():m.at(0).str()==m.at(1).str();
        s.sameY=m.at(0).str()==m.at(3).str();
    }else if(id=="LS"||id=="RS"){
        s.kind=K::Stick;s.parts[0]=field(id+" X");s.parts[1]=field(id+" Y");
    }else s.parts[0]=field(id);
    return s;
}
Motion::GestureRule posture(unsigned direction,View r){
    constexpr unsigned ids[]{0,1,4,5,2,3};
    if(direction>=6)throw std::invalid_argument("invalid gesture direction");
    core::posture::Config pose{ids[direction],r["threshold"].num(40),r["release"].num(20),
                               r["hold"].flag(true),32767,r["window"].num(3)};
    core::posture::validate(pose);
    return {direction,pose};
}
Motion Layout::motion(View p)const{
    Motion c;
    auto gate=p["activation"];
    for(View m:gate["members"].list())c.members.push_back(source(m.str()));
    if(c.members.empty()&&!gate["key"].str().empty())c.members.push_back(source(gate["key"].str()));
    c.any=gate["any"].flag();
    auto g=gate["mode"].str();
    c.gate=g=="toggle"?Motion::Gate::Toggle:g=="pause"?Motion::Gate::Pause:Motion::Gate::Hold;
    for(int i=0;i<3;i++)c.bias[i]=p["bias"].at(i).num();
    auto mode=p["mode"].str("简单"),algorithm=p["algorithm"].str();
    using M=Motion::Mode;
    c.mode=mode=="穿透"?M::Raw:mode=="姿态"?M::Pose:mode=="简单"?M::Simple:
        algorithm=="AxisSpace"?M::Space:algorithm=="AxisRay"?M::Ray:M::Gravity;
    if(c.mode==M::Pose){
        for(auto& [k,v]:p["gestures"].object()){
            unsigned i=index(k,6);if(i>=6)continue;
            c.poses.push_back(posture(i,v));
        }
    }
    if(c.mode==M::Pose||c.mode==M::Raw)return c;
    auto axis=[](View n,int d){return std::clamp(index(n.str(),n.integer(d)),0,2);};
    auto plane=p["plane"].str();
    c.horizontal=axis(p["horizontalAxis18"],plane.starts_with("横滚")?2:1);
    c.vertical=axis(p["verticalAxis18"],plane.ends_with("横滚")?2:0);
    c.sign.x=p[c.mode==M::Simple?"horizontalSign18":"horizontalQuatSign46"].str()=="反向"?-1:1;
    c.sign.y=p[c.mode==M::Simple?"verticalSign18":"verticalQuatSign46"].str()=="反向"?-1:1;
    c.space=stage(p["stages"]["space"]);c.flat=stage(p["stages"]["flat"]);
    return c;
}
void Layout::add_region(core::geometry::Regions& regions,View r){
    auto kind=r["kind"].str();
    core::geometry::Region region{kind=="sector",r["lo"].num(),r["hi"].num(100),
        r["start"].num(),r["width"].num(360),r["direction"].integer(-1)};
    region.hold=hold_band(r["holdBand"]);
    regions.add(region);
}
Stick Layout::stick(const string& id,View p,const Source& source)const{
    Stick s;
    View c;
    if(auto it=calibration.find(id);it!=calibration.end())c=it->second;
    s.center={c["center"].at(0).num(),c["center"].at(1).num()};
    for(int i=0;i<4;i++)s.ends[i]=std::max(.01,c["ends"].at(i).num(1));
    View a=p["stickShape"];
    if(a["on"].flag(true)){
        s.swap=c["swap"].flag();s.flipX=c["flipX"].flag();s.flipY=c["flipY"].flag();
        s.angle=c["angle"].num()*rad;s.shape=form(a["form"].str());
        double d=p["stickRanges"].p?0:p["threshold"].num();
        s.dead={a["dead"].at(0).num(d),a["dead"].at(1).num(d)};
        s.end={a["end"].at(0).num(),a["end"].at(1).num()};
    }
    const auto occupied=[&](int i){return source.parts[i].field!=Field::None;};
    if(source.kind==Source::Kind::Combined){
        // The layout stores seats as up, left, right, down.
        s.set_domain(occupied(1),occupied(2),occupied(0),occupied(3));
    }else if(source.kind==Source::Kind::Pair){
        auto members=groups.at(id)["members"];
        auto negative=[&](int i){
            const auto& component=source.parts[i];
            return component.field==Field::Axis&&!component.half&&!single.contains(members.at(i).str());
        };
        s.set_domain(negative(0),occupied(0),negative(1),occupied(1));
    }
    return s;
}
TouchInput Layout::touch(View p)const{
    TouchInput t;
    View item=p["touchInput"].at(0);
    if(!item.p||(p["passTouch"].flag()&&p["touchMode"].str("raw")=="raw"))return t;
    return touch_region(item["area"],item["op"]);
}
TouchInput Layout::touch_region(View area,View op)const{
    TouchInput t;
    t.x=area["x"].num();t.y=area["y"].num();t.w=std::max(1.,area["w"].num(100));t.h=std::max(1.,area["h"].num(100));
    t.aspect=aspect;t.flipX=surface["flipX"].flag();t.flipY=surface["flipY"].flag();
    t.rotations=int(std::ceil(std::clamp(surface["angle"].num(),0.,360.)/90));
    auto type=op["type"].str(),outside=op["outside"].str("stop"),origin=op["origin"].str("any");
    using T=TouchInput;
    t.action=type=="click"?T::Action::Click:type=="delta"?T::Action::Delta:type=="swipe"?T::Action::Swipe:
        type=="stick"?T::Action::Stick:type=="position"?T::Action::Position:T::Action::Contact;
    if(t.action!=T::Action::Swipe)
        t.outside=outside=="stop"?T::Outside::Stop:outside=="continue"?T::Outside::Continue:T::Outside::Clamp;
    t.origin=origin=="any"?T::Origin::Any:origin=="circle"?T::Origin::Circle:origin=="fixed"?T::Origin::Fixed:T::Origin::Ellipse;
    if(t.action==T::Action::Stick){
        const auto start=op["startZone"].str();
        if(start=="circle")t.start_zone=T::StartZone::Circle;
        if(start=="region")t.start_zone=T::StartZone::Ellipse;
    }
    t.guard=op["guard"].num();t.width=op["span"].str("width")=="width";
    t.ways=op["ways"].str("4")=="4"?4:8;t.free=op["ways"].str()=="free";
    t.direction=op["direction"].integer();
    t.distance=op["distance"].num(15);
    if(t.action==T::Action::Swipe){
        t.continuous=op["continuous"].flag(!op["once"].flag(true));
        // Legacy speed was 1000 * (dial / 100)^2 distance units per second.
        // Preserve its constant-speed crossing time for unconverted profiles.
        double limit=op["swipeMs"].num();
        if(!op["swipeMs"].p&&op["speed"].num()>0)
            limit=std::max(1.,t.distance/std::pow(op["speed"].num()/100,2));
        t.swipe_limit_ns=Time(std::round(std::clamp(limit,0.,1'000'000.)))*ms;
    }
    t.zone=op["zone"].num(40);t.radius=std::max(1.,op["radius"].num(32));t.edge=op["reach"].str()=="edge";
    t.dead=op["shape"].flag(true)?op["dead"].num(8):0; // Legacy shape off meant no neutral zone.
    t.active_directions=op["activeDirections"].integer();
    return t;
}
Channel Layout::channel(View item)const{
    auto id=item["Id"].str();View p=item["Settings"];
    Channel c;
    using T=Channel::Type;
    c.source=source(id);
    c.type=named<T>(item["Type"].str(),{{"Key",T::Key},{"Axis",T::Axis},{"Trigger",T::Trigger},{"Signal",T::Signal}});
    c.direction=direction(id);
    c.negative_half=c.type==Channel::Type::Axis&&id.ends_with("−");
    if(c.type==Channel::Type::Signal){
        if(id=="陀螺仪")c.motion=std::make_shared<Motion>(motion(p["motion"]));
        else if(id=="触摸板"){
            c.touch=touch(p);
            View range=p["touchInput"].at(0)["op"]["range"];
            if(c.touch->action!=TouchInput::Action::Raw&&range.p)add_region(c.regions,range);
        }else{
            c.stick=stick(id,p,c.source);
            for(View r:p["stickRanges"].list())add_region(c.regions,r);
        }
    }
    return c;
}
// Old mouse profiles stored either counts per span or a fraction of a
// calibrated turn. Copy the exact values, including off-step percentages.
bool upgrade_mouse_path(Value::Object& path){
    const bool relative=path.contains("mode")&&View(path.at("mode")).str()=="relative";
    if(relative){
        auto field=[&](const string& key,int fallback){
            auto it=path.find(key);
            return it==path.end()?Value{json::Number{std::to_string(fallback)}}:it->second;
        };
        const bool turns=path.contains("spanUnit")&&View(path.at("spanUnit")).str()=="turns";
        path["mode"]=Value{string("angle")};
        path["counts"]=turns?field("counts",12000):field("spanCounts",1000);
        path["scale"]=turns?field("turnShare",100):Value{json::Number{"100"}};
        for(auto key:{"viewRoute","scaleX","scaleY","verticalPercent"})path.erase(key);
    }
    // The old editor also seeded these inactive fields on speed/fixed/angle.
    for(auto key:{"spanUnit","spanCounts","turnShare"})path.erase(key);
    return relative;
}
Route target(View item){
    Route r;
    r.port=item["port"].integer();
    using K=Route::Kind;
    r.kind=named<K>(item["kind"].str(),{{"Digital",K::Digital},{"Keys",K::Keys},{"Mouse",K::Mouse},
        {"Analog",K::Analog},{"Motion",K::Motion},{"Touch",K::Touch}});
    if(r.kind==K::Digital)return r;
    r.action=item["Action"].integer();
    if(r.kind==K::Keys){
        if(item["keys"].list().size()!=4)throw std::invalid_argument("direction group");
        for(int i=0;i<4;i++)r.keys[i]=item["keys"].at(i).integer();
        return r;
    }
    // The legacy route has numeric destinations only. Honor its stored
    // axis kind when present. Orbit passes the actual capability directly.
    auto type=item["Settings"]["analogOutput"]["type"].str();
    return configure_target(r,item["Settings"],item["transfer"].str(),
        r.kind==K::Motion?item["limitDps"].num(2000):0,type=="trigger"||type=="axis");
}

namespace {
AxisResponse response(View v,const char* reverse,double scale){
    return {v[reverse].flag()?-scale:scale,curve(v)};
}
AxisTravel axis_travel(View x,View y){
    return {response(x,"reverseX",x["limit"].num(100)),response(y,"reverseY",y["limit"].num(100))};
}
PadTravel stick_travel(View x,View y){
    auto full=[](View v){return std::max(.001,v["full"].num(360));};
    auto travel=axis_travel(x,y);
    return {travel.x,travel.y,{full(x),full(y)}};
}
MouseSpeed mouse_speed(View x,View y){
    return {response(x,"reverseX",x["speed"].num(1200)),response(y,"reverseY",y["speed"].num(1200))};
}
MouseView mouse_view(View path){
    const double gain=path["scale"].num(100),counts=path["counts"].num(12000);
    auto scale=[&](const string& key){
        const double percent=path["viewRoute"].str()=="split"?path[key].num(gain):gain;
        return counts/360*(percent>=1?percent/100:.1);
    };
    const auto flags=path["angleFlags"];
    TurnTiming timing;
    timing.half_turn=Time(std::clamp(flags["turnMs"].integer(int(timing.half_turn/ms)),0,TurnTiming::max_ms))*ms;
    timing.exponent=std::clamp(flags["timeExponent"].num(),0.,TurnTiming::max_exponent);
    return {{scale("scaleX"),scale("scaleY")},flags["followTurn"].flag(true),timing};
}
}
Route configure_target(Route r,View settings,const string& transfer,double limit,bool scalar){
    using K=Route::Kind;
    if(r.kind==K::Touch){
        auto p=settings["touchOutput"];
        auto slot=p["slot"].str();
        using S=Route::Surface;
        r.surface=named<S>(transfer,{{"Button",S::Click},{"RawTouch",S::Raw},{"Fixed",S::Fixed},
            {"Absolute",S::Absolute},{"Relative",S::Relative},{"Offset",S::Offset}});
        r.point={p["x"].num(50)/100,p["y"].num(50)/100};r.radius=p["radius"].num(40)/100;
        r.slot=slot=="one"?0:slot=="two"?1:-1;
        return r;
    }
    View p=settings["analogOutput"];
    if(r.kind==K::Motion){
        r.limitDps=limit;
        if(!(r.limitDps>0))throw std::invalid_argument("invalid gyro report range");
        r.raw=transfer=="RawMotion";
        auto space=p["space"].str();
        r.space=space=="local_roll"?1:space=="world"?2:space=="player"?3:0;
        r.sign.x=p["reverseH"].flag()?-1:1;r.sign.y=p["reverseV"].flag()?-1:1;
        return r;
    }
    auto route=p["route"].str("xy");
    using P=Route::Projection;
    r.projection=route=="x"?P::X:route=="y"?P::Y:route=="split"?P::Split:P::Vector;
    const bool split=r.projection==P::Split;
    View path=p["paths"][split?"x":route];
    const View y=split?p["paths"]["y"]:path;
    if(transfer=="Fixed"){
        r.transfer=FixedTravel{{path["x"].num(100),path["y"].num()}};
    }else if(r.kind==K::Analog&&transfer=="Continuous"){
        if(scalar)r.transfer=axis_travel(path,y);
        else r.transfer=stick_travel(path,y);
    }else if(r.kind==K::Mouse&&transfer=="Speed"){
        r.transfer=mouse_speed(path,y);
    }else if(r.kind==K::Mouse&&transfer=="Angle"){
        r.transfer=mouse_view(path);
    }else if(r.kind==K::Mouse&&transfer=="Relative"){
        // Archived desktop plans carry a transfer tag outside the settings.
        auto old=path.object();
        old["mode"]=Value{string("relative")};
        upgrade_mouse_path(old);
        r.transfer=mouse_view(Value{std::move(old)});
    }else throw std::invalid_argument("invalid output transfer: "+transfer);
    return r;
}
}
core::behavior::ExecutionPlan compile_behavior(std::string_view payload){
    using namespace fields;
    auto parsed=json::parse(payload);
    View doc(parsed);
    Layout layout(doc);
    ExecutionPlan plan;
    plan.ports=doc["ports"].integer();plan.mouse=doc["mouse"].integer();
    if(plan.ports>20481)throw std::invalid_argument("too many ports");
    for(View v:doc["channels"].list())plan.channels.push_back(layout.channel(v));
    for(View v:doc["routes"].list())plan.routes.push_back(target(v));
    auto& d=plan.digital;
    d.actions=doc["actions"].integer();d.channels=Slot(plan.channels.size());d.targets=Slot(plan.routes.size());
    for(View v:doc["Inputs"].list()){
        Input in{};
        in.action=v["Action"].integer();in.channel=v["Channel"].integer();
        in.gesture=named<Gesture>(v["Gesture"].str(),{{"Press",Gesture::Press},{"Hold",Gesture::Hold},
            {"Double",Gesture::Double},{"Chord",Gesture::Chord},{"Range",Gesture::Range},{"Release",Gesture::Release},{"Pulse",Gesture::Pulse}});
        in.exclusive=v["Exclusive"].flag();
        in.duration=v["DurationMs"].integer()*ms;in.lower=v["Lower"].integer();in.upper=v["Upper"].integer();
        using namespace core::chord_condition;
        auto order=named<Mode>(v["Order"].str(),{{"Held",Mode::Held},{"Unordered",Mode::Unordered},{"Ordered",Mode::Ordered}});
        in.chord={order,v["Any"].flag()?Match::Any:Match::All,order!=Mode::Held?in.duration:0};
        for(View k:v["Members"].list())in.members.push_back(k.integer());
        d.inputs.push_back(std::move(in));
    }
    for(View v:doc["Outputs"].list()){
        Output o{};
        o.action=v["Action"].integer();o.target=v["Target"].integer();o.hz=v["Hz"].integer();
        o.latch=v["Latch"].flag();o.notches=v["Notches"].integer();
        d.outputs.push_back(o);
    }
    return plan;
}
}
