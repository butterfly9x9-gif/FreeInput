#include "freeinput/runtime.h"
#include "platform/windows/live/calibration_link.h"
#include "platform/windows/hidhide/driver_snapshot.h"
#include "platform/windows/live/output.h"
#include "app/live/worker.h"
#include "app/filters/library.h"
#include "config/json.h"

namespace win=mapper::platform::windows::live;
namespace live=mapper::app::live;
namespace orbit=mapper::config::orbit;
namespace exec=mapper::core::execution;
namespace json=mapper::config::json;
using json::Value;
using Object=Value::Object;
using Array=Value::Array;
namespace {
thread_local std::string result,error;
template<class T,class F>T guard(T failure,F f)noexcept{
    error.clear();
    try{return f();}
    catch(const std::exception& e){try{error=e.what();}catch(...){}}
    catch(...){}
    return failure;
}
Value number(auto n){return Value{json::Number{std::to_string(n)}};}
Value string(const char* s){return Value{std::string(s)};}
const char* publish(Value v){result=json::write(v);return result.c_str();}
Object diagnostics(const live::Status& s){
    constexpr const char* states[]{"prepared","active","paused","waiting","failed","cleanup","stopped","review"};
    constexpr const char* reasons[]{"none","permission","lease","missing","layout","temporary","overflow",
                                    "lost","output","input","environment","release"};
    constexpr const char* gravity[]{"unused","checking","verified","rejected","unconfirmed"};
    const auto& m=s.stats;
    return {{"state",string(states[int(s.state)])},{"reason",string(reasons[int(s.reason)])},
        {"gravity",string(gravity[int(s.sensors.gravity)])},{"calibration",string(live::calibration_name(s.sensors.calibration))},
        {"gravityBlocked",Value{s.sensors.gravity_blocked()}},{"calibrationSamples",number(s.sensors.samples)},{"sessionBias",Value{s.sensors.has_bias}},
        {"visibilityHeld",Value{s.visibilityHeld}},{"detail",string(m.detail.data())},{"locked",Value{s.locked}},{"generation",number(m.generation)},{"frames",number(m.frames)},
        {"desktopEvents",number(m.desktop_events)},{"reports",number(m.reports)},{"samples",number(m.samples)},
        {"discardedMoves",number(m.discarded_moves)},{"disconnects",number(m.disconnects)},
        {"overflows",number(m.overflows)},{"pauses",number(m.pauses)},{"retries",number(s.retries)},
        {"retryAtNs",number(s.retry_at)},{"failures",number(m.failures)},{"cleanupErrors",number(m.cleanup_errors)}};
}
}
struct fi_runtime {
    win::Input input;
    win::Output output;
    win::Services services{input,output};
    live::Pump pump;
    live::Worker worker{pump};
    Value plan;
    orbit::SourceLayout layout;
    std::string profile;
    fi_runtime(orbit::Review review,live::Device device,orbit::SourceLayout source):
        pump(mapper::app::filters::prepare(exec::lower(review.compilation.graph)),std::move(device),input,input,services,output),
        plan(json::parse(orbit::explain(review))),layout(std::move(source)),profile(review.compilation.graph.profile){}
};
fi_calibration_v1* fi_calibration_create_v1(){
    return guard<fi_calibration_v1*>(nullptr,[]{return new fi_calibration_v1;});
}
void fi_calibration_free_v1(fi_calibration_v1* c){delete c;}
int fi_runtime_calibration_v1(fi_runtime* r,fi_calibration_v1* c){
    return guard(0,[&]{return r&&c&&r->pump.use_calibration(c->link);});
}
const char* fi_runtime_error_v1(){return error.c_str();}
const char* fi_runtime_filters_v1(const char* directory,int poll){
    return guard<const char*>(nullptr,[&]{
        result=mapper::app::filters::command(poll?R"({"action":"issues"})":R"({"action":"load"})",directory);
        return result.c_str();
    });
}
const char* fi_runtime_environment_v1(){
    return guard<const char*>(nullptr,[]{
        auto root=win::module_directory();
        return publish(Value{Object{
            {"abi",number(1)},{"bridgeAbiRequired",number(20009)},
            {"bridgePresent",Value{std::filesystem::is_regular_file(root/L"OfficialBridge.dll")}},
            {"profilesPresent",Value{std::filesystem::is_directory(root/L"profiles")}},
            {"hidHideAvailable",Value{windows_host::hidhide::HidHideHost{}.available()}},
            {"recoveryJournal",Value{std::filesystem::exists(mapper::app::HidHideLease::recovery_path())}}}});
    });
}
const char* fi_runtime_hidhide_snapshot_v1(const char* executable){
    return guard<const char*>(nullptr,[&]{
        const auto state=windows_host::hidhide::read_driver_snapshot();
        Array hidden;
        for(const auto& item:state.hidden_device_instances){
            auto bytes=std::filesystem::path(item).u8string();
            hidden.push_back(Value{std::string(bytes.begin(),bytes.end())});
        }
        const bool listed=executable&&state.lists_application(std::filesystem::u8path(executable));
        return publish(Value{Object{{"hidden",Value{std::move(hidden)}},{"allowListed",Value{listed}},
            {"cloak",Value{state.cloak_enabled}},{"inverse",Value{state.inverse_app_list_enabled}}}});
    });
}
const char* fi_runtime_visibility_v1(const char* key){
    return guard<const char*>(nullptr,[&]{
        using namespace windows_host::hidhide;
        HidHideHost host;
        Object info{{"recoveryJournal",Value{std::filesystem::exists(mapper::app::HidHideLease::recovery_path())}}};
        auto report=[&](const char* state){
            info["state"]=string(state);
            return publish(Value{std::move(info)});
        };
        if(!host.available())return report("missing");
        auto status=host.query_status();
        if(!status)return report("unreadable");
        const auto app=HidHideHost::current_mapper_executable_path();
        info["cloak"]=Value{status->cloak_enabled};
        info["listed"]=number(status->hidden_device_instances.size());
        info["allowListed"]=Value{status->lists_application(app)};
        if(status->inverse_app_list_enabled)return report("inverse");
        if(!key||!*key)return report("readable");
        fi_stream::Discovery scan;
        auto selected=win::select_source(win::enumerate(scan),key);
        auto scope=resolve_selection(host,*status,win::selected_endpoints(scan,selected.choice));
        if(!scope)return report("unverified");
        info["selectedHidden"]=Value{scope->all_listed&&status->cloak_enabled};
        if(!scope->permits(*status,scope->instances))return report("other-devices");
        return report("ready");
    });
}
const char* fi_runtime_sources_v1(){
    return guard<const char*>(nullptr,[]{
        fi_stream::Discovery scan;
        result=win::describe_sources(win::enumerate(scan));
        return result.c_str();
    });
}
fi_runtime* fi_runtime_prepare_v1(const char* document,const char* key){
    return guard<fi_runtime*>(nullptr,[&]{
        if(!document||!key||!*key)throw std::invalid_argument("document and source key required");
        fi_stream::Discovery scan;
        auto selected=win::select_source(win::enumerate(scan),key);
        auto review=orbit::inspect(document,&selected.layout);
        return new fi_runtime(std::move(review),std::move(selected.device),std::move(selected.layout));
    });
}
const char* fi_runtime_status_v1(fi_runtime* r){
    return guard<const char*>(nullptr,[&]()->const char*{
        if(!r)return nullptr;
        auto o=diagnostics(r->worker.status());
        auto f=r->services.feedback_status();
        o["feedbackReceived"]=number(f.received);o["feedbackWrites"]=number(f.writes);
        o["feedbackFailed"]=Value{f.failed};
        o["plan"]=r->plan;
        return publish(Value{std::move(o)});
    });
}
const char* fi_runtime_preview_v1(fi_runtime* r){
    return guard<const char*>(nullptr,[&]()->const char*{
        if(!r)return nullptr;
        const auto sensors=r->worker.status().sensors;
        result=r->input.preview({sensors.calibration,sensors.offset,sensors.samples});
        return result.c_str();
    });
}
int fi_runtime_start_v1(fi_runtime* r,uint32_t flags){
    return guard(0,[&]{
        if(!r||(flags&~255u)||r->worker.status().state!=live::State::Prepared)return false;
        r->input.monitor(bool(flags&FI_MONITOR));
        return r->worker.start({bool(flags&FI_ALLOW_DESKTOP),bool(flags&FI_ALLOW_VIRTUAL),
            bool(flags&FI_ALLOW_MAINTENANCE),bool(flags&FI_ALLOW_FEEDBACK),bool(flags&FI_ALLOW_HIDHIDE),bool(flags&FI_REVIEW_GRAVITY)},bool(flags&FI_START_PAUSED));
    });
}
int fi_runtime_pause_v1(fi_runtime* r,int pause){
    return guard(0,[&]{return r&&r->worker.pause(pause!=0);});
}
int fi_runtime_retune_v1(fi_runtime* r,const char* document){
    return guard(0,[&]{
        if(!r||!document||r->worker.status().state!=live::State::Paused)return false;
        auto review=orbit::inspect(document,&r->layout);
        const auto& graph=review.compilation.graph;
        if(graph.profile!=r->profile||graph.actions.empty())return false;
        auto plan=json::parse(orbit::explain(review));
        if(!r->worker.retune(mapper::app::filters::prepare(exec::lower(graph))))return false;
        r->plan=std::move(plan);
        return true;
    });
}
int fi_runtime_resolve_gravity_v1(fi_runtime* r,int allow){
    return guard(0,[&]{return r&&(allow==0||allow==1)&&r->worker.resolve_gravity(allow!=0);});
}
int fi_runtime_recalibrate_v1(fi_runtime* r){
    return guard(0,[&]{return r&&r->worker.recalibrate();});
}
int fi_runtime_stop_v1(fi_runtime* r){
    return guard(0,[&]{return r&&r->worker.stop();});
}
int fi_runtime_close_v1(fi_runtime** r){
    return guard(0,[&]{
        if(!r)return false;
        if(*r&&!(*r)->worker.stop())return false;
        delete *r;*r=nullptr;return true;
    });
}
