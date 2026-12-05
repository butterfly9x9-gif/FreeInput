#include "input/protocols/ps4.h"
#include "input/protocols/sdl_ps4_wire.h"
#include "input/protocols/report_bytes.h"
#include "input/sdl_devices.h"
#include "input/protocols/sensor_measurement_clock.h"
#include "input/hid_sensor_encoding.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <atomic>
#include <sstream>
#include <numeric>

// PORT_ADAPT SDL 3.4.16 SDL_hidapi_ps4.c: InitDevice, LoadOfficialCalibrationData,
// LoadCalibrationData, HandleStatePacket, IsPacketValid and UpdateDevice framing.
// Altered portable subset. Original SDL/Valve zlib notice and source hash are
// retained in mechanically extracted sdl_ps4_wire.h. No joystick/event glue.
namespace mapper::input::protocols {
namespace {
constexpr double pi=3.14159265358979323846,gravity=9.80665;
constexpr unsigned ds4_touch_width=1920,ds4_touch_height=942;
bool capability_packet(std::span<const std::uint8_t> b,int n) {return n>=48&&n<=int(b.size())&&b[0]==3&&b[2]==0x27;}
std::shared_ptr<const HidInputDescription> ps4_description(bool sensors,bool touch) {
    auto d=std::make_shared<HidInputDescription>();
    d->origin=HidInputDescription::Origin::ProtocolLogical;
    d->semantic_extension_version=1;d->numbered_reports=true;
    d->buttons=12;d->axes=6;d->hats=1;
    d->collections.push_back({1,5,UINT16_MAX,0,1});
    if(sensors){d->collections.push_back({0x20,0x76,UINT16_MAX,0,1});
                d->collections.push_back({0x20,0x73,UINT16_MAX,0,1});}
    if(touch){const auto pad=static_cast<std::uint16_t>(d->collections.size());
        d->collections.push_back({0x0d,5,UINT16_MAX,0,1});
        d->collections.push_back({0x0d,0x22,pad,0,2});
        d->collections.push_back({0x0d,0x22,pad,1,2});}
    const auto add=[&](std::uint16_t page,std::uint16_t usage,std::uint16_t collection,
                       HidFieldKind kind,std::uint8_t bits,std::int64_t min,std::int64_t max,
                       std::uint32_t channel=0) {
        HidInputField f{};f.usage_page=page;f.usage=f.usage_min=f.usage_max=usage;
        f.report_id=1;f.bit_size=bits;f.logical_min=min;f.logical_max=max;
        f.link_collection=collection;f.kind=kind;f.control_index=channel;
        f.variable=true;f.address=HidFieldAddress::Logical;d->fields.push_back(f);
    };
    for(unsigned i=0;i<12;++i)add(9,static_cast<std::uint16_t>(i+1),0,HidFieldKind::Button,1,0,1,i);
    constexpr std::array<std::uint16_t,6> axes{0x30,0x31,0x33,0x34,0x32,0x35};
    for(unsigned i=0;i<6;++i)add(1,axes[i],0,HidFieldKind::Axis,8,0,255,i);
    add(1,0x39,0,HidFieldKind::Hat,4,0,7);d->fields.back().has_null=true;
    if(sensors)for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis) {
        const bool gyro=kind==0;
        add(0x20,static_cast<std::uint16_t>((gyro?0x457:0x453)+axis),
            static_cast<std::uint16_t>(kind+1),HidFieldKind::Unsupported,32,
            -2147483647,2147483647);
        auto& f=d->fields.back();f.unit=gyro?0xF012:0xE011;f.unit_exponent=gyro?-7:-5;
        f.physical_min=-2147483647;f.physical_max=2147483647;f.has_null=true;
    }
    if(touch)for(unsigned finger=0;finger<2;++finger) {
        const auto collection=static_cast<std::uint16_t>(d->collections.size()-2+finger);
        add(0x0d,0x42,collection,HidFieldKind::Button,1,0,1);
        add(0x0d,0x51,collection,HidFieldKind::Unsupported,7,0,127);
        add(1,0x30,collection,HidFieldKind::Axis,12,0,ds4_touch_width-1);d->fields.back().has_null=true;
        add(1,0x31,collection,HidFieldKind::Axis,12,0,ds4_touch_height-1);d->fields.back().has_null=true;
    }
    if(sensors)for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis)
        add(0xff00,static_cast<std::uint16_t>(0x100+kind*3+axis),
            static_cast<std::uint16_t>(kind+1),HidFieldKind::Unsupported,32,-32768,32767);
    if(sensors)for(unsigned i=0;i<6;++i)d->fields[d->fields.size()-1-i].has_null=true;
    return d;
}
class Device final:public ProtocolDevice {
    bool bluetooth_,sony_,strike_,dongle_,sensors_{},touch_{};
    double gyro_unit_=pi/(16.*180.),accel_unit_=gravity/8192.;
    std::array<double,6> bias_{},scale_{1,1,1,1,1,1};
    bool have_tick_{};std::uint16_t tick_{},valid_crc_packets_{};std::uint64_t ticks_{},anchor_{},sample_ns_{},last_arrival_{};
    std::atomic<std::uint64_t> last_report_{};
    std::atomic<bool> enhanced_seen_{};
    SensorMeasurementClock measurement_clock_;
    std::shared_ptr<const HidInputDescription> hid_description_;
    // Read-only evidence, owned by this device. No per-report strings or I/O.
    std::array<std::int16_t,6> diagnostic_raw_{};
    std::uint64_t diagnostic_samples_{},same_tick_{},same_imu_{},changed_gyro_{},changed_accel_{},same_run_{},max_same_run_{};
    std::uint64_t repeated_time_{},advanced_tick_repeated_time_{},segments_{},ahead_reanchors_{};
    std::uint64_t first_sensor_arrival_{},positive_deltas_{},delta_tick_sum_{},delta_gcd_{},delta_min_{},delta_max_{},measurement_resets_{};
    std::array<std::uint64_t,3> repeated_gyro_abs_delta_{},repeated_gyro_max_delta_{};
    struct Example {std::uint64_t sequence{},arrival_delta{},time_delta{};std::uint16_t previous{},tick{};std::array<std::int16_t,6> before{},after{};};
    std::array<Example,6> examples_{};unsigned example_count_{};
    const char* fault_{};
public:
    explicit Device(const DeviceIdentity& i):bluetooth_(i.bus==Bus::Bluetooth),sony_(i.vendor_id==0x054c),strike_(sony_&&i.product_id==0x05c5),dongle_(sony_&&i.product_id==0x0ba0),sensors_(sony_),touch_(sony_) {}
    DeviceCapabilities capabilities() const override {
        DeviceCapabilities c;c.button_count=12;c.axis_count=6;c.hat_count=1;
        c.gyro=c.accel=sensors_;c.touch_contacts=touch_ ? 2:0;c.battery=sony_;
        c.rumble=c.feedback_low_high=sony_ && !dongle_;
        return c;
    }
    std::shared_ptr<const HidInputDescription> declared_hid_description() const override {
        // Sony's enhanced logical fields are protocol-defined. A third-party
        // PS4 extension is only known after Feature 03 has been read.
        return sony_ ? ps4_description(true,true) : hid_description_;
    }
    bool initialize(ProtocolIO& io) override {
        if(dongle_) {
            std::array<std::uint8_t,64> serial{};serial[0]=0x12;
            const auto n=io.get_feature(serial);
            if(n<7||n>int(serial.size())||serial[0]!=0x12||
               std::none_of(serial.begin()+1,serial.begin()+7,[](auto v){return v!=0;}))
                {fault_="PS4_DONGLE_NO_CONNECTED_CONTROLLER feature12 unavailable/empty";return false;}
        }
        sensors_=touch_=sony_;
        if(!sony_) {
            std::array<std::uint8_t,64> feature{};feature[0]=3;const auto n=io.get_feature(feature);
            // HidD_GetFeature returns the requested buffer length, unlike SDL
            // HIDAPI's actual count. Accept the 48-byte payload in a padded 64
            // buffer only with the protocol signature; never infer capabilities
            // merely from the static classification table.
            if(capability_packet(feature,n)) {
                // Instrument/device-specific extensions require separate knowledge.
                if(feature[5]!=0)return false;
                sensors_=(feature[4]&2)!=0;touch_=(feature[4]&0x40)!=0;
                const auto gn=wire::u16(feature.data()+10),gd=wire::u16(feature.data()+12);
                const auto an=wire::u16(feature.data()+14),ad=wire::u16(feature.data()+16);
                if(gn&&gd)gyro_unit_=double(gn)/gd*pi/180.;
                if(an&&ad)accel_unit_=double(an)/ad*gravity;
            } // absent metadata: basic controls only; no guessed sensors/touch
        } else {
            std::array<std::uint8_t,64> f{};f[0]=2;
            // SDL: reading 02 also switches Sony BT to enhanced reporting. No
            // output/rumble/interval writes, second reader or fixed tick required.
            auto n=io.get_feature(f);
            if(bluetooth_&&n>=35){f={};f[0]=5;n=io.get_feature(f);}
            if(n>=35&&f[0]==(bluetooth_ ? 5:2)) {
                std::array<double,6> bias{},scale{};bool valid=true;
                const double numerator=(wire::i16(f.data()+19)+wire::i16(f.data()+21))*16.;
                for(unsigned i=0;i<3;++i) {
                    bias[i]=wire::i16(f.data()+1+2*i);
                    const auto plus=wire::i16(f.data()+((bluetooth_||dongle_) ? 7+2*i:7+4*i));
                    const auto minus=wire::i16(f.data()+((bluetooth_||dongle_) ? 13+2*i:9+4*i));
                    const auto denominator=std::abs(plus-bias[i])+std::abs(minus-bias[i]);
                    if(!denominator){valid=false;break;}scale[i]=numerator/denominator;
                    const int ap=wire::i16(f.data()+23+4*i),am=wire::i16(f.data()+25+4*i),range=ap-am;
                    if(!range){valid=false;break;}bias[i+3]=ap-range/2;scale[i+3]=16384./range;
                }
                for(unsigned i=0;i<6;++i)if(!std::isfinite(scale[i])||std::abs(bias[i])>1024||std::abs(1-scale[i])>.5)valid=false;
                if(valid){bias_=bias;scale_=scale;} // SDL nominal fallback otherwise.
            }
        }
        if(strike_){gyro_unit_*=2;accel_unit_*=-2;} // SDL's explicit protocol quirk, not player sensitivity.
        if(bluetooth_||dongle_){last_report_.store(io.monotonic_time_ns());if(!io.schedule_work_at(last_report_.load()+500'000'000ULL))return false;}
        hid_description_=ps4_description(sensors_,touch_);
        return true;
    }
    bool is_auxiliary_report(RawReport r) const noexcept override {
        return dongle_&&r.bytes.size()>=64&&r.bytes[0]==1&&(r.bytes[31]&4);
    }
    bool handle_auxiliary_report(RawReport,ProtocolIO& io) override {
        return io.notify_device_disconnected();
    }
    bool consume(RawReport r,UnifiedPhysicalInputFrame& out) override {
        const auto b=r.bytes;if(b.empty()||(have_tick_&&r.arrival_timestamp_ns<last_arrival_))return false;
        std::size_t offset=1;bool enhanced=false;
        if(b[0]==1) {
            if(dongle_&&b.size()<64)return false; // receiver never publishes simple-mode state
            // SDL IsPacketValid requires a minimum payload, not an upper
            // transfer length. Windows HID can return descriptor-sized buffers
            // (547 bytes in the user's BT test). Preserve the original report;
            // decode only the bounded state structure below.
            if(b.size()!=10&&b.size()<64)return false;
            enhanced=b.size()!=10;
            if(enhanced&&(b[31]&4))return false; // SDL connection bit; do not publish stale state.
        } else if(bluetooth_&&b[0]>=0x11&&b[0]<=0x19) {
            if(b.size()<78||!(b[1]&0x80))return false;
            const std::array<std::uint8_t,1> hidp{0xa1};
            // SDL IsPacketValid tolerates firmware which does not provide CRC;
            // after a stream demonstrates valid CRCs, transient corrupt packets
            // are rejected using the same wrapping confidence counter.
            const auto supplied=wire::u32(b.data()+74);
            if(supplied==wire::crc32(b.first(74),wire::crc32(hidp)))++valid_crc_packets_;
            else {if(valid_crc_packets_)--valid_crc_packets_;if(valid_crc_packets_>=3)return false;}
            offset=3;enhanced=true;
        } else return false;
        wire::PS4StatePacket_t p{};std::memcpy(&p,b.data()+offset,std::min(b.size()-offset,sizeof(p)));
        UnifiedPhysicalInputFrame f;f.capabilities=capabilities();
        if(!enhanced){f.capabilities.gyro=f.capabilities.accel=f.capabilities.battery=false;f.capabilities.touch_contacts=0;have_tick_=false;}
        f.buttons.resize(12);f.axes.resize(6);f.hats.resize(1);f.touch.resize(f.capabilities.touch_contacts);
        const auto h=p.rgucButtonsHatAndCounter[0],a=p.rgucButtonsHatAndCounter[1],x=p.rgucButtonsHatAndCounter[2];
        constexpr std::array<unsigned,4> face{0x20,0x40,0x10,0x80};
        for(unsigned i=0;i<4;++i)f.buttons[i]=(h&face[i])!=0;
        constexpr std::array<unsigned,6> bits{1,2,0x10,0x20,0x40,0x80};
        for(unsigned i=0;i<6;++i)f.buttons[4+i]=(a&bits[i])!=0;
        f.buttons[10]=(x&1)!=0;f.buttons[11]=(x&2)!=0;
        constexpr std::array<std::uint8_t,9> hats{1,3,2,6,4,12,8,9,0};f.hats[0]=hats[std::min<unsigned>(h&15,8)];
        const std::array<unsigned,4> sticks{p.ucLeftJoystickX,p.ucLeftJoystickY,p.ucRightJoystickX,p.ucRightJoystickY};
        for(unsigned i=0;i<4;++i)f.axes[i]=static_cast<std::int16_t>(int(sticks[i])*257-32768);
        const std::array<unsigned,2> triggers{p.ucTriggerLeft,p.ucTriggerRight};
        for(unsigned i=0;i<2;++i)f.axes[4+i]=static_cast<std::int16_t>(int(triggers[i]==0&&(a&(4u<<i)) ? 255:triggers[i])*257-32768);
        std::array<std::int16_t,6> raw_sensor{};
        if(enhanced&&sensors_) {
            const auto tick=wire::u16(p.rgucTimestamp);const auto delta=static_cast<std::uint16_t>(tick-tick_);
            const bool had_tick=have_tick_;const auto previous_tick=tick_;const auto previous_time=sample_ns_;
            const auto previous_arrival=last_arrival_;
            // Half a 16-bit tick cycle: a long host silence makes unwrapping
            // ambiguous. Start a new segment, never infer extra revolutions.
            const bool clock_reset=!had_tick||delta>32767||r.arrival_timestamp_ns-previous_arrival>=32768ULL*16000/3;
            const auto measurement=measurement_clock_.advance(delta,clock_reset,16000,3);
            if(!measurement)return false;
            // Observation only: retain the raw-counter evidence separately
            // from host anchoring and from every production timing decision.
            if(!diagnostic_samples_)first_sensor_arrival_=r.arrival_timestamp_ns;
            if(had_tick&&clock_reset)++measurement_resets_;
            if(had_tick&&!clock_reset&&delta){
                ++positive_deltas_;delta_tick_sum_+=delta;
                delta_gcd_=std::gcd(delta_gcd_,std::uint64_t(delta));
                delta_min_=delta_min_?std::min(delta_min_,std::uint64_t(delta)):delta;
                delta_max_=std::max(delta_max_,std::uint64_t(delta));
            }
            // SDL DS4 ticks: 16/3 microseconds; preserve fractional tick conversion
            // across reports, anchoring the device segment into the host clock.
            if(!have_tick_||delta>32767){ticks_=0;anchor_=r.arrival_timestamp_ns;++segments_;}
            else ticks_+=delta;
            if(ticks_>UINT64_MAX/16000 || ticks_*16000/3>r.arrival_timestamp_ns-anchor_){ticks_=0;anchor_=r.arrival_timestamp_ns;++ahead_reanchors_;}
            sample_ns_=anchor_+ticks_*16000/3;
            have_tick_=true;tick_=tick;last_arrival_=r.arrival_timestamp_ns;
            const std::array<std::int16_t,6> raw{wire::i16(p.rgucGyroX),wire::i16(p.rgucGyroY),wire::i16(p.rgucGyroZ),wire::i16(p.rgucAccelX),wire::i16(p.rgucAccelY),wire::i16(p.rgucAccelZ)};
            raw_sensor=raw;
            ++diagnostic_samples_;
            if(had_tick&&sample_ns_==previous_time){++repeated_time_;if(delta)++advanced_tick_repeated_time_;}
            if(had_tick&&delta==0) {
                ++same_tick_;++same_run_;max_same_run_=std::max(max_same_run_,same_run_);
                const bool gyro_changed=!std::equal(raw.begin(),raw.begin()+3,diagnostic_raw_.begin());
                const bool accel_changed=!std::equal(raw.begin()+3,raw.end(),diagnostic_raw_.begin()+3);
                if(raw==diagnostic_raw_)++same_imu_;
                if(gyro_changed)++changed_gyro_;if(accel_changed)++changed_accel_;
                for(unsigned i=0;i<3;++i){const auto change=std::uint64_t(std::abs(int(raw[i])-int(diagnostic_raw_[i])));
                    repeated_gyro_abs_delta_[i]+=change;repeated_gyro_max_delta_[i]=std::max(repeated_gyro_max_delta_[i],change);}
                if((gyro_changed||accel_changed)&&example_count_<examples_.size())
                    examples_[example_count_++]={r.sequence,r.arrival_timestamp_ns-previous_arrival,sample_ns_-previous_time,previous_tick,tick,diagnostic_raw_,raw};
            } else same_run_=0;
            diagnostic_raw_=raw;
            for(unsigned i=0;i<3;++i){f.gyro[i]=float((raw[i]-bias_[i])*scale_[i]*gyro_unit_);f.accel[i]=float((raw[i+3]-bias_[i+3])*scale_[i+3]*accel_unit_);}
            f.sensor_timestamp_ns=sample_ns_;SensorSample s;s.timestamp_ns=sample_ns_;s.source_arrival_timestamp_ns=r.arrival_timestamp_ns;s.source_report_sequence=r.sequence;s.gyro=f.gyro;s.accel=f.accel;s.timing=SensorTiming::DeviceClockAnchored;s.raw_device_tick=tick;s.raw_device_tick_bits=16;f.sensor_samples={s};
            f.sensor_samples.back().measurement_time=*measurement;
        }
        for(unsigned i=0;i<f.touch.size();++i) {
            const auto counter=i ? p.ucTouchpadCounter2:p.ucTouchpadCounter1;
            const auto* data=i ? p.rgucTouchpadData2:p.rgucTouchpadData1;
            const unsigned tx=data[0]|((data[1]&15u)<<8),ty=(data[1]>>4)|(unsigned(data[2])<<4);
            f.touch[i]={(counter&0x80)==0,float(tx)/ds4_touch_width,float(ty)/ds4_touch_height,(counter&0x80) ? 0.f:1.f};
            f.touch[i].has_contact_id=true;f.touch[i].contact_id=counter&0x7f;
        }
        if(enhanced&&sony_) {
            const unsigned level=p.ucBatteryLevel&15;const bool cable=(p.ucBatteryLevel&16)!=0;
            const bool valid=!(cable&&level>11);
            f.battery={valid,!valid ? BatteryPowerState::Unknown:cable ? (level==11 ? BatteryPowerState::Charged:BatteryPowerState::Charging):BatteryPowerState::Discharging,std::min(level*10+5,100u)/100.f};
        }
        f.hid_description=hid_description_;
        f.hid_report_fields.reserve(hid_description_->fields.size());
        const auto emit=[&](std::int64_t logical,std::optional<double> engineering={},
                            HidReportFieldValue::EngineeringUnit unit=HidReportFieldValue::EngineeringUnit::None) {
            const auto index=static_cast<std::uint32_t>(f.hid_report_fields.size());
            const auto& field=hid_description_->fields[index];
            HidReportFieldValue value{};value.field_index=index;
            value.usage_page=field.usage_page;value.usage=field.usage;
            value.usage_min=field.usage_min;value.usage_max=field.usage_max;
            value.report_id=field.report_id;value.bit_size=field.bit_size;
            value.logical_min=field.logical_min;value.logical_max=field.logical_max;
            value.logical_value=logical;value.variable=true;value.has_null=field.has_null;
            value.valid=logical>=field.logical_min && logical<=field.logical_max;
            value.engineering_value=engineering;value.engineering_unit=unit;
            f.hid_report_fields.push_back(value);
        };
        for(bool button:f.buttons)emit(button?1:0);
        for(unsigned i=0;i<4;++i)emit(sticks[i]);
        for(unsigned i=0;i<2;++i){
            const auto projected=static_cast<unsigned>((int(f.axes[4+i])+32768)/257);
            emit(projected);
            if(projected!=triggers[i])f.hid_report_fields.back().protocol_value_before_projection=triggers[i];
        }
        emit(std::min<unsigned>(h&15U,8U));
        if(sensors_)for(unsigned i=0;i<6;++i) {
            const auto encoded=enhanced?hid_sensor_scaled_units(i<3?f.gyro[i]:f.accel[i-3],10'000'000.0):
                std::optional<std::int64_t>{std::numeric_limits<std::int32_t>::min()};
            if(!encoded)return false;
            emit(*encoded);
        }
        if(touch_)for(unsigned finger=0;finger<2;++finger) {
            if(enhanced){
                const auto* data=finger?p.rgucTouchpadData2:p.rgucTouchpadData1;
                const unsigned tx=data[0]|((data[1]&15u)<<8),ty=(data[1]>>4)|(unsigned(data[2])<<4);
                emit(f.touch[finger].active?1:0);emit(f.touch[finger].contact_id);
                emit(tx);emit(ty);
            }else{emit(0);emit(0);emit(4095);emit(4095);}
        }
        if(sensors_)for(unsigned i=0;i<6;++i)emit(enhanced?raw_sensor[i]:32768);
        if(enhanced&&sensors_) {
            f.hid_sensor_sample_times.reserve(2);
            for(const auto collection:{std::uint16_t{1},std::uint16_t{2}})
                f.hid_sensor_sample_times.push_back({collection,0,f.sensor_timestamp_ns,
                    r.arrival_timestamp_ns,SensorTiming::DeviceClockAnchored,
                    f.sensor_samples.front().measurement_time});
        }
        enhanced_seen_.store(enhanced);last_report_.store(r.arrival_timestamp_ns);
        f.valid=true;f.sequence=r.sequence;f.timestamp_ns=r.arrival_timestamp_ns;out=std::move(f);return true;
    }
    bool control(std::uint32_t command,std::span<const std::uint8_t> strength,ProtocolIO& io) override {
        // SDL 3.4.16 SDL_hidapi_ps4.c: official USB/BT rumble effect only.
        // The selected transport owns the handle; third-party pads and the
        // Sony receiver have no verified physical output contract here.
        if(command!=2 || strength.size()!=2 || !sony_ || dongle_)return false;
        if(bluetooth_) {
            std::array<std::uint8_t,78> packet{};
            packet[0]=0x11;packet[1]=0xc0;packet[3]=1; // no nonzero interval requested
            packet[6]=strength[1]; // high-frequency/right motor
            packet[7]=strength[0]; // low-frequency/left motor
            const std::array<std::uint8_t,1> header{0xa2};
            const auto crc=wire::crc32(std::span{packet}.first(74),wire::crc32(header));
            for(unsigned i=0;i<4;++i)packet[74+i]=std::uint8_t(crc>>(8*i));
            if(io.write(packet)==int(packet.size()))return true;
        } else {
            std::array<std::uint8_t,32> packet{};
            packet[0]=0x05;packet[1]=1;
            packet[4]=strength[1];packet[5]=strength[0];
            if(io.write(packet)==int(packet.size()))return true;
        }
        fault_=bluetooth_ ? "PS4 Bluetooth physical rumble write failed" : "PS4 USB physical rumble write failed";
        return false;
    }
    void on_scheduled_work(ProtocolIO& io) override {
        const auto now=io.monotonic_time_ns(),last=last_report_.load();
        if(dongle_) {
            if(now>=last&&now-last>=500'000'000ULL) {
                if(!io.notify_device_disconnected()){fault_="PS4 dongle terminal notification unavailable";io.report_protocol_work_failure();}
            } else if(!io.schedule_work_at(last+500'000'000ULL)){fault_="PS4 dongle presence deadline unavailable";io.report_protocol_work_failure();}
            return; // no Bluetooth tickle or mapped output to a USB receiver
        }
        if(now>=last+500'000'000ULL&&enhanced_seen_.load()){
            // SDL HIDAPI_DriverPS4_TickleBluetooth: deliberately invalid CRC,
            // no effect enable bits. Never tickle a simple-mode controller.
            std::array<std::uint8_t,78> b{};b[0]=0x11;b[1]=0xc0;
            if(io.write(b)!=int(b.size())){fault_="PS4 Bluetooth idle recovery denied/failed";io.report_protocol_work_failure();return;}
            last_report_.store(now);
        }
        if(!io.schedule_work_at(std::max(now,last_report_.load())+500'000'000ULL)){fault_="PS4 maintenance timer unavailable";io.report_protocol_work_failure();}
    }
    void shutdown(ProtocolIO&) noexcept override {have_tick_=false;}
    std::string diagnostic_summary() const override {
        std::ostringstream out;
        if(fault_)out<<"fault="<<fault_<<' ';
        out<<"kind=PS4_SENSOR_TIME samples="<<diagnostic_samples_<<" raw_tick_repeated="<<same_tick_
           <<" repeated_tick_same_imu="<<same_imu_<<" repeated_tick_changed_gyro="<<changed_gyro_
           <<" repeated_tick_changed_accel="<<changed_accel_<<" max_repeated_tick_run="<<max_same_run_
           <<" converted_timestamp_repeated="<<repeated_time_<<" advancing_tick_repeated_timestamp="<<advanced_tick_repeated_time_
           <<" clock_segments="<<segments_<<" ahead_reanchors="<<ahead_reanchors_<<" changed_examples="<<example_count_
           <<" measurement_timestamp_ns="<<measurement_clock_.value().timestamp_ns<<" measurement_segment="<<measurement_clock_.value().segment;
        out<<" source_span_ns="<<(diagnostic_samples_?last_arrival_-first_sensor_arrival_:0)
           <<" positive_tick_deltas="<<positive_deltas_<<" accepted_tick_delta_sum="<<delta_tick_sum_
           <<" tick_delta_gcd="<<delta_gcd_<<" tick_delta_min="<<delta_min_<<" tick_delta_max="<<delta_max_
           <<" measurement_resets="<<measurement_resets_<<" repeated_gyro_abs_raw_delta=";
        for(unsigned i=0;i<3;++i)out<<(i?",":"")<<repeated_gyro_abs_delta_[i];
        out<<" repeated_gyro_max_raw_delta=";for(unsigned i=0;i<3;++i)out<<(i?",":"")<<repeated_gyro_max_delta_[i];
        for(unsigned i=0;i<example_count_;++i){const auto& e=examples_[i];out<<" example"<<i<<"="<<e.sequence<<','<<e.previous<<','<<e.tick<<','<<e.arrival_delta<<','<<e.time_delta;
            for(auto v:e.before)out<<','<<v;for(auto v:e.after)out<<','<<v;}
        return out.str();
    }
};
}
bool Ps4Driver::permits_feedback_write(Bus bus,std::span<const std::uint8_t> b) const noexcept {
    if(bus==Bus::Usb && b.size()==32 && b[0]==0x05 && b[1]==1 &&
           b[2]==0 && b[3]==0 &&
           std::all_of(b.begin()+6,b.end(),[](auto value){return value==0;}))
            return true;
    if(bus==Bus::Bluetooth && b.size()==78 && b[0]==0x11 &&
           b[1]==0xc0 && b[2]==0 && b[3]==1 && b[4]==0 && b[5]==0 &&
           std::all_of(b.begin()+8,b.begin()+74,[](auto value){return value==0;})) {
            const std::array<std::uint8_t,1> header{0xa2};
            if(wire::u32(b.data()+74)==
               wire::crc32(b.first(74),wire::crc32(header)))
                return true;
        }
    return false;
}
bool Ps4Driver::matches(const ProtocolCandidate& c) const noexcept {
    const auto& i=c.device.identity;
    if(c.source_kind!=InputSourceKind::RawReport||c.device_class==SourceDeviceClass::Virtual||i.usage_page!=1||(i.usage!=4&&i.usage!=5)||(i.bus!=Bus::Usb&&i.bus!=Bus::Bluetooth))return false;
    // Sony receiver has explicit child-presence handling below; Nacon's distinct
    // timestamp-based presence/alternate behavior is not inferred from its VID.
    if(i.vendor_id==0x054c&&i.product_id==0x0ba0&&i.bus!=Bus::Usb)return false;
    if(i.vendor_id==0x3285&&i.product_id==0x0d16)return false;
    return sdl_device_type(i.vendor_id,i.product_id)=="PS4Controller";
}
std::unique_ptr<ProtocolDevice> Ps4Driver::create(const ProtocolCandidate& c) const {return matches(c) ? std::make_unique<Device>(c.device.identity):nullptr;}
bool Ps4Driver::permits_input_lifecycle_write(std::span<const std::uint8_t> b) const noexcept {
    return b.size()==78&&b[0]==0x11&&b[1]==0xc0&&std::all_of(b.begin()+2,b.end(),[](auto v){return v==0;});
}
bool Ps4Driver::probe(const ProtocolCandidate& c,ProtocolIO& io) const {
    if(c.device.identity.vendor_id==0x054c)return true;
    std::array<std::uint8_t,64> feature{};feature[0]=3;const auto n=io.get_feature(feature);
    // Known-table basic controllers need no mandatory positive feature proof.
    // Explicit instrument metadata declines this common layout, allowing the
    // existing canonical Generic HID fallback on the same runtime/reader.
    return !capability_packet(feature,n)||feature[5]==0;
}
}
