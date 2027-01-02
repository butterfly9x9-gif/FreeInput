#include "app/mapping_trace.h"
#include "config/orbit/readers.h"
#include "config/orbit/physical.h"
#include "config/json_view.h"
#include "core/execution/session.h"
#include "app/filters/library.h"
#include <algorithm>

namespace mapper::app {
namespace {
namespace json=config::json;
namespace run=core::execution;
namespace behavior=core::behavior;
using json::View;
using json::Value;
using Array=Value::Array;
using Object=Value::Object;
using behavior::Time;
using behavior::Triple;
using behavior::Vec;

Value integer(Time n){return Value{json::Number{std::to_string(n)}};}
Value real(double n){
    char buf[64];
    auto result=std::to_chars(buf,buf+sizeof buf,n);
    if(result.ec!=std::errc{}||!std::isfinite(n))throw std::invalid_argument("invalid trace number");
    return Value{json::Number{std::string(buf,result.ptr)}};
}
Value pair(Vec v){return Value{Array{real(v.x),real(v.y)}};}
Value triple(Triple v){return Value{Array{real(v[0]),real(v[1]),real(v[2])}};}
Time time_field(View v){
    const auto n=v.get<json::Number>();
    if(!n)throw std::invalid_argument("missing integer timestamp");
    Time t{};
    auto end=n->text.data()+n->text.size();
    auto parsed=std::from_chars(n->text.data(),end,t);
    if(parsed.ec!=std::errc{}||parsed.ptr!=end)throw std::invalid_argument("invalid timestamp");
    return t;
}
std::vector<int> fields(View v,int lo,int hi){
    if(v.p&&(!v.get<Array>()||v.list().size()>4096))throw std::invalid_argument("invalid channels");
    std::vector<int> result;
    for(View item:v.list()){
        auto n=item.integer();
        if(!item.get<json::Number>()||n<lo||n>hi)throw std::invalid_argument("invalid channel");
        result.push_back(n);
    }
    return result;
}
Triple vector3(View v,double scale){
    if(v.list().size()!=3)throw std::invalid_argument("expected three components");
    Triple result{};
    for(size_t i=0;i<3;i++){
        auto x=v.at(i);
        if(!x.get<json::Number>()||std::abs(x.num())>1000000)throw std::invalid_argument("invalid component");
        result[i]=x.num()*scale;
    }
    return result;
}
struct Packet {
    std::vector<int> keys,axes,hats;
    std::vector<behavior::Finger> fingers;
    behavior::Observation f;
    Packet()=default;
    Packet(View v,Time t,Time segment):keys(fields(v["keys"],0,1)),
        axes(fields(v["axes"],-32768,32767)),hats(fields(v["hats"],0,15)){
        for(View point:v["touch"].list()){
            auto xyz=vector3(point,1);
            fingers.push_back({xyz[0],xyz[1],int(xyz[2])});
        }
        f.fingers=fingers;
        f.keys=keys;f.axes=axes;f.hats=hats;
        f.measurement=v["measurementNs"].p?time_field(v["measurementNs"]):t;
        if(v["imuSegment"].p)f.imu_segment=time_field(v["imuSegment"]);
        if(v["reportNs"].p)f.report_time=time_field(v["reportNs"]);
        f.segment=v["segment"].p?time_field(v["segment"]):segment;
        f.motion=v["gyroDps"].p!=nullptr;
        if(f.motion)f.gyro=vector3(v["gyroDps"],behavior::rad);
        else if(v["gyroRadS"].p){f.gyro=vector3(v["gyroRadS"],1);f.motion=true;}
        if(f.motion&&v["gyroBiasDps"].p)f.gyro_bias=vector3(v["gyroBiasDps"],1);
        f.accel=v["accel"].p?vector3(v["accel"],1):Triple{0,9.80665,0};
    }
};

// Batch replay and interactive preview have the same frame grammar and
// segment lifetime. Synthetic controls overlay, never replace, the last report.
struct FrameFeed {
    std::vector<behavior::Component> controls;
    std::vector<int> overlay;
    std::optional<Packet> physical;
    Time segment{};
    std::optional<Time> imu_segment;

