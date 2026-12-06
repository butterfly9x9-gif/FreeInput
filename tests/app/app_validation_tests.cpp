#include "input/device_runtime.h"
#include "fixtures.h"
#include "dse_capture_fixture.h"
#include "app/ordered_input.h"
#include "app/validation.h"
#include "input/hid_report_decoder.h"
#include "app/input_descriptor_telemetry.h"
#include "input/protocols/translated_gamepad.h"
#include <sstream>
#include <iostream>
#include <limits>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
using namespace mapper;
using namespace mapper::app::test;
namespace {
void bounded_trace_fixture() {
    const auto path=std::filesystem::temp_directory_path()/
        ("mapper-m1-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".csv");
    auto description=std::make_shared<input::HidInputDescription>();
    input::HidInputField button{};button.kind=input::HidFieldKind::Button;
    button.usage_page=9;button.usage=1;button.logical_min=0;button.logical_max=1;button.variable=true;
    input::HidInputField gyro{};gyro.usage_page=0x20;gyro.usage=0x457;
    gyro.logical_min=-2147483647;gyro.logical_max=2147483647;
    gyro.unit=0xF012;gyro.unit_exponent=-6;gyro.variable=true;
    description->fields={button,gyro};
    input::UnifiedPhysicalInputFrame frame;frame.hid_description=description;frame.valid=true;
    frame.identity.vendor_id=0x054c;frame.identity.product_id=0x0df2;
    input::HidReportFieldValue b{};b.field_index=0;b.usage_page=9;b.usage=1;b.variable=true;
    input::HidReportFieldValue g{};g.field_index=1;g.usage_page=0x20;g.usage=0x457;
    g.logical_value=1'000'000;g.variable=true;
    frame.hid_report_fields={b,g};
    {
        app::InputTrace trace(path,"gyro-left",app::InputTrace::Kind::All);
        frame.sequence=1;frame.timestamp_ns=1'000'000;trace.record(frame);
        frame.sequence=2;frame.timestamp_ns=2'000'000;frame.hid_report_fields[0].logical_value=1;trace.record(frame);
        frame.sequence=3;frame.timestamp_ns=3'000'000;frame.hid_report_fields[0].logical_value=0;trace.record(frame);
        const auto stats=trace.close();
        check(stats.recorded==6 && stats.dropped==0 && !stats.write_failed && stats.max_queued<=32768,
              "bounded asynchronous trace drains without loss");
        bool rejected{};try{app::InputTrace existing(path,"again",app::InputTrace::Kind::All);}
        catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"trace refuses overwrite");
    }
    std::ifstream in(path,std::ios::binary);const std::string text((std::istreambuf_iterator<char>(in)),{});
    check(text.find("measurement_segment")!=std::string::npos &&
          text.find("gyro-left,2,")!=std::string::npos &&
          text.find(",1000000,-2147483647,2147483647,1,61458,1,-6,1,1,")!=std::string::npos &&
          text.find(",D,1356,3570\n")!=std::string::npos &&
          text.find(",U,1356,3570\n")!=std::string::npos,
          "trace preserves stage, time, physical device IDs, HID identity, SI and digital edges");
    in.close();std::filesystem::remove(path);
    // The M1 disconnect prompt must see Down before the user unplugs. Only
    // the trace writer thread flushes; the 1 kHz input callback never waits
    // for a file operation.
    const auto live=path.string()+"-live";
    {
        app::InputTrace trace(live,"disconnect",app::InputTrace::Kind::Buttons);
        frame.hid_report_fields[0].logical_value=1;
        trace.record(frame);
        bool visible=false;
        for(unsigned attempt=0;attempt<100 && !visible;++attempt) {
            std::ifstream reader(live,std::ios::binary);
            const std::string data((std::istreambuf_iterator<char>(reader)),{});
            visible=data.find(",D,1356,3570\n")!=std::string::npos;
            if(!visible)std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        check(visible,"button Down visible before trace close and unplug prompt");
        check(trace.close().recorded==1,"button-only trace flush keeps edge count");
    }
    std::filesystem::remove(live);
}
void sensitivity_validation_and_statistics() {
    check(app::parse_gyro_sensitivity("0")==0 && app::parse_gyro_sensitivity("100")==100 &&
          app::parse_gyro_sensitivity("1.25e2")==125,"strict decimal sensitivity including zero and exponent");
    for(const auto text:{"","-1","-0","nan","inf","1e309","100junk"," 100","0x10","+100","1e-9999"}) {
        bool rejected{};try{(void)app::parse_gyro_sensitivity(text);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"invalid CLI sensitivity explicitly rejected");
    }
    // No arbitrary maximum: finite large values follow existing Core guard policy.
    check(app::parse_gyro_sensitivity("1e300")==1e300,"finite large sensitivity not silently replaced");
    Clock clock;input::GenericHidDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    unsigned factories{};
    for(const double bad:{-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
        app::ValidationApp app(registry,clock);app::ValidationRequest request{app::ValidationMode::Fake,true,false};
        request.gyro_horizontal_counts_per_radian=bad;
        check(app.start(request,[&]{++factories;return std::vector<app::InputEndpoint>{};})==output::Status::Invalid,"typed Profile rejects before external access");
        std::ostringstream log;app.print_applied_profile(log);check(log.str()=="gyro_profile=NOT_APPLIED\n","failed profile never logged applied");
    }
    check(!factories,"invalid configuration does not discover hardware");
    app::ValidationObservation observer;output::Delivery d;
    d.frame.events={{core::EventKind::MouseMotion,0,false,3,-2},{core::EventKind::MouseMotion,0,false,-3,2},
                    {core::EventKind::MouseMotion,0,false,0,0}};
    observer.submitted(d,1,2,output::Status::Error);
    check(observer.motion_statistics().nonzero_events==0 && observer.motion()==std::pair<double,double>{0,0},"failed delivery never counted as accepted motion");
    observer.submitted(d,3,4,output::Status::Ok);const auto s=observer.motion_statistics();
    check(s.net_x==0 && s.net_y==0 && s.absolute_x==6 && s.absolute_y==4 && s.nonzero_events==2 &&
          s.positive_x_events==1 && s.negative_x_events==1 && s.positive_y_events==1 && s.negative_y_events==1,
          "signed net, absolute and direction counts derived only from successful events");
}
void gates_and_generic() {
    Clock clock;input::GenericHidDriver generic;input::ProtocolRegistry registry;registry.add(generic);
    app::ValidationApp validation(registry,clock);unsigned discovers{},backends{};
    auto t=std::make_shared<Transport>();auto d=description();
    auto discover=[&] {++discovers;return std::vector<app::InputEndpoint>{endpoint(t,clock,&d)};};
    auto backend=[&]()->std::shared_ptr<output::SessionAdapter> {++backends;return std::make_shared<Sink>();};
    check(validation.start({},discover,backend)==output::Status::Unsupported,"default no hardware access");
    check(validation.start({app::ValidationMode::Desktop,true,false},discover,backend)==output::Status::Unsupported,"desktop separate gate");
    check(validation.start({app::ValidationMode::Desktop,false,true},discover,backend)==output::Status::Unsupported,"desktop authorization cannot substitute input authorization");
    check(!discovers && !backends,"authorization before BOTH external edges");
    check(validation.start({app::ValidationMode::Fake,true,false},discover,backend)==output::Status::Ok,"production bootstrap Fake");
    check(backends==0,"Fake never creates native backend");
    check(validation.start({app::ValidationMode::Fake,true,false},discover,backend)==output::Status::Invalid && discovers==1,"repeat start refuses before discovery");
    t->emit(report(true,12000,2),ms,1);t->emit(report(false,0,8),2*ms,2);
    check(validation.session().synchronize()==output::Status::Ok,"Generic -> Core -> measured Fake");
    t->end();check(validation.session().synchronize()==output::Status::Ok,"disconnect releases");
    check(validation.observation()->stopped(),"disconnect requests validation stop");
    check(validation.session().shutdown()==output::Status::Ok && validation.session().stats().final_release_delivered,"final release confirmed");
    check(validation.session().shutdown()==output::Status::Ok && !t->reading && !t->opened,"idempotent owned cleanup");
    std::ostringstream log;validation.observation()->print(log);
    check(log.str().find("raw_reports=2 unified_frames=2")!=std::string::npos,"summary counts");
    check(log.str().find("sequence_discontinuities=0 timestamp_anomalies=0")!=std::string::npos,"raw order intact");
}
void batches_and_real_protocol() {
    Clock clock;SensorDriver sensors;input::protocols::Ps5DseDriver ps5;input::ProtocolRegistry registry;registry.add(sensors);registry.add(ps5);
    {
        // Numerical replay uses an advancing virtual delivery clock. Wall-clock
        // pacing and expiry are verified separately in Output's clock tests.
        std::atomic<std::uint64_t> output_time{1'000'000'000};
        app::ValidationApp validation(registry,clock,[&]{return output_time.fetch_add(ms);});auto t=std::make_shared<Transport>();auto e=endpoint(t,clock,nullptr);e.candidate.device.identity.vendor_id=0xf00d;
        check(validation.start({app::ValidationMode::Fake,true,false},[&]{return std::vector{e};})==output::Status::Ok,"default Fake receives actual Core gyro motion");
        const std::array<std::uint8_t,3> r{7,0,2};
        const std::array<std::uint8_t,3> still{1,0,0};
        for(unsigned seq=1;seq<=1430;++seq){t->emit(still,seq*7*ms,seq);check(validation.session().synchronize()==output::Status::Ok,"stationary App calibration");}
        for(unsigned seq=1431;seq<=1530;++seq) {t->emit(r,seq*7*ms,seq);check(validation.session().synchronize()==output::Status::Ok,"Fake batch path");}
        check(validation.session().shutdown()==output::Status::Ok,"Fake lifecycle finish");
        check(validation.observation()->motion()==std::pair<double,double>{4,-2},"Fake output sees exact PC-profile motion, not merely nonzero");
        check(validation.session().stats().runtime_accepted==1530 && validation.session().stats().runtime_decode_failures==0,"Runtime counters after joined shutdown");
    }
    {
        // Numerical replay uses an advancing virtual delivery clock. Wall-clock
        // pacing and expiry are verified separately in Output's clock tests.
        std::atomic<std::uint64_t> output_time{1'000'000'000};
        app::ValidationApp validation(registry,clock,[&]{return output_time.fetch_add(ms);});auto t=std::make_shared<Transport>();
        auto e=endpoint(t,clock,nullptr);e.candidate.device.identity.vendor_id=0xf00d;
        auto sink=std::make_shared<Sink>();
        app::ValidationRequest request{app::ValidationMode::Desktop,true,true};
        request.desktop_delivery_policy={};request.safety_clock=[] {return std::chrono::steady_clock::time_point{};};
        check(validation.start(request,[&]{return std::vector{e};},[&]{return sink;})==output::Status::Ok,"authorized adapter substituted only at output edge");
        const std::array<std::uint8_t,3> r{7,1,2};
        const std::array<std::uint8_t,3> still{1,0,0};
        for(unsigned seq=1;seq<=1430;++seq){t->emit(still,seq*7*ms,seq);check(validation.session().synchronize()==output::Status::Ok,"stationary App calibration");}
        for(unsigned seq=1431;seq<=1530;++seq) {
            t->emit(r,seq*7*ms,seq);check(validation.session().synchronize()==output::Status::Ok,"seven samples traverse Runtime and Gyro");
        }
        check(validation.observation()->samples()==1430+700,"full batched sample count including stationary calibration");
        double x{},y{};for(const auto& delivery:sink->copy()) for(const auto& event:delivery.frame.events) if(event.kind==core::EventKind::MouseMotion) {x+=event.x;y+=event.y;}
        // 699 intervals * .001 s * (horizontal=3, vertical=2) * 2 counts/radian.
        check(x==4 && y==-2,"exact gyro integration with PC vertical inversion through bootstrap and Fake adapter");
        check(validation.session().shutdown()==output::Status::Ok,"motion final release");
    }
    {
        app::ValidationApp validation(registry,clock);auto t=std::make_shared<Transport>();
        auto e=endpoint(t,clock,nullptr);e.candidate.device.identity={0x054c,0x0df2,1,1,5,0,input::Bus::Usb};
        const auto trace_path=std::filesystem::temp_directory_path()/
            ("mapper-app-standard-hid-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".csv");
        validation.observation()->enable_trace(trace_path,"dse",app::InputTrace::Kind::All);
        check(validation.start({app::ValidationMode::Fake,true,false},[&]{return std::vector{e};})==output::Status::Ok,"actual portable DSE protocol bootstrap");
        check(t->feature_reads==1,"one calibration Feature Get reused driver");
        std::array<std::uint8_t,64> r{};r[0]=1;r[1]=r[2]=r[3]=r[4]=128;r[8]=8;r[33]=r[37]=128;
        for(unsigned seq=1;seq<=10;++seq) {r[28]=static_cast<std::uint8_t>(seq*3);t->emit(r,seq*ms,seq);}
        check(validation.session().synchronize()==output::Status::Ok,"actual DSE driver output fake");
        check(validation.observation()->samples()==10 && validation.session().stats().core_frames==10,"DSE publishes exactly one actual IMU sample per report");
        std::ostringstream summary;validation.observation()->print(summary);
        check(summary.str().find("gyro_snapshot_without_batch=0")!=std::string::npos,"DSE batch gap fixed without disabling observation");
        check(validation.session().shutdown()==output::Status::Ok,"DSE close");
        check(!validation.observation()->close_trace().write_failed,"DSE input trace completed");
        const auto hid_dir=std::filesystem::path(trace_path.string()+".standard-hid");
        check(std::filesystem::exists(hid_dir/"1.descriptor") &&
              std::filesystem::exists(hid_dir/"1-0.report") &&
              std::filesystem::exists(hid_dir/"1-9.report"),
              "formal App DSE session did not save standard HID callback bytes");
    }
    {
        app::ValidationApp validation(registry,clock);auto t=std::make_shared<Transport>();
        auto e=endpoint(t,clock,nullptr);e.candidate.device.identity={0x054c,0x0df2,1,1,5,0,input::Bus::Usb};
        auto sink=std::make_shared<Sink>();
        check(validation.start({app::ValidationMode::Desktop,true,true},[&]{return std::vector{e};},[&]{return sink;})==output::Status::Ok,"desktop lifecycle controlled open");
        std::array<std::uint8_t,64> r{};r[0]=1;r[1]=r[2]=r[3]=r[4]=128;r[8]=8;r[33]=r[37]=128;
        t->emit(r,ms,1);
        check(validation.session().synchronize()==output::Status::Ok,"DSE desktop controlled path now has valid batch");
        check(validation.session().shutdown()==output::Status::Ok && sink->copy().size()==2,"DSE first sample and final release do not fabricate motion");
    }
}
struct WriteDevice final : input::ProtocolDevice {
    bool initialize(input::ProtocolIO& io) override {const std::array<std::uint8_t,1> b{1};return io.write(b)==1 && io.send_feature(b)==1;}
    input::DeviceCapabilities capabilities() const override {return {};}
    bool consume(input::RawReport,input::UnifiedPhysicalInputFrame&) override {return false;}
    void shutdown(input::ProtocolIO& io) noexcept override {const std::array<std::uint8_t,1> b{1};io.write(b);io.send_feature(b);}
};
struct WriteDriver final : input::ProtocolDriver {
    std::string_view id() const noexcept override {return "write-required-test";}
    int priority() const noexcept override {return 1;}
    bool matches(const input::ProtocolCandidate&) const noexcept override {return true;}
    std::unique_ptr<input::ProtocolDevice> create(const input::ProtocolCandidate&) const override {return std::make_unique<WriteDevice>();}
};
void writes_fail_closed() {
    Clock clock;WriteDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    auto t=std::make_shared<Transport>();auto e=endpoint(t,clock,nullptr);
    app::ValidationApp validation(registry,clock);
    // Fake underlying transport would report success: validator MUST deny it.
    app::ValidationRequest request{app::ValidationMode::Fake,true,false};
    request.input_initialization_authorized=true; // authorization is not an arbitrary write grant
    check(validation.start(request,[&]{return std::vector{e};})==output::Status::Error,"undeclared write cannot bypass protocol allowlist");
    check(!t->opened && !t->reading,"failed init releases sole reader");
    check(t->feature_writes==0 && t->output_writes==0,"neither init nor failed-init shutdown reaches underlying writes");
}
void quaternion_diagnostic_backend_isolation() {
    Clock clock;WriteDriver driver;input::ProtocolRegistry registry;registry.add(driver);
    app::ValidationApp validation(registry,clock);
    app::ValidationRequest request{};request.mode=app::ValidationMode::Fake;
    request.input_authorized=true;request.policy=app::SessionPolicy::BasicServe;
    core::quaternion_motion::Config c{};c.id=1;c.sensor_frame_verified=false;
    c.gyro_field={0x20,0x457,1,0,{{0x20,0x76,0}}};
    c.accel_field={0x20,0x453,1,0,{{0x20,0x76,0}}};
    c.laser_pointer=core::quaternion_motion::Config::LaserConfig{
        core::quaternion_motion::Config::LaserConfig::Target::Joystick,.8,0,1,1};
    c.joystick_mapping=core::gyro_motion::JoystickMapping{.02,2,0,1};
    request.quaternion_diagnostic=c;
    unsigned discoveries{},backend_opens{};
    const auto discover=[&](){++discoveries;return std::vector<app::InputEndpoint>{};};
    const auto desktop=[&]()->std::shared_ptr<output::SessionAdapter>{++backend_opens;return {};};
    check(validation.start(request,discover,desktop)==output::Status::Invalid,
        "diagnostic rejects missing input before any backend is opened");
    check(discoveries==1&&backend_opens==0,"Fake diagnostic never invokes a real backend factory");
    input::GenericHidDriver generic;input::ProtocolRegistry generic_registry;generic_registry.add(generic);
    app::ValidationApp live(generic_registry,clock);
    auto transport=std::make_shared<Transport>();auto description=app::test::description();
    check(live.start(request,[&]{return std::vector{endpoint(transport,clock,&description)};},desktop)==output::Status::Ok,
          "diagnostic starts the actual Fake-only App session with a selected input");
    check(backend_opens==0&&transport->reading,"diagnostic has one input reader and no real output backend");
    transport->emit(report(false,0,1),ms,1);
    check(live.session().synchronize()==output::Status::Ok,"diagnostic input reaches serial Core executor");
    check(live.session().shutdown()==output::Status::Ok&&backend_opens==0&&transport->output_writes==0,
          "diagnostic shutdown never sends a real output or a physical control write");
}
void quaternion_trace_fixture() {
    const auto path=std::filesystem::temp_directory_path()/
        ("mapper-quaternion-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".csv");
    {
        app::QuaternionDiagnosticTrace trace(path);
        core::quaternion_motion::Result result{};result.diagnostic_values=true;
        result.source_instance=26;result.source_id[0]=0x054c;result.source_id[1]=0x0df2;
        result.timestamp_ns=11'000'000'000ULL;result.host_arrival_ns=12'000'000'000ULL;
        result.diagnostic_raw_gyro={.1,.2,.3};result.diagnostic_calibrated_gyro={.09,.18,.27};
        result.diagnostic_raw_accel={0,9.80665,0};result.laser.valid=true;
        result.laser.forward={.2,0,.98};result.laser.x=.2;result.laser.reference_id=1;
        trace.record(result);
        result.diagnostic_values=false;trace.record(result);
        const auto stats=trace.close();
        check(stats.recorded==1&&stats.dropped==0&&!stats.write_failed,"quaternion trace records accepted diagnostic sample only");
    }
    std::ifstream in(path,std::ios::binary);const std::string text((std::istreambuf_iterator<char>(in)),{});
    check(text.find("measurement_timestamp_ns")!=std::string::npos &&
          text.find("11000000000,12000000000")!=std::string::npos &&
          text.find("0.1,0.2,0.3,0.09,0.18,0.27")!=std::string::npos,
          "trace preserves raw, calibrated and pose time correspondence");
    in.close();
    std::filesystem::remove(path);
    const auto pressure=std::filesystem::temp_directory_path()/
        ("mapper-quaternion-pressure-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".csv");
    {
        app::QuaternionDiagnosticTrace trace(pressure);
        core::quaternion_motion::Result r{};r.diagnostic_values=true;r.laser.valid=true;
        for(unsigned i=0;i<50000;++i){r.timestamp_ns=i;trace.record(r);}
        const auto stats=trace.close();
        check(stats.recorded+stats.dropped==50000&&stats.max_queued<=32768&&!stats.write_failed,
              "bounded quaternion queue accounts for every accepted or dropped sample");
    }
    std::filesystem::remove(pressure);
    const auto anomaly=std::filesystem::temp_directory_path()/
        ("mapper-quaternion-anomaly-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".csv");
    {
        app::QuaternionDiagnosticTrace trace(anomaly,true);
        core::quaternion_motion::Result r{};r.diagnostic_values=true;r.laser.valid=true;
        for(unsigned i=0;i<1000;++i){r.diagnostic_sequence=i;trace.record(r);}
        r.diagnostic_sequence=1000;r.laser.chart_changed=true;trace.record(r);
        r.laser.chart_changed=false;
        for(unsigned i=1001;i<1400;++i){r.diagnostic_sequence=i;trace.record(r);}
        const auto stats=trace.close();
        check(stats.recorded==512&&stats.dropped==0&&!stats.write_failed,
              "production Quaternion anomaly trace captures bounded 256-before/256-after context");
    }
    std::ifstream captured(anomaly,std::ios::binary);
    const std::string anomaly_text((std::istreambuf_iterator<char>(captured)),{});
    check(anomaly_text.find(",745,")!=std::string::npos &&
          anomaly_text.find(",1255,")!=std::string::npos &&
          anomaly_text.find(",1400,")==std::string::npos,
          "anomaly log keeps one bounded, sequence-correlated incident window");
    check(anomaly_text.find("mouse_dx_rad,attitude_step_rad,mouse_chart_unstable,transport_right_x")!=std::string::npos,
          "anomaly log identifies the first projection boundary that changed Mouse output");
    captured.close();std::filesystem::remove(anomaly);
}
}
void replay_profile(const char* path) {
 const auto saved=config::ProfileDocument::load(path).plan().configuration();
 for(unsigned scenario=0;scenario<9;++scenario){
  auto profile=saved;
  if(scenario<2 || scenario>=4)profile.bindings.clear(); // isolate gyro from ordinary mouse routes
  else {profile.quaternion_motions.clear();profile.raw_imu.clear();std::erase_if(profile.bindings,[](const auto& b){return !b.flick;});}
  if(scenario==4)for(auto& q:profile.quaternion_motions){if(q.aim_shaping){q.aim_shaping->deadzone={10,10};q.aim_shaping->end={11,11};}q.shaping.deadzone_rad_s=10;q.shaping.reduction_end_rad_s=11;}
  if(scenario==5 || scenario==8)for(auto& q:profile.quaternion_motions){q.filter.mode=core::gyro_filter::Mode::Raw;q.filter.peak_stop=false;}
  if(scenario==6)for(auto& q:profile.quaternion_motions)if(q.aim_shaping)for(auto& gain:q.aim_shaping->sensitivity)gain*=2;
  app::OrderedInputProcessor core(profile);
  Clock clock;input::protocols::Ps5DseDriver driver;input::ProtocolRegistry registry;registry.add(driver);
  auto transport=std::make_shared<Transport>();transport->has_calibration=true;transport->calibration=dse::bytes(dse::calibration_hex);
  input::StandardInputSession runtime(*transport,clock,registry);
  double dx=0,dy=0,absolute=0;std::uint64_t fingerprint=0;unsigned callbacks=0;
  auto consume=[&](const core::UnifiedOutputFrame& f){for(const auto& e:f.events)if(e.kind==core::EventKind::MouseMotion){dx+=e.x;dy+=e.y;absolute+=std::abs(e.x)+std::abs(e.y);fingerprint=fingerprint*131+std::llround(e.x*100+e.y);}};
  check(runtime.open(dse::endpoint(transport,clock).candidate,[&](const auto& frame){
   auto out=core.process_ordered(frame);for(const auto& prefix:out.ordered_prefix)consume(prefix);consume(out);++callbacks;
  }),"replay opens fixture");
  for(unsigned n=1;n<=400;++n){auto bytes=dse::bytes(dse::capture[0].hex);
   bytes[1]=bytes[2]=bytes[3]=bytes[4]=128;bytes[5]=bytes[6]=0;bytes[8]=8;bytes[9]=scenario==1?1:0;bytes[10]=0;bytes[33]=bytes[37]=0x80;
   for(unsigned at=16;at<=26;at+=2)dse::put16(bytes,at,0);
   dse::put16(bytes,24,8192);if(scenario<2 || scenario>=4)dse::put16(bytes,18,scenario>=7 ? (n<250 ? (n%16<8?1000:-700):0) : 1000);
   if((scenario==2 || scenario==3) && n>20 && n<200){bytes[3]=scenario==2?255:128;bytes[4]=scenario==2?128:255;}
   dse::put_tick(bytes,n*3000);transport->emit(bytes,1'000'000'000ULL+n*1'000'000,n);
  }
  std::cout<<"profile replay scenario="<<scenario<<" reports="<<callbacks<<" dx="<<dx<<" dy="<<dy<<" absolute="<<absolute<<" signature="<<fingerprint<<'\n';
 }
}
void standard_hid_preview() {
 for(unsigned count:{1u,3u})for(bool device_time:{false,true}) {
  // Handwritten HID: degrees/s and cm/s^2, not FreeHid's fixed SI encoding.
  std::vector<std::uint8_t> descriptor;
  for(unsigned kind=0;kind<2;++kind) {
   const std::uint8_t head[]{0x05,0x20,0x09,static_cast<std::uint8_t>(kind?0x73:0x76),0xa1,1,
       0x16,0,0x80,0x26,0xff,0x7f,0x75,16,0x95,static_cast<std::uint8_t>(count),
       0x55,0,0x67,static_cast<std::uint8_t>(kind?0x11:0x14),static_cast<std::uint8_t>(kind?0xe0:0xf0),0,0};
   descriptor.insert(descriptor.end(),std::begin(head),std::end(head));
   for(unsigned axis=0;axis<3;++axis)descriptor.insert(descriptor.end(),{0x0a,static_cast<std::uint8_t>((kind?0x53:0x57)+axis),4,0x81,2});
   if(device_time && !kind)descriptor.insert(descriptor.end(),{0x15,0,0x26,0xff,0x7f,0x55,0x0d,0x67,1,0x10,0,0,0x0a,0x29,5,0x81,2});
   descriptor.push_back(0xc0);
  }
  input::HidReportDecoder decoder;check(decoder.configure(descriptor),"preview standard descriptor");
  app::ValidationObservation observation;observation.require_sensor_batch(true);
  for(unsigned n=1;n<=12;++n){
   std::vector<std::uint8_t> bytes;
   auto put=[&](unsigned v){bytes.push_back(v&255);bytes.push_back((v>>8)&255);};
   for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)put(axis==1?90:0);
   if(device_time)for(unsigned i=0;i<count;++i)put((n*count+i)*5);
   for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)put(axis==1?981:0);
   check(decoder.decode(bytes,1'000'000'000+n*count*5'000'000ULL,n),"preview decode bytes");
   const auto& frame=decoder.frame();check(frame.sensor_samples.empty(),"standard ingress has no legacy samples");
   check(observation.accept_frame(42,frame),"standard HID satisfies sensor gate");observation.unified(frame);
  }
  const auto ui=observation.ui_snapshot();
  check(ui && ui->orientation_valid && std::abs(ui->orientation[2])>.02,"standard HID preview must rotate with gyro");
  check(std::abs(ui->gyro[1]-std::numbers::pi/2)<1e-5 && std::abs(ui->accel[1]-9.81)<1e-4,"preview uses declared units");
  // The health gate must work through descriptor bytes even while only input
  // monitoring is active, for both single and multi-sample standard devices.
  for(unsigned n=13;n<=500;++n){
   std::vector<std::uint8_t> bytes;
   auto put=[&](unsigned v){bytes.push_back(v&255);bytes.push_back((v>>8)&255);};
   for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)put(axis==0?90:0);
   if(device_time)for(unsigned i=0;i<count;++i)put((n*count+i)*5);
   for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)put(axis==1?981:0);
   check(decoder.decode(bytes,1'000'000'000+n*count*5'000'000ULL,n),"health decode bytes");
   check(observation.accept_frame(42,decoder.frame()),"health observation source");observation.unified(decoder.frame());
  }
  check(observation.ui_snapshot()->accel_rejected,"standard HID input monitor must reject locked gravity before starting a mapping");
  check(!observation.ui_snapshot()->accel_verified,"rejected acceleration cannot be offered as verified");
  app::ValidationObservation responsive;
  for(unsigned n=1;n<=600;++n){
   std::vector<std::uint8_t> bytes;auto put=[&](unsigned v){bytes.push_back(v&255);bytes.push_back((v>>8)&255);};
   for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)put(0);
   if(device_time)for(unsigned i=0;i<count;++i)put((n*count+i)*5);
   for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)put((axis==1?981:0)+(n+i+axis)%17);
   check(decoder.decode(bytes,10'000'000'000+n*count*5'000'000ULL,n),"responsive acceleration decode");
   check(responsive.accept_frame(42,decoder.frame()),"responsive source");responsive.unified(decoder.frame());
  }
  check(responsive.ui_snapshot()->accel_verified&&!responsive.ui_snapshot()->accel_rejected,"responsive gravity becomes available during input monitoring");
  for(unsigned locked=0;locked<3;++locked){
   app::ValidationObservation fixed;
   for(unsigned n=1;n<=unsigned(3400/(count*5));++n){
    std::vector<std::uint8_t> bytes;auto put=[&](unsigned v){bytes.push_back(v&255);bytes.push_back((v>>8)&255);};
    for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)put(0);
    if(device_time)for(unsigned i=0;i<count;++i)put((n*count+i)*5);
    for(unsigned axis=0;axis<3;++axis)for(unsigned i=0;i<count;++i)
     put((axis==1?981:0)+(axis==locked?0:(n+i+axis)%17));
    check(decoder.decode(bytes,20'000'000'000+n*count*5'000'000ULL,n),"fixed-axis standard report");
    check(fixed.accept_frame(42,decoder.frame()),"fixed-axis source");fixed.unified(decoder.frame());
    if(n*count*5<2900)check(!fixed.ui_snapshot()->accel_rejected,"short identical runs are not sustained axis locking");
   }
   check(fixed.ui_snapshot()->accel_rejected&&!fixed.ui_snapshot()->accel_verified,"three-second locked axis is blocked without requesting tilt");
  }
 }
}
void input_health_preview() {
 mapper::app::ValidationObservation observation;
 mapper::input::UnifiedPhysicalInputFrame f;f.valid=true;f.capabilities.gyro=f.capabilities.accel=true;
 for(unsigned i=1;i<=1200;++i){
  f.timestamp_ns=i*1000000ULL;f.sequence=i;f.sensor_samples.resize(1);
  auto& sample=f.sensor_samples[0];sample.timestamp_ns=f.timestamp_ns;
  sample.gyro={0,0,0};sample.accel={0,9.80665,0};
  observation.unified(f);
 }
 if(!observation.ui_snapshot() || observation.ui_snapshot()->accel_rejected)throw std::runtime_error("stationary gravity falsely rejected");
 if(observation.ui_snapshot()->accel_verified)throw std::runtime_error("constant gravity was incorrectly treated as verified");
 for(unsigned i=1201;i<=3000;++i){
  f.timestamp_ns=i*1000000ULL;f.sequence=i;
  auto& sample=f.sensor_samples[0];sample.timestamp_ns=f.timestamp_ns;
  sample.gyro={2,0,0};sample.accel={0,9.80665,0};observation.unified(f);
 }
 if(!observation.ui_snapshot()->accel_rejected)throw std::runtime_error("preview did not reject locked gravity under tilt");
}
void fixed_axis_clock_boundaries() {
 using core::quaternion_motion::GravityEvidence;
 GravityEvidence quiet,interrupted,repeated,changing;
 for(unsigned n=0;n<=500;++n){
  const auto t=1'000'000'000ULL+n*10'000'000ULL;
  quiet.observe({},{0,9.80665,0},t,1,250'000'000);
  // A device reset every two seconds cannot accumulate a three-second fault.
  interrupted.observe({},{(n%17)*.001,9.80665,(n%19)*.001},t,1+n/200,250'000'000);
  repeated.observe({},{(n%17)*.001,9.80665,(n%19)*.001},1'000'000'000,1,250'000'000);
  // Every component changes before three seconds, even if one is quantized.
  changing.observe({},{(n%17)*.001,9.80665+(n/200)*.001,(n%19)*.001},t,1,250'000'000);
 }
 check(!quiet.verified,"all-constant stationary data remains pending, not certified or faulty");
}
void output_ui_snapshot() {
 app::ValidationObservation observation;input::UnifiedPhysicalInputFrame f;f.valid=true;f.sequence=1;f.timestamp_ns=1;observation.unified(f);
 output::Delivery d;d.frame.valid=true;
 core::HidOutputValue v;v.target.field.usage_page=9;v.target.field.usage=4;v.target.field.report_id=1;v.kind=core::HidOutputKind::Button;v.value=1;d.frame.hid_fields.push_back(v);
 d.frame.events.push_back({core::EventKind::Keyboard,65,true});
 observation.submitted(d,1,2,output::Status::Ok);
 auto s=observation.ui_snapshot();check(s&&s->output.valid&&s->output.count==1&&s->output.fields[0][1]==4&&s->output.fields[0][5]==1&&s->output.keys[65],"UI shows successful mapped output, separate from raw input");
 output::Delivery desktop;desktop.frame.valid=true;desktop.frame.events={{core::EventKind::MouseMotion,0,false,12,0}};
 observation.submitted(desktop,2,3,output::Status::Ok);s=observation.ui_snapshot();
 check(s->output.count==1&&s->output.fields[0][5]==1&&s->output.keys[65]&&s->output.mouse_x==12,"hybrid desktop route preserves mapped gamepad monitor");
 d.frame.hid_fields[0].value=0;d.frame.events={{core::EventKind::Keyboard,65,false}};observation.submitted(d,3,4,output::Status::Error);
 s=observation.ui_snapshot();check(s->output.fields[0][5]==1&&s->output.keys[65],"failed output submission is not shown as delivered");
 observation.submitted(d,5,6,output::Status::Ok);s=observation.ui_snapshot();check(s->output.fields[0][5]==0&&!s->output.keys[65],"output release clears held monitor");
}
int main(int argc,char** argv) {try {
    if(argc==3 && std::string_view(argv[1])=="--replay-profile"){replay_profile(argv[2]);return 0;}
    if(argc==2 && std::string_view(argv[1])=="--descriptor-telemetry") {
        auto d=input::protocols::translated::description(23,6,false,32);
        const auto line=app::input_descriptor_telemetry(*d);
        check(line.find_first_of("\r\n")==std::string::npos,"descriptor must occupy one stdout record");
        const auto parsed=config::json::parse(line.substr(14));
        check(std::get<config::json::Value::Array>(parsed.data).size()==30,"descriptor must preserve all declared editor fields");
        std::cout<<line<<'\n';return 0;
    }
standard_hid_preview();output_ui_snapshot();input_health_preview();fixed_axis_clock_boundaries();bounded_trace_fixture();sensitivity_validation_and_statistics();gates_and_generic();batches_and_real_protocol();writes_fail_closed();quaternion_diagnostic_backend_isolation();quaternion_trace_fixture();std::cout<<"validation bootstrap PASS; hardware NOT RUN\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
