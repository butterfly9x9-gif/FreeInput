/*
  Altered portable adaptation of SDL 3.4.16 SDL_hidapi_xboxone.c.
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>
  This software is provided 'as-is', without any express or implied warranty.
  In no event will the authors be held liable for any damages arising from
  the use of this software.
  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:
  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
  SDL's GIP framing is adapted under Zlib permission from medusalix/xone.
  Source SHA256: 701AC8BA4D0B21A980C2416002AE17E31076119C2E79648B6F793EB59C960229.
*/
#include "input/protocols/xbox_gip_usb.h"
#include "input/protocols/report_bytes.h"
#include "input/protocols/xbox_hid_state.h"
#include "input/sdl_devices.h"
#include "input/runtime_sync.h"
#include <algorithm>
#include <array>
#include <mutex>

namespace mapper::input::protocols {
namespace {
struct Header {std::uint8_t command{},options{},sequence{};std::uint32_t length{},offset{};};
struct Packet {Header h;std::span<const std::uint8_t> data;};
// SDL DecodeVariableInt/DecodeHeader, with explicit bounds/termination checks.
bool integer(std::span<const std::uint8_t> b,std::size_t& at,std::uint32_t& value) {
    value=0;for(unsigned i=0;i<4;++i){if(at==b.size())return false;const auto v=b[at++];
        value|=std::uint32_t(v&0x7f)<<(i*7);if(!(v&0x80))return true;}return false;
}
bool packets(std::span<const std::uint8_t> bytes,std::array<Packet,16>& result,unsigned& count) {
    count=0;std::size_t at=0;
    while(at<bytes.size()) {
        if(count&&std::all_of(bytes.begin()+at,bytes.end(),[](auto v){return v==0;}))break;
        if(count==result.size()||bytes.size()-at<4)return false;
        Header h;h.command=bytes[at++];h.options=bytes[at++];h.sequence=bytes[at++];
        if(!integer(bytes,at,h.length))return false;
        if((h.options&0x40)&&!(h.options&0x80))return false;
        if((h.options&0x80)&&!integer(bytes,at,h.offset))return false;
        if(h.length>bytes.size()-at)return false;
        result[count++]={h,bytes.subspan(at,h.length)};at+=h.length;
    }
    return count!=0;
}
bool state_packet(const Header& h){return !(h.options&0x0f)&&
    ((!(h.options&0x20)&&(h.command==0x20||h.command==0x0c))||((h.options&0x20)&&h.command==7));}
class Device final:public ProtocolDevice {
    enum class Phase {Complete,Identifying,Prepare};
    mutable RuntimeMutex mutex_;
    std::uint64_t next_feedback_ns_{};
    Phase phase_{Phase::Complete};bool series_,elite_,have_state_{},have_unmapped_{};
    std::array<std::uint8_t,14> last_main_{};
    DeviceIdentity identity_;
    ProtocolIO* io_{};std::uint8_t sequence_{};
    std::uint64_t due_{};UnifiedPhysicalInputFrame state_;
    const char* fault_{};
    // Bounded identification storage; not per-input allocation. Bigger identities
    // decline explicitly, rather than importing SDL's unbounded chunk heap.
    std::array<std::uint8_t,4096> chunk_{};
    std::size_t total_{},received_{};std::uint8_t chunk_command_{},chunk_sequence_{};
    std::uint8_t sequence(){if(++sequence_==0)++sequence_;return sequence_;}
    bool fail(const char* reason){fault_=reason;if(io_)io_->report_protocol_work_failure();return false;}
    bool send(std::span<const std::uint8_t> b){return io_&&io_->write(b)==int(b.size()) ? true : fail("GIP input lifecycle write denied/failed");}
    bool timer(std::uint64_t delay){due_=io_->monotonic_time_ns()+delay;return io_->schedule_work_at(due_) ? true : fail("GIP input deadline unavailable");}
    bool startup(){
        std::array<std::uint8_t,5> power{5,0x20,sequence(),1,0};if(!send(power))return false;
        std::array<std::uint8_t,7> led{0x0a,0x20,sequence(),3,0,1,0x14};if(!send(led))return false;
        std::array<std::uint8_t,6> security{6,0x20,sequence(),2,1,0};if(!send(security))return false;
        // SDL zero-strength startup configuration, not active vibration.
        std::array<std::uint8_t,13> rumble{9,0,sequence(),9,0,0x0f,0,0,0,0,0xff,0,0xeb};if(!send(rumble))return false;
        const auto feedback_time=io_->monotonic_time_ns();
        next_feedback_ns_=feedback_time<=UINT64_MAX-10'000'000ULL ? feedback_time+10'000'000ULL:UINT64_MAX;
        phase_=Phase::Prepare;return timer(50'000'000);
    }
    bool ack(const Header& h){
        if(!(h.options&0x10))return true;
        const auto used=h.offset+h.length;
        if(used>65535||((h.options&0x80)&&used>total_))return fail("GIP ACK length invalid");
        const auto left=(h.options&0x80)?total_-used:0;
        std::array<std::uint8_t,13> b{1,0x20,h.sequence?h.sequence:sequence(),9,0,h.command,0x20,
            std::uint8_t(used),std::uint8_t(used>>8),0,0,std::uint8_t(left),std::uint8_t(left>>8)};return send(b);
    }
    bool internal(const Header& h,std::span<const std::uint8_t> data) {
        if(h.options&0x0f)return true; // SDL child-device traffic is not controller state.
        if(!(h.options&0x20))return true;
        if(h.command==2){
            if(data.size()<28||wire::u16(data.data()+8)!=identity_.vendor_id||wire::u16(data.data()+10)!=identity_.product_id)
                return fail("GIP announce identity/length mismatch");
            if(have_state_)return fail("GIP reannounce requires explicit session restart");
            std::array<std::uint8_t,4> b{4,0x20,sequence(),0};if(!send(b))return false;
            phase_=Phase::Identifying;return timer(100'000'000);
        } else if(h.command==4&&phase_==Phase::Identifying)return startup();
        else if(h.command==3){phase_=Phase::Complete;due_=0;io_->cancel_scheduled_work();}
        return true;
    }
    bool process_aux(Packet p) {
        auto h=p.h;
        // Child/audio interfaces are outside this input-only session.
        if(h.options&0x0f)return true;
        if(h.options&0x80){
            if(h.command!=4||!(h.options&0x20))return fail("GIP chunked non-identification unsupported");
            if(h.options&0x40){
                if(total_||!h.offset||h.offset>chunk_.size())return fail("GIP identification allocation rejected");
                total_=h.offset;received_=0;chunk_command_=h.command;chunk_sequence_=h.sequence;h.offset=0;
            }
            if(!total_||h.command!=chunk_command_||h.sequence!=chunk_sequence_||h.offset!=received_||
               h.length>total_-received_)return fail("GIP chunk order/bounds invalid");
            if(!ack(h))return false;
            if(h.length){std::copy(p.data.begin(),p.data.end(),chunk_.begin()+received_);received_+=h.length;}
            else {if(received_!=total_)return fail("GIP identification incomplete");
                if(!internal(h,std::span{chunk_}.first(total_)))return false;total_=received_=0;}
        } else {
            if(!ack(h))return false;
            if(!(h.options&0x20)&&h.command==0x20&&phase_!=Phase::Complete){phase_=Phase::Complete;due_=0;io_->cancel_scheduled_work();return true;}
            if(!internal(h,p.data))return false;
        }
        return true;
    }
public:
    explicit Device(const DeviceIdentity& identity):series_(identity.product_id==0x0b12),
        elite_(identity.product_id==0x02e3||identity.product_id==0x0b00),identity_(identity){}
    DeviceCapabilities capabilities() const override {DeviceCapabilities c;c.button_count=elite_?15:series_?12:11;c.axis_count=6;c.hat_count=1;c.rumble=c.feedback_low_high=true;return c;}
    bool initialize(ProtocolIO& io) override {
        // Match SDL Microsoft startup: initially assume already initialized;
        // real announce transitions into identification/startup on same stream.
        io_=&io;state_={};state_.capabilities=capabilities();state_.buttons.resize(capabilities().button_count);
        state_.axes={0,-1,0,-1,-32768,-32768};state_.hats.resize(1);return true;
    }
    bool is_auxiliary_report(RawReport r) const noexcept override {
        std::lock_guard lock(mutex_);std::array<Packet,16> p{};unsigned n;
        if(!packets(r.bytes,p,n))return false;
        return phase_!=Phase::Complete||std::none_of(p.begin(),p.begin()+n,[](const auto& v){return state_packet(v.h);});
    }
    bool handle_auxiliary_report(RawReport r,ProtocolIO&) override {
        std::lock_guard lock(mutex_);std::array<Packet,16> p{};unsigned n;if(!packets(r.bytes,p,n))return false;
        for(unsigned i=0;i<n;++i)if(!process_aux(p[i]))return false;return true;
    }
    bool consume(RawReport r,UnifiedPhysicalInputFrame& out) override {
        std::lock_guard lock(mutex_);std::array<Packet,16> p{};unsigned n;if(!packets(r.bytes,p,n))return false;
        // Reject before processing if more than one state could create edges.
        if(std::count_if(p.begin(),p.begin()+n,[](const auto& v){return state_packet(v.h);})!=1)return false;
        auto next=state_;bool publish=false;
        for(unsigned i=0;i<n;++i){auto& v=p[i];const auto& h=v.h;const auto b=v.data;
            if(!state_packet(h)){if(!process_aux(v))return false;continue;}
            if(h.options&0x80)return false;
            if(h.command==7){if(b.empty()||!ack(h))return false;next.buttons[10]=(b[0]&1)!=0;}
            else if(h.command==0x0c){
                // SDL HandleUnmappedStatePacket: this is paddle state, not a
                // second copy of the main controls. Preserve sticks/Guide.
                if(!elite_||b.size()!=17)return false;
                if(!ack(h))return false;
                const bool mapped=b[15]!=0&&!std::equal(b.begin(),b.begin()+14,last_main_.begin());
                const auto paddles=mapped?0:b[14];
                for(unsigned k=0;k<4;++k)next.buttons[11+k]=(paddles&(1u<<k))!=0;
                have_unmapped_=true;
            }
            else {
                if(b.size()<14||b.size()>60||wire::u16(b.data()+2)>1023||wire::u16(b.data()+4)>1023)return false;
                if(series_&&b.size()!=32&&b.size()!=40&&b.size()!=44)return false;
                if(elite_&&b.size()!=14&&b.size()!=29&&b.size()!=34&&b.size()!=46&&b.size()!=47)return false;
                if(!ack(h))return false;
                if(elite_&&!have_unmapped_&&b.size()==46){
                    // SDL's exact input-enabling request; requires the existing
                    // initialization grant. No active rumble or new scheduler.
                    const std::array<std::uint8_t,6> enable{0x4d,0,0,2,7,0};if(!send(enable))return false;
                }
                for(unsigned k=0;k<4;++k)next.buttons[k]=(b[0]&(0x10u<<k))!=0;
                next.buttons[4]=(b[1]&0x10)!=0;next.buttons[5]=(b[1]&0x20)!=0;
                next.buttons[6]=(b[0]&8)!=0;next.buttons[7]=(b[0]&4)!=0;
                next.buttons[8]=(b[1]&0x40)!=0;next.buttons[9]=(b[1]&0x80)!=0;
                next.hats[0]=((b[1]&1)?1:0)|((b[1]&8)?2:0)|((b[1]&2)?4:0)|((b[1]&4)?8:0);
                for(unsigned k=0;k<4;++k){const auto value=wire::i16(b.data()+6+2*k);next.axes[k]=(k&1)?static_cast<std::int16_t>(~value):value;}
                for(unsigned k=0;k<2;++k){const auto value=wire::u16(b.data()+2+2*k);next.axes[4+k]=value==1023?32767:static_cast<std::int16_t>(int(value)*64-32768);
                    if(value==0&&b.size()==26&&(b[18]&(k?0x40:0x80)))next.axes[4+k]=32767;}
                if(series_)next.buttons[11]=(b[b.size()==44?18:14]&1)!=0;
                if(elite_&&!have_unmapped_){
                    unsigned paddles=0;
                    std::array<unsigned,4> bits{1,2,4,8};
                    if(b.size()==29){
                        bits={2,8,1,4};
                        if(std::equal(b.begin(),b.begin()+2,b.begin()+14))paddles=b[28];
                    }else if(b.size()==34){if(b[15]==0)paddles=b[14];}
                    else if(b.size()==46){if(b[19]==0)paddles=b[18];}
                    else if(b.size()==47){if(b[20]==0)paddles=b[14];}
                    for(unsigned k=0;k<4;++k)next.buttons[11+k]=(paddles&bits[k])!=0;
                }
                std::copy_n(b.begin(),14,last_main_.begin());
            }
            publish=true;
        }
        if(!publish||phase_!=Phase::Complete)return false;
        const std::array<unsigned,2> triggers{
            unsigned((int(next.axes[4])+32768)/64),unsigned((int(next.axes[5])+32768)/64)};
        if(!xbox_hid::publish(next,1023,triggers))return false;
        next.valid=true;next.timestamp_ns=r.arrival_timestamp_ns;next.sequence=r.sequence;
        state_=next;out=std::move(next);have_state_=true;return true;
    }
    bool control(std::uint32_t command,std::span<const std::uint8_t> strength,ProtocolIO& io) override {
        if(command!=2 || strength.size()!=2)return false;
        std::uint64_t wait{};
        {
            std::lock_guard lock(mutex_);
            if(io_!=&io || phase_!=Phase::Complete)return false;
            const auto now=io.monotonic_time_ns();
            if(next_feedback_ns_>now)wait=next_feedback_ns_-now;
        }
        // SDL 3.4.16 spaces USB Xbox One rumble writes by 10 ms. Waiting
        // occurs on the feedback worker, outside the input parser's mutex.
        if(wait>10'000'000ULL)return false;
        if(wait)io.delay_ms(static_cast<std::uint32_t>((wait+999'999)/1'000'000));
        const auto scale=[](std::uint8_t value){return std::uint8_t((unsigned(value)*257u)/655u);};
        const std::array<std::uint8_t,13> packet{9,0,0,9,0,0x0f,0,0,scale(strength[0]),scale(strength[1]),0xff,0,0xeb};
        std::lock_guard lock(mutex_);
        if(io_!=&io || phase_!=Phase::Complete)return false;
        if(io.write(packet)!=int(packet.size())) {fault_="GIP physical feedback write failed";return false;}
        const auto now=io.monotonic_time_ns();
        next_feedback_ns_=now<=UINT64_MAX-10'000'000ULL ? now+10'000'000ULL:UINT64_MAX;
        return true;
    }
    void on_scheduled_work(ProtocolIO&) override {
        std::lock_guard lock(mutex_);if(!due_||io_->monotonic_time_ns()<due_)return;
        if(phase_==Phase::Identifying)startup();else{phase_=Phase::Complete;due_=0;}
    }
    void shutdown(ProtocolIO& io) noexcept override {io.cancel_scheduled_work();std::lock_guard lock(mutex_);io_=nullptr;total_=received_=due_=next_feedback_ns_=0;state_={};}
    std::string diagnostic_summary() const override {return fault_?fault_:"";}
};
}
bool XboxGipUsbDriver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    if(bus==Bus::Usb && b.size()==13 &&
           b[0]==9 && b[1]==0 && b[2]==0 && b[3]==9 && b[4]==0 && b[5]==0x0f &&
           b[6]==0 && b[7]==0 && b[8]<=100 && b[9]<=100 && b[10]==0xff && b[11]==0 && b[12]==0xeb)
            return true;
    return false;
}
bool XboxGipUsbDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;if(c.source_kind!=InputSourceKind::RawReport||c.device_class!=SourceDeviceClass::Physical||
        i.bus!=Bus::Usb||i.vendor_id!=0x045e||i.interface_number!=0||!c.usb_interface)return false;
    const auto& u=*c.usb_interface;
    // Standard Microsoft and Elite GIP layouts. Adaptive remains distinct.
    return u.interface_class==0xff&&u.interface_subclass==0x47&&u.interface_protocol==0xd0&&
        (i.product_id==0x02d1||i.product_id==0x02dd||i.product_id==0x02ea||i.product_id==0x0b12||
         i.product_id==0x02e3||i.product_id==0x0b00)&&
        sdl_device_type(i.vendor_id,i.product_id)=="XBoxOneController";
}
std::unique_ptr<ProtocolDevice> XboxGipUsbDriver::create(const ProtocolCandidate& c) const {
    return matches(c)?std::make_unique<Device>(c.device.identity):nullptr;
}
bool XboxGipUsbDriver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    constexpr std::array<std::uint8_t,6> enable{0x4d,0,0,2,7,0};
    if(b.size()==enable.size()&&std::equal(b.begin(),b.end(),enable.begin()))return true;
    if(b.size()<4||!b[2])return false;
    if(b[0]==4)return b.size()==4&&b[1]==0x20&&b[3]==0;
    if(b[0]==5)return b.size()==5&&b[1]==0x20&&b[3]==1&&b[4]==0;
    if(b[0]==6)return b.size()==6&&b[1]==0x20&&b[3]==2&&b[4]==1&&b[5]==0;
    if(b[0]==0x0a)return b.size()==7&&b[1]==0x20&&b[3]==3&&b[4]==0&&b[5]==1&&b[6]==0x14;
    if(b[0]==9)return b.size()==13&&b[1]==0&&b[3]==9&&b[4]==0&&b[5]==0x0f&&
        b[6]==0&&b[7]==0&&b[8]==0&&b[9]==0&&b[10]==0xff&&b[11]==0&&b[12]==0xeb;
    return b[0]==1&&b.size()==13&&b[1]==0x20&&b[3]==9&&b[4]==0&&b[6]==0x20&&b[9]==0&&b[10]==0;
}
}