    Array bind(const config::orbit::Review& review){
        Array channels;
        std::set<std::tuple<int,int,int>> seen;
        auto add=[&](const std::string& endpoint,const behavior::Source& src){
            auto label=review.labels.find(endpoint);
            if(label==review.labels.end())return;
            for(size_t i=0;i<src.parts.size();++i){
                auto c=src.parts[i];
                using F=behavior::Field;
                if(c.field==F::None||c.field==F::Motion||c.index<0||c.index>=4096)continue;
                if(!seen.emplace(int(c.field),c.index,c.bit).second)continue;
                auto id=label->second;
                if(endpoint.starts_with("stick/"))id+=i?" Y":" X";
                if(c.half){
                    const std::string_view suffix=c.half>0?"+":"−";
                    if(id.ends_with(suffix))id.resize(id.size()-suffix.size());
                }
                controls.push_back(c);
                channels.push_back(Value{Object{{"id",Value{id}},
                    {"type",integer(c.field==F::Trigger?1:c.field==F::Axis?2:0)}}});
            }
        };
        for(const auto& action:review.compilation.graph.actions)for(const auto& input:action.inputs){
            add(input.processor->endpoint,input.processor->channel.source);
            for(size_t i=0;i<input.members.size();++i)add(input.members[i],input.member_sources.at(i));
        }
        for(const auto& layer:review.compilation.graph.layers)
            for(const auto& t:layer.triggers)if(!t.condition.cursor())add(t.endpoint,t.condition.source);
        return channels;
    }
    void mix(Packet& p)const{
        using F=behavior::Field;
        // Growing a sparse axis array must preserve each channel's rest
        // position. Signed zero is half travel on a trigger.
        auto supplied=p.axes.size();
        for(const auto& c:controls)if(c.field==F::Trigger&&size_t(c.index)>=supplied){
            if(size_t(c.index)>=p.axes.size())p.axes.resize(c.index+1);
            p.axes[c.index]=-32768;
        }
        for(size_t i=0;i<overlay.size();++i){
            const auto& c=controls[i];
            const auto n=overlay[i];
            if(!n)continue;
            auto& a=c.field==F::Button?p.keys:c.field==F::Hat?p.hats:p.axes;
            if(a.size()<=size_t(c.index))a.resize(c.index+1);
            auto& value=a[c.index];
            if(c.field==F::Button)value=1;
            if(c.field==F::Hat)value|=1<<c.bit;
            if(c.field==F::Axis)value=int(std::round(n*(n<0?32768.:32767.)/10000.));
            if(c.field==F::Trigger)value=int(std::round(std::max(n,0)*65535./10000.))-32768;
        }
        p.f.keys=p.keys;p.f.axes=p.axes;p.f.hats=p.hats;p.f.fingers=p.fingers;
    }
    std::span<const behavior::Change> apply(run::Session& session,View v,Time now){
        const bool timer=v["timer"].flag(),stop=v["stop"].flag(),manual=v["manual"].p!=nullptr;
        std::optional<behavior::Cursor> cursor;
        if(v["cursor"].p){
            const auto value=v["cursor"].str();
            if(stop)throw std::invalid_argument("cursor on stop");
            if(value=="visible")cursor=behavior::Cursor::Visible;
            else if(value=="hidden")cursor=behavior::Cursor::Hidden;
            else if(value=="unavailable")cursor=behavior::Cursor::Unavailable;
            else throw std::invalid_argument("invalid cursor state");
        }
        if(v["holdManual"].p&&(!manual||!v["holdManual"].get<bool>()))throw std::invalid_argument("invalid manual mode");
        if(int(timer)+int(stop)+int(manual)>1)throw std::invalid_argument("ambiguous frame");
        if(timer||stop||manual)for(auto k:{"keys","axes","hats","gyroDps","gyroRadS","gyroBiasDps","touch","accel","reportNs","measurementNs","segment","imuSegment"})
            if(v[k].p)throw std::invalid_argument("ambiguous frame");
        if(stop){
            auto result=session.stop(now);
            physical.reset();overlay.clear();segment=0;imu_segment.reset();
            return result;
        }
        if(timer)return session.step(now,nullptr,cursor);
        if(manual){
            auto values=fields(v["manual"],-10000,10000);
            if(values.size()!=controls.size())throw std::invalid_argument("channel count");
            if(std::ranges::none_of(values,[](int n){return n!=0;}))values.clear();
            overlay=std::move(values);
            Packet p=physical.value_or(Packet{});
            p.f.motion=false;p.f.controls_only=true;
            mix(p);
            if(!v["holdManual"].flag())overlay.clear();
            return session.step(now,&p.f,cursor);
        }
        Packet raw(v,now,segment);
        if(physical&&raw.f.segment!=segment)overlay.clear();
        if(raw.f.segment==segment&&!raw.f.imu_segment)raw.f.imu_segment=imu_segment;
        if(raw.f.imu_segment&&!raw.f.report_time)raw.f.report_time=now;
        std::span<const behavior::Change> result;
        if(overlay.empty())result=session.step(now,&raw.f,cursor);
        else{
            auto merged=raw;
            mix(merged);
            result=session.step(now,&merged.f,cursor);
        }
        segment=raw.f.segment;
        imu_segment=raw.f.imu_segment;
        if(!controls.empty())physical=std::move(raw);
        return result;
    }
};

Value change(const run::Program& p,const behavior::Change& c){
    Object o{{"atNs",integer(c.at)},{"target",Value{p.names.ports.at(c.port)}},
        {"down",Value{c.down}},{"value",pair(c.value)}};
    if(c.notches)o["notches"]=real(c.notches);
    if(c.surface){
        Array points;
        for(int slot=0;slot<2;++slot)if(const auto& v=c.contacts[slot])
            points.push_back(Value{Object{{"slot",integer(slot)},{"id",integer(v->id)},
                {"x",real(v->x)},{"y",real(v->y)}}});
        o["touch"]=Value{std::move(points)};
        o["touchClick"]=Value{c.click};
    }
    if(c.motion){
        o["gyroRadS"]=triple(c.gyro);
        o["accel"]=triple(c.accel);
        o["measurementNs"]=integer(c.measurement);
        o["segment"]=integer(c.segment);
    }
    return Value{std::move(o)};
}
void preview(Object& frame,const run::Session& session){
    const auto& p=session.program();
    const auto& n=p.names;
    Object nodes,slots,outputs;
    for(size_t i=0;i<n.owners.size();++i){
        const auto& s=session.inputs().samples()[i];
        Object o{{"samples",integer(s.advances)}};
        if(p.processors[i].motion){
            const auto& m=s.motion;
            o["enabled"]=Value{m.enabled};o["fresh"]=Value{m.fresh};
            o["dt"]=real(m.seconds);o["bodyDps"]=triple(m.body);
            o["spaceDps"]=triple(m.spatial);o["postureDps"]=triple(m.shaped);
            o["projectedDps"]=pair(m.projected);
            o["planeDps"]=pair(m.plane);
        }else if(p.processors[i].stick){
            o["position"]=pair(s.travel.position);o["level"]=pair(s.travel.output);
        }else o["scalar"]=real(s.scalar);
        Object readings;
        session.inputs().readings(i,[&](int dimension,const core::filters::Chain& chain){
            Object signals;
            chain.readings([&](const std::string& key,const core::filters::Reading& r){
                signals[key]=Value{Object{{"x",real(r.value[0])},{"y",real(r.value[1])},
                    {"z",real(r.value[2])},{"active",Value{r.active}}}};
            });
            if(!signals.empty())readings[std::to_string(dimension)]=Value{std::move(signals)};
        });
        if(!readings.empty())o["monitors"]=Value{std::move(readings)};
        nodes[n.owners[i]]=Value{std::move(o)};
    }
    for(size_t i=0;i<n.bindings.size();++i){
        const auto& v=session.inputs().values()[i];
        slots[n.bindings[i]]=Value{Object{{"slot",Value{n.slots[i]}},
            {"owner",Value{n.owners[p.subscriptions[i].processor]}},
            {"active",Value{v.active}},{"rise",Value{v.rising}},{"fall",Value{v.falling}},
            {"level",pair(v.level.v)},{"directions",integer(v.level.directions)}}};
        if(const auto& detector=session.inputs().detector(i)){
            auto& slot=std::get<Object>(slots.at(n.bindings[i]).data);
            slot["travelDeg"]=real(detector->travel());
            slot["held"]=Value{detector->held()};
        }
    }
    for(size_t i=0;i<n.targets.size();++i){
        const auto& v=session.outputs().contribution(i);
        Object o{{"active",Value{v.active}},{"rise",Value{v.rising}},
                 {"directions",integer(v.directions)},{"counts",pair(v.counts)},
                 {"countsPerSecond",pair(v.velocity)},{"notches",real(v.notches)}};
        if(v.pad)o["pad"]=change(p,*v.pad);
        outputs[n.targets[i]]=Value{std::move(o)};
    }
    if(!n.layers.empty()){
        Array active;
        for(size_t i=0;i<n.layers.size();++i)if(session.inputs().running(i))active.push_back(Value{n.layers[i]});
        frame["activeLayers"]=Value{std::move(active)};
    }
    frame["processors"]=Value{std::move(nodes)};
    frame["inputs"]=Value{std::move(slots)};
    frame["outputs"]=Value{std::move(outputs)};
}
Value frame_result(const run::Session& session,Time now,std::span<const behavior::Change> changes,bool samples){
    Array events;
    for(auto& e:changes)events.push_back(change(session.program(),e));
    Object frame{{"atNs",integer(now)},{"events",Value{std::move(events)}},
                 {"nextNs",integer(session.deadline())}};
    if(session.finishing_release())frame["finishingRelease"]=Value{true};
    if(samples)preview(frame,session);
    return Value{std::move(frame)};
}
}

namespace orbit=config::orbit;
struct Recorder::Impl {
    std::string description;
    std::unique_ptr<run::Session> session;
    Time last{};
    FrameFeed feed;

