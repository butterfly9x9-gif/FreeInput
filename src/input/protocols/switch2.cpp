/*
  Altered portable adaptation of SDL 3.4.16 SDL_hidapi_switch2.c,
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>.
  Code and logic contributed by Valve Corporation under the SDL zlib license.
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
*/
#include "input/protocols/switch2.h"
#include "input/protocols/report_bytes.h"
#include <limits>
#include "input/hid_sensor_encoding.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace mapper::input::protocols {
namespace {
// InitUSB's exact setup packets; no active rumble/LED control API is exposed.
const std::vector<std::vector<std::uint8_t>> setup{
    {7,0x91,0,1,0,0,0,0},
    {0x0c,0x91,0,2,0,4,0,0,0x27,0,0,0},
    {0x11,0x91,0,1,0,0,0,0},
    {0x0a,0x91,0,8,0,0x14,0,0,1,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xff,0x35,0,0x46,0,0,0,0,0,0,0,0},
    {0x0c,0x91,0,4,0,4,0,0,0x27,0,0,0},
    {1,0x91,0,0x0c,0,0,0,0}, {1,0x91,0,1,0,0,0,0},
    {8,0x91,0,2,0,4,0,0,1,0,0,0},
    {3,0x91,0,0x0a,0,4,0,0,5,0,0,0},
    {3,0x91,0,0x0d,0,8,0,0,1,0,0xff,0xff,0xff,0xff,0xff,0xff}};
constexpr std::array<std::uint32_t,7> flash_addresses{0x13000,0x13040,0x13080,0x130c0,0x13100,0x1fc040,0x1fc080};
std::uint32_t u32(const std::uint8_t* b) {return std::uint32_t(b[0])|(std::uint32_t(b[1])<<8)|(std::uint32_t(b[2])<<16)|(std::uint32_t(b[3])<<24);}
unsigned x12(const std::uint8_t* p){return p[0]|((p[1]&15)<<8);}
unsigned y12(const std::uint8_t* p){return (p[1]>>4)|(p[2]<<4);}
struct Axis {
    unsigned neutral{},max{},min{};
    std::int16_t map(unsigned value,bool invert) const {
        float v;
        if(neutral && min && max) {
            v=float(value)-float(neutral);v/=v<0 ? float(min):float(max);
            v=std::clamp(v*32767.f,-32768.f,32767.f);
        } else v=float(value)*65535.f/4096.f-32768.f;
        const auto result=static_cast<std::int16_t>(v);
        return invert ? static_cast<std::int16_t>(~result):result;
    }
};
struct Stick {
    Axis x,y;
    void parse(const std::uint8_t* p) {
        x={x12(p),x12(p+3),x12(p+6)};y={y12(p),y12(p+3),y12(p+6)};
    }
};
std::shared_ptr<const HidInputDescription> logical_description(std::uint16_t product) {
    const auto make=[](std::uint16_t model) {
        auto d=std::make_shared<HidInputDescription>();
        d->origin=HidInputDescription::Origin::ProtocolLogical;
        d->numbered_reports=true;d->semantic_extension_version=1;
        d->buttons=model==0x2069?15:13;d->axes=model==0x2069?6:2;
        d->hats=model==0x2066?0:1;
        d->collections={{1,5,UINT16_MAX,0,1},{0x20,0x76,UINT16_MAX,0,1},
                        {0x20,0x73,UINT16_MAX,0,1}};
        const auto add=[&](std::uint16_t page,std::uint16_t usage,std::uint16_t collection,
                           HidFieldKind kind,std::uint8_t bits,std::int64_t min,std::int64_t max,
                           unsigned channel=0) {
            HidInputField f{};f.usage_page=page;f.usage=f.usage_min=f.usage_max=usage;
            f.link_collection=collection;f.report_id=1;f.kind=kind;f.bit_size=bits;
            f.logical_min=min;f.logical_max=max;f.variable=true;
            f.address=HidFieldAddress::Logical;f.control_index=channel;
            d->fields.push_back(f);
        };
        for(unsigned i=0;i<d->buttons;++i)
            add(9,static_cast<std::uint16_t>(i+1),0,HidFieldKind::Button,1,0,1,i);
        constexpr std::array<std::uint16_t,6> axes{0x30,0x31,0x33,0x34,0x32,0x35};
        for(unsigned i=0;i<d->axes;++i)add(1,axes[i],0,HidFieldKind::Axis,16,-32768,32767,i);
        constexpr const char* axes_names[]{"left_stick_x","left_stick_y","right_stick_x","right_stick_y","ZL_axis","ZR_axis"};
        for(auto& field:d->fields)if(field.kind==HidFieldKind::Axis){
            const auto index=field.control_index+(model==0x2066 ? 2u:0u);
            field.editor_semantic=axes_names[index];
        }
        if(d->hats) {
            for(const auto usage:{0x90,0x91,0x92,0x93})
                add(1,usage,0,HidFieldKind::Button,1,0,1);
            add(1,0x39,0,HidFieldKind::Hat,4,0,7);d->fields.back().has_null=true;
        }
        for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis) {
            const bool gyro=kind==0;
            add(0x20,static_cast<std::uint16_t>((gyro?0x457:0x453)+axis),
                static_cast<std::uint16_t>(kind+1),HidFieldKind::Unsupported,32,
                -2147483647,2147483647);
            auto& f=d->fields.back();f.has_null=true;f.unit=gyro?0xF012:0xE011;
            f.unit_exponent=-6;f.physical_min=-2147483647;f.physical_max=2147483647;
        }
        for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis) {
            add(0xff00,static_cast<std::uint16_t>(0x100+kind*3+axis),
                static_cast<std::uint16_t>(kind+1),HidFieldKind::Unsupported,32,
                -32768,32767);
            d->fields.back().has_null=true;
        }
        return d;
    };
    if(product==0x2069){static const auto d=make(0x2069);return d;}
    if(product==0x2067){static const auto d=make(0x2067);return d;}
    static const auto right=make(0x2066);return right;
}
bool publish_logical_hid(UnifiedPhysicalInputFrame& f,std::span<const std::uint8_t> b) {
    const auto& d=*f.hid_description;
    if(f.buttons.size()!=d.buttons||f.axes.size()!=d.axes||f.hats.size()!=d.hats)return false;
    f.hid_report_fields.clear();f.hid_report_fields.reserve(d.fields.size());
    f.hid_sensor_sample_times.clear();
    const auto emit=[&](std::int64_t logical) {
        const auto index=static_cast<std::uint32_t>(f.hid_report_fields.size());
        const auto& field=d.fields[index];HidReportFieldValue v{};
        v.field_index=index;v.usage_page=field.usage_page;v.usage=field.usage;
        v.usage_min=field.usage_min;v.usage_max=field.usage_max;
        v.report_id=field.report_id;v.bit_size=field.bit_size;
        v.logical_min=field.logical_min;v.logical_max=field.logical_max;
        v.logical_value=logical;v.variable=true;v.has_null=field.has_null;
        v.valid=logical>=field.logical_min&&logical<=field.logical_max;
        f.hid_report_fields.push_back(v);
    };
    for(bool down:f.buttons)emit(down?1:0);
    for(auto axis:f.axes)emit(axis);
    if(d.hats) {
        const unsigned mask=f.hats[0];
        if(mask>15)return false;
        for(const unsigned bit:{1u,4u,2u,8u})emit((mask&bit)!=0);
        constexpr std::array<std::uint8_t,16> direction{
            8,0,2,1,4,8,3,8,6,7,8,8,5,8,8,8};
        emit(direction[mask]);
    }
    for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis) {
        if(f.sensor_samples.empty()){emit(std::numeric_limits<std::int32_t>::min());continue;}
        const auto& sample=f.sensor_samples.front();
        const auto encoded=hid_sensor_micro_units(kind==0?sample.gyro[axis]:sample.accel[axis]);
        if(!encoded)return false;
        emit(*encoded);
    }
    // Vendor Usages retain the six exact wire counts in packet X/Y/Z order;
    // the standard SI fields above carry the separately oriented values.
    constexpr std::array<unsigned,6> raw_offset{0x37,0x39,0x3b,0x31,0x33,0x35};
    for(const auto at:raw_offset)emit(f.sensor_samples.empty()?32768:wire::i16(b.data()+at));
    if(!f.sensor_samples.empty())for(const std::uint16_t collection:{1,2}) {
        const auto& sample=f.sensor_samples.front();
        f.hid_sensor_sample_times.push_back({collection,0,sample.timestamp_ns,
            sample.source_arrival_timestamp_ns,sample.timing,sample.measurement_time});
    }
    return true;
}
class Device final : public ProtocolDevice {
    std::uint16_t product_;
    UsbControlIO* control_{};
    UsbBulkIO* bulk_{};
    std::uint8_t in_{},out_{};
    bool claimed_{};
    Stick left_,right_;
    std::array<float,3> bias_{};
    unsigned samples_{};
    std::uint32_t first_tick_{},last_tick_{};
    std::uint64_t coefficient_{10000},time_{},segment_{1};
    float gyro_coefficient_{34.8f};
    bool ready_{},clock_initialized_{};
    std::string fault_;
    bool fail(std::string message){fault_=std::move(message);return false;}
    bool send(std::span<const std::uint8_t> b) {
        std::array<std::uint8_t,80> packet{};
        if(b.size()>packet.size())return false;
        std::copy(b.begin(),b.end(),packet.begin());
        return bulk_->transfer(out_,std::span(packet).first(b.size()),1000)==static_cast<int>(b.size());
    }
    int receive(std::span<std::uint8_t> b) {
        std::size_t total=0;
        while(total<b.size()) {
            const auto n=std::min<std::size_t>(64,b.size()-total);
            const int read=bulk_->transfer(in_,b.subspan(total,n),100);
            if(read<=0 || read>static_cast<int>(n))return -1;
            total+=read;
            if(read<static_cast<int>(n))break;
        }
        return static_cast<int>(total);
    }
    bool flash(std::uint32_t address,std::array<std::uint8_t,64>& data) {
        std::array<std::uint8_t,16> command{2,0x91,0,1,0,8,0,0};
        for(unsigned i=0;i<4;++i)command[12+i]=std::uint8_t(address>>(8*i));
        std::array<std::uint8_t,80> reply{};
        if(!send(command) || receive(reply)!=80)return false;
        std::copy_n(reply.begin()+16,64,data.begin());return true;
    }
public:
    explicit Device(std::uint16_t p):product_(p){}
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override {
        return logical_description(product_);
    }
    DeviceCapabilities capabilities() const override {
        DeviceCapabilities c;c.button_count=product_==0x2069 ? 15:13;
        c.axis_count=product_==0x2069 ? 6:2;c.hat_count=product_==0x2066 ? 0:1;
        c.gyro=c.accel=true;return c;
    }
    bool initialize(ProtocolIO& io) override {
        control_=io.usb_control_io();bulk_=io.usb_bulk_io();
        if(!control_ || !bulk_)return fail("SWITCH2_USB_COMPANION_UNAVAILABLE: HID discovered but same-device WinUSB initialization interface is unavailable; no driver changes were made");
        const auto endpoints=control_->bulk_endpoints();
        unsigned ins=0,outs=0;
        for(const auto& e:endpoints)if(e.interface_number==1 && e.max_packet_bytes) {
            if(e.address&0x80){in_=e.address;++ins;}else{out_=e.address;++outs;}
        }
        if(ins!=1 || outs!=1)return fail("SWITCH2_USB_ENDPOINTS_INVALID: expected one input and one output bulk endpoint on interface 1");
        if(!control_->claim_interface(1))return fail("SWITCH2_USB_INTERFACE_BUSY: initialization interface could not be claimed");
        claimed_=true;
        // Unlike SDL's warning-and-zero fallback, reject a failed/short read.
        // Never use unreceived calibration bytes as physical facts.
        for(const auto address:flash_addresses) {
            std::array<std::uint8_t,64> data{};
            if(!flash(address,data))return fail("SWITCH2_CALIBRATION_READ_FAILED address="+std::to_string(address)+" expected_bytes=80; incomplete calibration was not used");
            if(address==0x13040)for(unsigned i=0;i<3;++i) {
                bias_[i]=std::bit_cast<float>(u32(data.data()+4+4*i));
                if(!std::isfinite(bias_[i]))return fail("SWITCH2_CALIBRATION_INVALID: non-finite factory gyro bias");
            }
            if(address==0x13080)left_.parse(data.data()+0x28);
            if(address==0x130c0)right_.parse(data.data()+0x28);
            if((address==0x1fc040 || address==0x1fc080) && data[0]==0xb2 && data[1]==0xa1)
                (address==0x1fc040 ? left_:right_).parse(data.data()+2);
        }
        unsigned step=0;
        for(const auto& packet:setup) {
            ++step;
            std::array<std::uint8_t,64> reply{};
            if(!send(packet))return fail("SWITCH2_SETUP_WRITE_FAILED step="+std::to_string(step));
            if(receive(reply)<=0)return fail("SWITCH2_SETUP_REPLY_MISSING step="+std::to_string(step));
        }
        return true;
    }
    std::string diagnostic_summary() const override{return fault_.empty()?"SWITCH2_USB_INITIALIZED":fault_;}
    bool consume(RawReport r,UnifiedPhysicalInputFrame& frame) override {
        const auto b=r.bytes;
        if(b.size()<64)return false;
        UnifiedPhysicalInputFrame f;f.capabilities=capabilities();
        f.buttons.resize(16);f.axes={0,0,0,0,-32768,-32768};f.hats.resize(1);
        const bool left=product_==0x2067,right=product_==0x2066;
        // Numbered controls; no Gamepad layout interpretation in Core. Keep
        // individual SL/SR, C and rear inputs instead of pretending a joined pair.
        if(!left) {
            for(unsigned i=0;i<4;++i)f.buttons[i]=(b[5]&(1u<<i))!=0;
            f.buttons[5]=(b[5]&0x40)!=0;
            f.buttons[7]=(b[6]&2)!=0;f.buttons[8]=(b[6]&4)!=0;
            f.buttons[10]=(b[6]&0x10)!=0;f.buttons[12]=(b[6]&0x40)!=0;
            f.buttons[13]=(b[8]&1)!=0;f.axes[5]=(b[5]&0x80)?32767:-32768;
            const auto& calibration=right ? left_:right_;
            f.axes[2]=calibration.x.map(x12(b.data()+14),false);
            f.axes[3]=calibration.y.map(y12(b.data()+14),true);
            if(right){f.buttons[14]=(b[5]&0x10)!=0;f.buttons[15]=(b[5]&0x20)!=0;}
        }
        if(!right) {
            f.buttons[4]=(b[7]&0x40)!=0;f.buttons[6]=(b[6]&1)!=0;
            f.buttons[9]=(b[6]&8)!=0;f.buttons[11]=(b[6]&0x20)!=0;
            f.buttons[14]=(b[8]&2)!=0;f.axes[4]=(b[7]&0x80)?32767:-32768;
            f.hats[0]=((b[7]&2)?1:0)|((b[7]&4)?2:0)|((b[7]&1)?4:0)|((b[7]&8)?8:0);
            f.axes[0]=left_.x.map(x12(b.data()+11),false);f.axes[1]=left_.y.map(y12(b.data()+11),true);
            if(left) {
                // Preserve four direction buttons and both rail buttons too.
                for(unsigned i=0;i<4;++i)f.buttons[i]=(b[7]&(1u<<i))!=0;
                f.buttons[13]=(b[7]&0x10)!=0;f.buttons[15]=(b[7]&0x20)!=0;
            }
        }
        if(left || right) {
            // A single physical unit has one stick, not six fictional axes.
            // Preserve all eight byte-5/7 controls plus the four system bits
            // and its rear grip. Numbering is physical, not SDL mini-mode layout.
            f.buttons.assign(13,false);
            const auto controls=left ? b[7]:b[5];
            for(unsigned i=0;i<8;++i)f.buttons[i]=(controls&(1u<<i))!=0;
            constexpr std::array<unsigned,4> lbits{0,3,4,5},rbits{1,2,4,6};
            const auto& bits=left ? lbits:rbits;
            for(unsigned i=0;i<4;++i)f.buttons[8+i]=(b[6]&(1u<<bits[i]))!=0;
            f.buttons[12]=(b[8]&(left ? 2:1))!=0;
            if(right){f.axes[0]=f.axes[2];f.axes[1]=f.axes[3];}
            f.axes.resize(2);
            if(right)f.hats.clear();
        }
        f.buttons.resize(f.capabilities.button_count);
        const auto tick=u32(b.data()+0x2b);
        if(tick && !ready_) {
            ++samples_;
            if(samples_>=5 && !first_tick_){first_tick_=tick;samples_=0;}
            else if(samples_==100) {
                const auto coeff=1000ull*std::uint32_t(tick-first_tick_)/(samples_*4);
                if((coeff+100000)/200000==5){coefficient_=10000;gyro_coefficient_=34.8f;ready_=true;}
                else if(coeff){coefficient_=10000000000ull/coeff;gyro_coefficient_=40.f;ready_=coefficient_!=0;}
                else{first_tick_=0;samples_=0;}
            }
        }
        if(ready_ && tick) {
            if(clock_initialized_) {
                const auto delta=std::uint32_t(tick-last_tick_);
                const auto ns=std::uint64_t(delta)*coefficient_/10;
                if(ns>1'000'000'000){++segment_;time_=0;}else time_+=ns;
            }
            clock_initialized_=true;last_tick_=tick;
            SensorSample s;s.timestamp_ns=r.arrival_timestamp_ns;
            s.source_arrival_timestamp_ns=r.arrival_timestamp_ns;
            s.timing=SensorTiming::DeviceClockAnchored;s.measurement_time=SensorMeasurementTime{time_,segment_};
            constexpr float accel_scale=9.80665f*8.f/32767.f;
            s.accel={wire::i16(b.data()+0x31)*accel_scale,wire::i16(b.data()+0x35)*accel_scale,-wire::i16(b.data()+0x33)*accel_scale};
            s.gyro={wire::i16(b.data()+0x37)*gyro_coefficient_/32767.f-bias_[0],
                wire::i16(b.data()+0x3b)*gyro_coefficient_/32767.f-bias_[2],
                -wire::i16(b.data()+0x39)*gyro_coefficient_/32767.f+bias_[1]};
            if(left || right)for(auto* v:{&s.gyro,&s.accel}) {
                const auto x=(*v)[0],z=(*v)[2];(*v)[0]=left ? z:-z;(*v)[2]=left ? -x:x;
            }
            f.gyro=s.gyro;f.accel=s.accel;f.sensor_timestamp_ns=s.timestamp_ns;f.sensor_samples.push_back(s);
        }
        f.hid_description=logical_description(product_);
        if(!publish_logical_hid(f,b))return false;
        f.valid=true;f.timestamp_ns=r.arrival_timestamp_ns;f.sequence=r.sequence;
        frame=std::move(f);return true;
    }
    void shutdown(ProtocolIO&) noexcept override {
        if(claimed_ && control_)control_->release_interface(1);
        claimed_=false;control_=nullptr;bulk_=nullptr;
    }
};
}
bool Switch2UsbDriver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    return c.source_kind==InputSourceKind::RawReport && c.device_class!=SourceDeviceClass::Virtual &&
        i.bus==Bus::Usb && i.vendor_id==0x057e && (i.product_id==0x2069 || i.product_id==0x2067 || i.product_id==0x2066) &&
        i.usage_page==1 && (i.usage==4 || i.usage==5);
}
ProtocolDriver::PairRole Switch2UsbDriver::pair_role(const ProtocolCandidate& c) const noexcept {
    if(!matches(c))return PairRole::None;
    return c.device.identity.product_id==0x2067 ? PairRole::JoyCon2Left :
           c.device.identity.product_id==0x2066 ? PairRole::JoyCon2Right : PairRole::None;
}
bool Switch2UsbDriver::permits_input_usb_interface(std::uint8_t n) const noexcept {return n==1;}
bool Switch2UsbDriver::permits_input_usb_bulk(const UsbEndpointInfo& e,std::span<const std::uint8_t> b,std::uint32_t timeout) const noexcept {
    if(e.interface_number!=1 || !e.max_packet_bytes || b.empty())return false;
    if(e.address&0x80)return b.size()<=64 && timeout==100;
    if(timeout!=1000)return false;
    if(std::any_of(setup.begin(),setup.end(),[&](const auto& p){return std::equal(p.begin(),p.end(),b.begin(),b.end());}))return true;
    if(b.size()!=16 || b[0]!=2 || b[1]!=0x91 || b[2]!=0 || b[3]!=1 || b[4]!=0 || b[5]!=8 ||
        std::any_of(b.begin()+6,b.begin()+12,[](auto x){return x!=0;}))return false;
    return std::find(flash_addresses.begin(),flash_addresses.end(),u32(b.data()+12))!=flash_addresses.end();
}
std::unique_ptr<ProtocolDevice> Switch2UsbDriver::create(const ProtocolCandidate& c) const {
    return matches(c) ? std::make_unique<Device>(c.device.identity.product_id):nullptr;
}
}
