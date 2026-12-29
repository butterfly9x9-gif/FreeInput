#include "platform/windows/live/output.h"
#include "platform/windows/live/desktop.h"

namespace mapper::platform::windows::live {
std::filesystem::path module_directory(){
    HMODULE module{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&module_directory),&module))
        throw std::runtime_error("cannot locate runtime");
    wchar_t path[32768];
    auto n=GetModuleFileNameW(module,path,32768);
    if(!n||n==32768)throw std::runtime_error("invalid runtime path");
    return std::filesystem::path(path).parent_path();
}
void Output::desktop(session::out::DesktopEvent e){live::submit(*desktop_,e);}
void Output::check(int result){
    if(result)throw std::runtime_error("virtual device "+std::to_string(result)+": "+bridge_->last_error());
}
void Output::preflight(bool authorized)const{
    if(!authorized)throw std::invalid_argument("bridge requires maintenance consent");
}
void Output::open(int slot,const contracts::VirtualModel& model,bool authorized){
    preflight(authorized);
    if(!bridge_){
        const auto root=module_directory(),dir=root/L"profiles";
        const auto utf=dir.u8string();
        profiles_.assign(utf.begin(),utf.end());
        bridge_=std::make_unique<output::official::Bridge>(root/L"OfficialBridge.dll",dir);
    }
    check(bridge_->open(slot,std::string(model.profile),profiles_,authorized));
}
void Output::submit(int slot,const session::out::Report& r){
    check(bridge_->submit(slot,r.fields,r.samples,r.reset));
}
void Output::close(int slot){
    // A missing slot does not acknowledge a previous failed disposal.
    check(bridge_->close(slot));
}
Services::Services(Input& in,Output& out):input_(in),output_(out),
    feedback_([&in](auto id,const auto& strength){
        try{return in.rumble(id,strength);}catch(...){return false;}
    }){}
void Services::hide(){
    visibility_=std::make_unique<app::HidHideLease>();
    visibility_->start_selected(input_.endpoints());
}
void Services::restore(){
    if(visibility_&&!visibility_->restore())throw std::runtime_error("device visibility recovery incomplete");
    visibility_.reset();
}
void Services::start_feedback(int slot){
    if(!feedback_.bind(slot,input_.instance(),true))throw std::runtime_error("invalid feedback route");
    output_.bridge().feedback_sink([](int i,std::uint8_t l,std::uint8_t r,void* data){
        static_cast<output::official::FeedbackRouter*>(data)->post(i,l,r);
    },&feedback_);
    registered_=true;
    feedback_.input_ready();
}
void Services::stop_feedback(){
    if(registered_){
        output_.bridge().feedback_sink(nullptr,nullptr);
        registered_=false;
    }
    feedback_.stop();
}
}