    explicit Impl(View request){
        if(auto probe=request["observe"];probe.p){
            if(request["document"].p)throw std::invalid_argument("ambiguous preview");
            auto review=orbit::observe(probe);
            session=std::make_unique<run::Session>(mapper::app::filters::prepare(run::lower(review.compilation.graph)),nullptr,
                behavior::DigitalRuntime::Purpose::Observe);
            description=json::write(Value{Object{{"inspection",json::parse(orbit::explain(review))}}});
            return;
        }
        auto doc=request["document"];
        if(!doc.get<Object>())throw std::invalid_argument("missing document");
        std::optional<orbit::SourceLayout> layout;
        if(auto d=request["physical"];d.get<Object>())layout=orbit::read_physical(d);
        auto review=orbit::inspect(json::write(*doc.p),layout?&*layout:nullptr);
        auto channels=feed.bind(review);
        Object labels;
        for(auto& [key,value]:review.labels)labels[key]=Value{value};
        auto unsupported=orbit::unsupported_outputs(request["catalog"]);
        if(!request["inspectOnly"].flag())session=std::make_unique<run::Session>(mapper::app::filters::prepare(run::lower(review.compilation.graph)));
        description=json::write(Value{Object{{"inspection",json::parse(orbit::explain(review))},
            {"channels",Value{std::move(channels)}},{"labels",Value{std::move(labels)}},
            {"unsupported",Value{std::move(unsupported)}}}});
    }
    std::string step(View v){
        if(!session)throw std::invalid_argument("inspection only");
        auto now=time_field(v["atNs"]);
        if(now<last||(!v["stop"].flag()&&now-last>60'000'000'000ull&&session->deadline()))
            throw std::invalid_argument("invalid preview interval");
        auto changes=feed.apply(*session,v,now);
        last=now;
        return json::write(frame_result(*session,now,changes,v["preview"].flag()));
    }
};
Recorder::Recorder(std::string_view input):impl_(std::make_unique<Impl>(json::parse(input))){}
Recorder::~Recorder()=default;
const std::string& Recorder::description()const{return impl_->description;}
std::string Recorder::step(std::string_view input){return impl_->step(json::parse(input));}

std::string trace_mapping(std::string_view request){
    const auto data=json::parse(request);
    View root(data);
    auto document=root["document"];
    if(!document.get<Object>()||!root["frames"].get<Array>())throw std::invalid_argument("expected document and frames");
    auto review=config::orbit::inspect(json::write(*document.p));
    const auto& frames=root["frames"].list();
    run::Session session(mapper::app::filters::prepare(run::lower(review.compilation.graph)));
    const auto& p=session.program();
    const auto width=1+p.processors.size()+p.destinations.size()+p.subscriptions.size();
    if(frames.size()>20000||frames.size()*width>120000)throw std::invalid_argument("trace too large");
    Array result;
    Time last{};
    FrameFeed feed;
    feed.bind(review);
    // Bound synthetic catch-up work as well as the request size. One long
    // gap with many independent repeat owners can generate many events.
    size_t remaining=120000;
    unsigned repeat_edges=0;
    for(const auto& output:p.timeline.outputs)repeat_edges+=2*output.hz;
    for(View v:frames){
        Time now=time_field(v["atNs"]);
        if(now<last||(!result.empty()&&now-last>60'000'000'000ull))throw std::invalid_argument("invalid trace interval");
        if(!result.empty()&&!v["stop"].flag()){
            const auto ticks=(now-last)*repeat_edges/1'000'000'000ull;
            if(ticks>remaining)throw std::invalid_argument("too many repeat edges");
            remaining-=size_t(ticks);
        }
        last=now;
        const auto changes=feed.apply(session,v,now);
        result.push_back(frame_result(session,now,changes,root["preview"].flag()));
    }
    return json::write(Value{Object{{"inspection",json::parse(config::orbit::explain(review))},
                                   {"frames",Value{std::move(result)}}}});
}
}
