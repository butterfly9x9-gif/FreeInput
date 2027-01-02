#include "platform/windows/live/source.h"
#include "input/active_contacts.h"
#include "platform/windows/preview_frame.h"
#include "platform/windows/live/device_key.h"
#include "config/json.h"

namespace mapper::platform::windows::live {
Entry describe_source(fi_stream::Choice c,fi_stream::Identity d){
    const auto& caps=d.caps;
    auto layout=config::orbit::describe({device_key(d.key),d.driver,d.vendor,d.product,
        unsigned(caps.button_count),unsigned(caps.axis_count),unsigned(caps.hat_count),
        unsigned(caps.touch_contacts),bool(caps.gyro),bool(caps.accel)});
    session::Device device{layout.key,layout.signature,d.temporary,size_t(caps.button_count),
        size_t(caps.axis_count),size_t(caps.hat_count)};
    return {std::move(device),std::move(layout),c,std::move(d)};
}
std::vector<Entry> enumerate(fi_stream::Discovery& scan){
    std::vector<Entry> result;
    for(auto c:scan.choices)result.push_back(describe_source(c,fi_stream::describe(scan,c)));
    return result;
}
Entry select_source(std::vector<Entry> entries,std::string_view key){
    Entry* selected=nullptr;
    for(auto& e:entries)if(e.device.key==key||e.identity.key==key){
        if(selected)throw std::invalid_argument("ambiguous source");
        selected=&e;
    }
    if(!selected)throw std::invalid_argument("source unavailable");
    // Older SDK clients can still present a raw key. Only the document check
    // uses that alias. The worker always reopens with the canonical device.
    selected->layout.key=key;
    return std::move(*selected);
}
std::string describe_sources(const std::vector<Entry>& entries){
    using config::json::Value;
    using Object=Value::Object;
    using Array=Value::Array;
    auto number=[](auto n){return Value{config::json::Number{std::to_string(n)}};};
    Array items;
    for(auto& e:entries){
        auto& d=e.identity;
        auto& s=e.layout;
        Array ports,order;
        for(auto& b:s.buttons)order.push_back(Value{b});
        for(auto& p:s.ports)ports.push_back(Value{p});
        items.push_back(Value{Object{{"key",Value{s.key}},{"signature",Value{s.signature}},
            {"temporary",Value{d.temporary}},{"driver",Value{d.driver}},{"kind",Value{s.kind}},
            {"vendor",number(d.vendor)},{"product",number(d.product)},{"bus",number(d.bus)},
            {"buttons",number(e.device.keys)},{"axes",number(e.device.axes)},{"hats",number(e.device.hats)},
            {"gyro",Value{s.gyro}},{"accel",Value{bool(d.caps.accel)}},{"contacts",number(s.contacts)},
            {"order",Value{std::move(order)}},{"ports",Value{std::move(ports)}}}});
    }
    return config::json::write(Value{std::move(items)});
}
session::Attach Input::connect(const session::Device& expected,bool feedback){
    using session::Attach;
    auto scan=std::make_shared<fi_stream::Discovery>();
    bool found=false;
    for(auto& entry:enumerate(*scan))if(entry.device.key==expected.key){
        if(found||entry.device!=expected)return Attach::Changed;
        choice_=entry.choice;found=true;
    }
    if(!found)return Attach::Missing;
    if(feedback&&choice_.second)throw std::invalid_argument("feedback requires a single physical endpoint");
    auto stream=std::make_unique<fi_stream::Stream>();
    stream->scan=std::move(scan);
    stream->feedback=feedback;
    stream->preview=monitor_;
    if(!stream->open(choice_))return Attach::Missing;
    std::lock_guard lock(lifetime_);
    stream_=std::move(stream);
    return Attach::Connected;
}
void Input::disconnect()noexcept{
    std::unique_ptr<fi_stream::Stream> old;
    {std::lock_guard lock(lifetime_); old=std::move(stream_);}
}
std::string Input::preview(const session::Estimate& calibration){
    fi_stream::Frame f;
    app::BehaviorDelivery::Step step{};
    bool ordered=false;
    {
        std::lock_guard lock(lifetime_);
        if(!stream_)return {};
        int status=fi_stream::read_frame(stream_.get(),-1,f,step,ordered);
        if(status==-2)return R"({"discontinuity":true})";
        if(status<=0)return {};
    }
    return fi_stream::preview_json(f,step,ordered,false,calibration);
}
std::vector<app::InputEndpoint> selected_endpoints(fi_stream::Discovery& scan,fi_stream::Choice choice){
    std::vector<app::InputEndpoint> result{scan.endpoint(choice.first)};
    if(choice.second)result.push_back(scan.endpoint(*choice.second));
    return result;
}
std::vector<app::InputEndpoint> Input::endpoints(){
    return selected_endpoints(*stream_->scan,choice_);
}
std::uint64_t Input::instance(){return stream_->scan->endpoint(choice_.first).instance;}
bool Input::rumble(std::uint64_t id,const std::array<std::uint8_t,2>& value){
    return stream_&&stream_->feedback&&id==instance()&&stream_->sessions.front()->control(2,value);
}
void Input::arm(bool ordered){reader_.arm(*stream_,ordered);}
void ReportReader::arm(fi_stream::Stream& s,bool ordered){
    measurement_=segment_=0;
    fi_stream::arm(&s,ordered?2:1);
    std::lock_guard guard(s.lock);
    if(!s.armed)throw std::runtime_error("cannot arm input");
}
void Input::disarm()noexcept{if(stream_)fi_stream::arm(stream_.get(),0);}
session::Read Input::read(unsigned wait,session::Frame& result){
    return reader_.read(*stream_,wait,result);
}
session::Read ReportReader::read(fi_stream::Stream& s,unsigned wait,session::Frame& result){
    using session::Read;
    fi_stream::Frame f;app::BehaviorDelivery::Step step;bool ordered=false;
    auto status=fi_stream::read_frame(&s,int(wait),f,step,ordered);
    if(status<0){
        std::lock_guard guard(s.lock);
        return s.overflow?Read::Overflow:Read::Lost;
    }
    if(!status)return Read::Idle;
    s.buttons.assign(f.buttons.begin(),f.buttons.end());
    s.axes.assign(f.axes.begin(),f.axes.end());
    s.hats.assign(f.hats.begin(),f.hats.end());
    fingers_.clear();
    mapper::input::active_contacts(f.touch,[&](double x,double y,int id){fingers_.push_back({x,y,id});});
    auto& o=result.data;
    o.keys=s.buttons;o.axes=s.axes;o.hats=s.hats;o.fingers=fingers_;
    for(int i=0;i<3;++i){o.gyro[i]=f.gyro[i];o.accel[i]=f.accel[i];}
    result.arrival=f.timestamp_ns?f.timestamp_ns:fi_stream::Stream::now();
    result.received=step.receipt;
    result.sequence=f.sequence;result.basis=std::uint8_t(step.basis);
    o.motion=step.fresh;
    if(step.fresh){
        measurement_=step.measurement;segment_=step.segment;
    }
    // A key-only report must not advance the IMU clock.
    o.report_time=result.arrival;
    o.measurement=ordered?measurement_:result.arrival;
    o.imu_segment=segment_;
    return Read::Sample;
}
}
