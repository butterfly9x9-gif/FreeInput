#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
#include <wrl/client.h>
#include <v4/GameInput.h>
#include "platform/windows/xinput_source.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <cstdio>
#include <mutex>
#include <thread>

namespace mapper::platform::windows {
namespace {
namespace mi=mapper::input;
using namespace GameInput::v4;
using Microsoft::WRL::ComPtr;
using namespace std::chrono_literals;

struct Inventory {
    std::mutex mutex;
    std::vector<ComPtr<IGameInputDevice>> devices;
    std::condition_variable updated;
    bool failed{};
};
void CALLBACK found(GameInputCallbackToken,void* context,GameInputDeviceEvent event,IGameInputDevice* device) {
    auto& inventory=*static_cast<Inventory*>(context);
    std::lock_guard lock(inventory.mutex);
    const auto match=[&](const auto& item){return item.Get()==device;};
    if(event==GameInputDeviceEventDisconnected){std::erase_if(inventory.devices,match);return;}
    if(event!=GameInputDeviceEventConnected || std::any_of(inventory.devices.begin(),inventory.devices.end(),match))return;
    try{inventory.devices.emplace_back(device);}catch(...){inventory.failed=true;}
    inventory.updated.notify_all();
}

// Prove this interface descends through a physical transport. A software bus
// can present an ordinary USB identity; its driver and ancestors still matter.
struct Attachment {
    std::string id;
    mi::Bus bus{mi::Bus::Unknown};
    std::wstring wired_xusb;
    std::wstring hid_interface;
    bool shared_receiver{};
};
std::wstring unique_interface(GUID kind,wchar_t* instance) {
    ULONG size{};
    if(CM_Get_Device_Interface_List_SizeW(&size,&kind,instance,
        CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS || size<3)return {};
    std::vector<wchar_t> paths(size);
    if(CM_Get_Device_Interface_ListW(&kind,instance,paths.data(),size,
        CM_GET_DEVICE_INTERFACE_LIST_PRESENT)!=CR_SUCCESS)return {};
    const auto end=std::find(paths.begin(),paths.end(),L'\0');
    if(end==paths.begin() || end==paths.end() || end+1==paths.end() || end[1]!=0)return {};
    return {paths.begin(),end};
}
// HidHide lists HID collections. XUSB exposes the input API on their
// ancestor; only use a unique present gamepad/joystick below that interface.
std::wstring dedicated_game_hid(DEVINST parent,const GUID& hid) {
    DEVINST first{};
    if(CM_Get_Child(&first,parent,0)!=CR_SUCCESS)return {};
    std::vector<DEVINST> pending{first};
    std::wstring match;
    unsigned visited=0;
    while(!pending.empty()){
        if(++visited>256)return {};
        const auto node=pending.back();pending.pop_back();
        DEVINST adjacent{};
        if(CM_Get_Sibling(&adjacent,node,0)==CR_SUCCESS)pending.push_back(adjacent);
        if(CM_Get_Child(&adjacent,node,0)==CR_SUCCESS)pending.push_back(adjacent);
        wchar_t instance[MAX_DEVICE_ID_LEN]{};
        if(CM_Get_Device_IDW(node,instance,MAX_DEVICE_ID_LEN,0)!=CR_SUCCESS)return {};
        auto path=unique_interface(hid,instance);
        if(path.empty())continue;
        DEVPROPTYPE type{};
        ULONG size{};
        if(CM_Get_DevNode_PropertyW(node,&DEVPKEY_Device_HardwareIds,&type,nullptr,&size,0)!=CR_BUFFER_SMALL ||
           size<4 || size%sizeof(wchar_t) || size>65536)return {};
        std::vector<wchar_t> ids(size/sizeof(wchar_t));
        if(CM_Get_DevNode_PropertyW(node,&DEVPKEY_Device_HardwareIds,&type,reinterpret_cast<PBYTE>(ids.data()),&size,0)!=CR_SUCCESS ||
           type!=DEVPROP_TYPE_STRING_LIST || size!=ids.size()*sizeof(wchar_t) || ids.back()!=0 || ids[ids.size()-2]!=0)return {};
        for(auto id=ids.data();*id;id+=wcslen(id)+1){
            if(_wcsicmp(id,L"HID_DEVICE_UP:0001_U:0005") && _wcsicmp(id,L"HID_DEVICE_UP:0001_U:0004"))continue;
            if(!match.empty())return {};
            match=std::move(path);
            break;
        }
    }
    return match;
}
std::wstring wired_xusb_interface(DEVINST node,wchar_t* instance,bool& shared_receiver) {
    // Only a dedicated wired interface has one controller at address zero.
    // The wireless receiver protocol has several players on one devnode.
    wchar_t ids[1024]{};
    DEVPROPTYPE type{};ULONG bytes=sizeof(ids);
    if(CM_Get_DevNode_PropertyW(node,&DEVPKEY_Device_CompatibleIds,&type,reinterpret_cast<PBYTE>(ids),&bytes,0)!=CR_SUCCESS ||
       type!=DEVPROP_TYPE_STRING_LIST || bytes>sizeof(ids) || bytes<4 || bytes%2 || ids[bytes/2-1]!=0 || ids[bytes/2-2]!=0)return {};
    bool wired=false;
    for(auto* id=ids;*id;id+=wcslen(id)+1){
        if(_wcsicmp(id,L"USB\\Class_FF&SubClass_5D&Prot_81")==0)shared_receiver=true;
        if(_wcsicmp(id,L"USB\\Class_FF&SubClass_5D&Prot_01")==0)wired=true;
    }
    if(!wired || shared_receiver)return {};
    GUID xusb{0xec87f1e3,0xc13b,0x4100,{0xb5,0xf7,0x8b,0x84,0xd5,0x42,0x60,0xcb}};
    return unique_interface(xusb,instance);
}
Attachment physical_attachment(const std::string& path) {
    const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path.c_str(),-1,nullptr,0);
    if(size<=1)return {};
    std::wstring wide(size,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path.c_str(),-1,wide.data(),size))return {};
    wchar_t instance[MAX_DEVICE_ID_LEN]{};
    ULONG bytes=sizeof(instance); DEVPROPTYPE type{};
    if(CM_Get_Device_Interface_PropertyW(wide.c_str(),&DEVPKEY_Device_InstanceId,&type,
        reinterpret_cast<PBYTE>(instance),&bytes,0)!=CR_SUCCESS || type!=DEVPROP_TYPE_STRING)return {};
    DEVINST node{};
    if(CM_Locate_DevNodeW(&node,instance,CM_LOCATE_DEVNODE_NORMAL)!=CR_SUCCESS)return {};
    GUID container{};bytes=sizeof(container);
    if(CM_Get_DevNode_PropertyW(node,&DEVPKEY_Device_ContainerId,&type,reinterpret_cast<PBYTE>(&container),&bytes,0)!=CR_SUCCESS ||
       type!=DEVPROP_TYPE_GUID || container==GUID{})return {};
    wchar_t guid[40]{};
    if(!StringFromGUID2(container,guid,40))return {};
    std::string id="container-";
    for(unsigned i=1;i<37;++i)if(i!=24)id+=char(towlower(guid[i])); // existing container key omits final separator
    mi::Bus bus=mi::Bus::Unknown;
    std::wstring xusb;
    bool shared_receiver=false;
    // Find a HID collection on the selected devnode only. A sibling in a
    // receiver/container is not evidence of the same controller.
    GUID hid{0x4d1e55b2,0xf16f,0x11cf,{0x88,0xcb,0x00,0x11,0x11,0x00,0x00,0x30}};
    auto visibility=unique_interface(hid,instance);
    for(unsigned depth=0;depth<32;++depth){
        if(CM_Get_Device_IDW(node,instance,MAX_DEVICE_ID_LEN,0)!=CR_SUCCESS)return {};
        const std::wstring_view name(instance);
        if(name.starts_with(L"SWD\\") || name.starts_with(L"ROOT\\") || name.starts_with(L"VIGEMBUS\\"))return {};
        wchar_t service[256]{}; bytes=sizeof(service);
        auto result=CM_Get_DevNode_PropertyW(node,&DEVPKEY_Device_Service,&type,reinterpret_cast<PBYTE>(service),&bytes,0);
        if(result==CR_SUCCESS && type==DEVPROP_TYPE_STRING && _wcsicmp(service,L"nssvpd")==0)return {};
        if(xusb.empty() && name.starts_with(L"USB\\")){
            xusb=wired_xusb_interface(node,instance,shared_receiver);
            if(visibility.empty() && !xusb.empty())visibility=dedicated_game_hid(node,hid);
        }
        if(name.starts_with(L"BTH"))bus=mi::Bus::Bluetooth;
        if(bus==mi::Bus::Unknown && name.starts_with(L"USB\\"))bus=mi::Bus::Usb;
        if(name.starts_with(L"PCI\\") || name.starts_with(L"ACPI\\"))return bus==mi::Bus::Unknown ? Attachment{} : Attachment{id,bus,std::move(xusb),visibility,shared_receiver};
        DEVINST parent{};
        if(CM_Get_Parent(&parent,node,0)!=CR_SUCCESS)return {};
        node=parent;
    }
    return {};
}

class BoundTransport final:public mi::DeviceTransport {
    ComPtr<IGameInput> api_;
    ComPtr<IGameInputDevice> device_;
    std::string path_;
    mi::PlatformServices& clock_;
    bool guide_,motor_;
    std::wstring xusb_path_;
    HANDLE xusb_{INVALID_HANDLE_VALUE};
    std::atomic<bool> opened_{},ready_{};
    GameInputCallbackToken token_{},device_token_{};
    std::atomic<bool> disconnected_{};
    std::mutex motor_mutex_;
    std::chrono::steady_clock::time_point next_motor_{};
    HANDLE wake_{};
    std::mutex readings_mutex_;
    std::deque<ComPtr<IGameInputReading>> readings_;
    bool readings_lost_{};
    uint64_t callbacks_{},first_reading_us_{},last_reading_us_{};
    bool accepting_readings_{};
    uint64_t first_callback_time_{};
    ComPtr<IGameInputReading> initial_state_;
    void enqueue(IGameInputReading* reading) noexcept {
        std::lock_guard lock(readings_mutex_);
        if(!accepting_readings_ || readings_lost_ || reading->GetTimestamp()<first_callback_time_)return;
        const auto timestamp=reading->GetTimestamp();
        if(!callbacks_++)first_reading_us_=timestamp;
        last_reading_us_=timestamp;
        try{
            if(readings_.size()>=4096)readings_lost_=true;
            else readings_.emplace_back(reading);
        }catch(...){readings_lost_=true;}
        SetEvent(wake_);
    }
    std::jthread worker_;

    void run(std::stop_token stop,void* context,Receive receive) {
        std::stop_callback cancel(stop,[this]{SetEvent(wake_);});
        bool initialized=false;
        const auto provider_anchor=api_->GetCurrentTimestamp();
        const auto host_anchor=clock_.monotonic_time_ns();
        uint64_t sequence=0,last=0;
        auto fault=[&](bool disconnected){
            if(!stop.stop_requested())receive(context,{disconnected ? mi::TransportEventKind::Disconnected : mi::TransportEventKind::Error});
        };
        while(!stop.stop_requested()) {
            if(disconnected_ || !device_->IsConnected()){fault(true);return;}
            if(ready_.load()) {
                ComPtr<IGameInputReading> reading;
                bool bootstrap=false;
                {
                    std::lock_guard lock(readings_mutex_);
                    if(readings_lost_){fault(false);return;}
                    if(initial_state_){
                        reading=std::move(initial_state_);
                        bootstrap=true;
                    }else if(!readings_.empty()){
                        reading=std::move(readings_.front());
                        readings_.pop_front();
                    }
                }
                if(reading) {
                    GameInputGamepadState pad{};
                    if(!reading->GetGamepadState(&pad)){fault(false);return;}
                    mi::protocols::XboxNativeBasic state;
                    constexpr GameInputGamepadButtons buttons[]{GameInputGamepadA,GameInputGamepadB,GameInputGamepadX,GameInputGamepadY,
                        GameInputGamepadLeftShoulder,GameInputGamepadRightShoulder,GameInputGamepadView,GameInputGamepadMenu,
                        GameInputGamepadLeftThumbstick,GameInputGamepadRightThumbstick};
                    for(unsigned i=0;i<std::size(buttons);++i)state.buttons[i]=(pad.buttons&buttons[i])!=0;
                    constexpr GameInputGamepadButtons directions[]{GameInputGamepadDPadUp,GameInputGamepadDPadRight,GameInputGamepadDPadDown,GameInputGamepadDPadLeft};
                    for(unsigned i=0;i<4;++i)if(pad.buttons&directions[i])state.hat|=1u<<i;
                    state.sticks={pad.leftThumbstickX,pad.leftThumbstickY,pad.rightThumbstickX,pad.rightThumbstickY};
                    state.triggers={pad.leftTrigger,pad.rightTrigger};
                    state.guide_supported=guide_;state.feedback_supported=motor_;
                    GameInputSystemButtons system{};
                    state.guide_pressed=guide_ && reading->GetSystemButtonState(&system) && (system&GameInputSystemButtonGuide);
                    mi::UnifiedPhysicalInputFrame frame;
                    if(!mi::protocols::normalize_xbox_native_basic(state,frame)){fault(false);return;}
                    const auto timestamp=reading->GetTimestamp();
                    if(timestamp>=provider_anchor)frame.timestamp_ns=host_anchor+(timestamp-provider_anchor)*1000;
                    else if(provider_anchor-timestamp<host_anchor/1000)frame.timestamp_ns=host_anchor-(provider_anchor-timestamp)*1000;
                    if(!frame.timestamp_ns){fault(false);return;}
                    // Provider time is expressed in microseconds. Distinct ordered
                    // callbacks can share a timestamp, including opposite edges.
                    if(initialized && frame.timestamp_ns<last){fault(false);return;}
                    last=frame.timestamp_ns;frame.sequence=++sequence;
                    frame.provenance={bootstrap ? mi::InputOrigin::PolledSnapshot : mi::InputOrigin::NativeUpdate,false,0};
                    initialized=true;
                    receive(context,{mi::TransportEventKind::NativeState,{},&frame});
                    continue;
                }
                // No further provider reading. Keep connection evidence distinct
                // from samples/edges. Wake on the next actual GameInput reading.
                if(initialized)receive(context,{mi::TransportEventKind::Liveness,{},nullptr,clock_.monotonic_time_ns()});
            }
            if(WaitForSingleObject(wake_,10)==WAIT_FAILED){fault(false);return;}
        }
    }
public:
    BoundTransport(ComPtr<IGameInput> api,ComPtr<IGameInputDevice> device,std::string path,
        mi::PlatformServices& clock,bool guide,bool motor,std::wstring xusb):
        api_(std::move(api)),device_(std::move(device)),path_(std::move(path)),clock_(clock),guide_(guide),motor_(motor),xusb_path_(std::move(xusb)){}
    ~BoundTransport(){close();}
    bool open(const mi::PlatformDeviceLocator& locator) override {
        if(opened_ || disconnected_ || path_!=locator.opaque || !device_->IsConnected())return false;
        auto connection=[](GameInputCallbackToken,void* context,GameInputDeviceEvent event,IGameInputDevice*){
            if(event==GameInputDeviceEventDisconnected)static_cast<BoundTransport*>(context)->disconnected_=true;
        };
        if(FAILED(api_->RegisterDeviceCallback(device_.Get(),GameInputKindGamepad,this,connection,&device_token_)))return false;
        opened_=true;
        if(!device_->IsConnected() || disconnected_){close();return false;}
        return true;
    }
    void close() noexcept override {
        const bool subscribed=opened_.exchange(false);
        stop_receiving();
        if(subscribed)api_->UnregisterCallback(device_token_);
        std::lock_guard lock(motor_mutex_);
        if(xusb_!=INVALID_HANDLE_VALUE){CloseHandle(xusb_);xusb_=INVALID_HANDLE_VALUE;}
    }
    mi::TransportCapabilities available_capabilities() const noexcept override {return mi::capability(mi::TransportCapability::NativeState);}
    bool set_native_rumble(std::uint8_t low,std::uint8_t high) override {
        std::lock_guard lock(motor_mutex_);
        if(!opened_ || !motor_ || disconnected_ || !device_->IsConnected())return false;
        std::this_thread::sleep_until(next_motor_);
        if(!opened_ || disconnected_ || !device_->IsConnected())return false;
        if(!xusb_path_.empty()){
            if(xusb_==INVALID_HANDLE_VALUE){
                xusb_=CreateFileW(xusb_path_.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                                  OPEN_EXISTING,0,nullptr);
                if(xusb_==INVALID_HANDLE_VALUE)return false;
            }
            if(disconnected_ || !device_->IsConnected())return false;
            // XUSB SET_STATE (motor command), via the selected wired interface.
            uint8_t command[]{0,0,low,high,2};
            DWORD written{};
            return DeviceIoControl(xusb_,0x8000a010,command,sizeof(command),
                                   nullptr,0,&written,nullptr)!=FALSE;
        }
        ComPtr<IGameInputRawDeviceReport> report;
        if(FAILED(device_->CreateRawDeviceReport(9,GameInputRawOutputReport,&report)))return false;
        auto scale=[](unsigned v){return uint8_t(v*257/655);};
        // GIP message body. GameInput supplies the message header and binds
        // transmission (including zero) to this particular device object.
        const uint8_t payload[]{0,0x0f,0,0,scale(low),scale(high),0xff,0,0xeb};
        const bool sent=report->GetRawDataSize()==sizeof(payload) && report->SetRawData(sizeof(payload),payload) &&
               SUCCEEDED(device_->SendRawDeviceOutput(report.Get()));
        next_motor_=std::chrono::steady_clock::now()+10ms;
        return sent;
    }
    bool start_receiving(void* context,Receive receive) override {
        if(!opened_ || worker_.joinable() || !receive)return false;
        wake_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!wake_)return false;
        auto changed=[](GameInputCallbackToken,void* context,IGameInputReading* reading){static_cast<BoundTransport*>(context)->enqueue(reading);};
        if(FAILED(api_->RegisterReadingCallback(device_.Get(),GameInputKindGamepad,this,changed,&token_))){
            CloseHandle(wake_);wake_=nullptr;return false;
        }
        try {worker_=std::jthread([this,context,receive](std::stop_token stop){
            try{run(stop,context,receive);}catch(...){if(!stop.stop_requested())receive(context,{mi::TransportEventKind::Error});}
        });return true;}catch(...){stop_receiving();return false;}
    }
    void input_ready() noexcept override {
        // The subscription is already live. Partition by provider time so a
        // snapshot racing ahead of callbacks cannot replace their first edges.
        {
            std::lock_guard lock(readings_mutex_);
            first_callback_time_=api_->GetCurrentTimestamp();
            accepting_readings_=true;
        }
        ComPtr<IGameInputReading> snapshot;
        const auto hr=api_->GetCurrentReading(GameInputKindGamepad,device_.Get(),&snapshot);
        {
            std::lock_guard lock(readings_mutex_);
            if(SUCCEEDED(hr) && snapshot && snapshot->GetTimestamp()<first_callback_time_)
                initial_state_=std::move(snapshot);
            else if(FAILED(hr) && hr!=GAMEINPUT_E_READING_NOT_FOUND)
                readings_lost_=true;
            ready_=true;
        }
        SetEvent(wake_);
    }
    void stop_receiving() noexcept override {
        if(worker_.joinable()){worker_.request_stop();worker_.join();}
        if(wake_){
            api_->UnregisterCallback(token_);
            CloseHandle(wake_);wake_=nullptr;
            std::printf("GAMEINPUT_ACQUISITION source=%s callback_readings=%llu provider_window_us=%llu acquisition_error=%u hardware_rate=unknown\n",
                        path_.c_str(),static_cast<unsigned long long>(callbacks_),
                        static_cast<unsigned long long>(last_reading_us_>=first_reading_us_ ? last_reading_us_-first_reading_us_ : 0),
                        unsigned(readings_lost_));
        }
        ready_=false;
        std::lock_guard lock(readings_mutex_);
        callbacks_=first_reading_us_=last_reading_us_=0;
        readings_.clear();initial_state_.Reset();accepting_readings_=false;readings_lost_=false;
    }
    int get_feature(std::span<uint8_t>) override{return -1;}
    int send_feature(std::span<const uint8_t>) override{return -1;}
    int write(std::span<const uint8_t>) override{return -1;}
    bool arm_report_wait() override{return false;}
    mi::ReportWaitStatus wait_next_report(mi::OwnedRawReport&,uint32_t) override{return mi::ReportWaitStatus::Cancelled;}
    void finish_report_wait() noexcept override{}
    void cancel_report_wait() noexcept override{}
};
}

static std::optional<BoundXboxSource> bind_device(const ComPtr<IGameInput>& api,const ComPtr<IGameInputDevice>& device,mi::PlatformServices& clock) {
    BoundXboxSource source;source.excluded=true;
    uint32_t slot{};
    if(device->GetXInputDeviceIndex(&slot) && slot<4)source.xinput_slot=slot;
    const auto family=device->GetDeviceFamily();
    const bool provider_xbox=family==GameInputFamilyXbox360 || family==GameInputFamilyXboxOne || source.xinput_slot.has_value();
    const auto excluded=[&]() -> std::optional<BoundXboxSource> {
        if(provider_xbox || family==GameInputFamilyVirtual)return source;
        return std::nullopt;
    };
    if(family==GameInputFamilyVirtual || !device->IsConnected())return excluded();
    const auto path_size=device->GetPnpPath(0,nullptr);
    if(!path_size || path_size>32768)return excluded();
    std::vector<char> path(path_size+1);
    device->GetPnpPath(static_cast<uint32_t>(path.size()),path.data());
    auto attachment=physical_attachment(path.data());
    if(attachment.id.empty())return excluded();
    // Some compatible controllers have neither a family classification nor
    // a slot. A dedicated physical XUSB interface proves the transport.
    if(!provider_xbox && attachment.wired_xusb.empty() && !attachment.shared_receiver)return std::nullopt;
    bool motor=false;
    const auto motors=device->GetSupportedRumbleMotors();
    if(family==GameInputFamilyXboxOne && (motors&GameInputRumbleLowFrequency) && (motors&GameInputRumbleHighFrequency)){
        std::vector<GameInputRawDeviceReportInfo> reports(device->GetOutputReportCount());
        const auto count=device->GetOutputReportInfo(static_cast<uint32_t>(reports.size()),reports.data());
        if(count<=reports.size())motor=std::any_of(reports.begin(),reports.begin()+count,[](const auto& r){
            return r.kind==GameInputRawOutputReport && r.id==9 && r.size==9;
        });
    }
    const auto& visibility=attachment.hid_interface;
    if(!visibility.empty())source.dedicated_xusb_interface=attachment.wired_xusb;
    if(!(motors&GameInputRumbleLowFrequency) ||
       !(motors&GameInputRumbleHighFrequency))attachment.wired_xusb.clear();
    motor|=!attachment.wired_xusb.empty();
    if(!visibility.empty()){
        const auto bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,visibility.data(),static_cast<int>(visibility.size()),nullptr,0,nullptr,nullptr);
        if(bytes>0){
            source.visibility_interface.resize(bytes);
            if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,visibility.data(),static_cast<int>(visibility.size()),source.visibility_interface.data(),bytes,nullptr,nullptr))
                source.visibility_interface.clear();
        }
    }
    const bool guide=(device->GetSupportedSystemButtons()&GameInputSystemButtonGuide)!=0;
    GameInputUsage usage{};device->GetUsage(&usage);
    auto& candidate=source.candidate;
    candidate.source_kind=mi::InputSourceKind::NativeState;candidate.device_class=mi::SourceDeviceClass::Physical;
    candidate.physical_id=attachment.id;
    if(attachment.shared_receiver){
        APP_LOCAL_DEVICE_ID child{};
        device->GetDeviceId(&child);
        if(std::all_of(std::begin(child.value),std::end(child.value),[](auto byte){return byte==0;}))return excluded();
        constexpr char hex[]="0123456789abcdef";
        candidate.native_child_id="gameinput-";
        for(auto byte:child.value){
            candidate.native_child_id+=hex[byte>>4];
            candidate.native_child_id+=hex[byte&15];
        }
    }
    candidate.device.identity={device->GetVendorId(),device->GetProductId(),device->GetRevisionNumber(),usage.page,usage.id,0,attachment.bus};
    candidate.device.locator.opaque=path.data();
    candidate.device.capabilities=mi::protocols::xbox_native_basic_capabilities(guide,false,motor);
    source.transport=std::make_shared<BoundTransport>(api,device,path.data(),clock,guide,motor,std::move(attachment.wired_xusb));
    source.excluded=false;
    return source;
}
std::vector<BoundXboxSource> discover_gameinput_sources(mi::PlatformServices& clock,unsigned occupied_slots) {
    ComPtr<IGameInput> api;
    if(FAILED(GameInputCreate(&api)))return {};
    api->EnableBackgroundInput(true);
    Inventory inventory;
    GameInputCallbackToken token{};
    if(FAILED(api->RegisterDeviceCallback(nullptr,GameInputKindGamepad,&inventory,found,&token)))return {};
    // Device callbacks include the initial inventory asynchronously. Collect once
    // for the discovery pass, independently of how many XInput slots are occupied.
    // A cold provider can take longer than a UI refresh to enumerate its
    // first device. Occupancy is only a discovery hint, never a routing key.
    {
        std::unique_lock lock(inventory.mutex);
        if(occupied_slots){
            inventory.updated.wait_for(lock,3s,[&]{
                unsigned identified_slots=0;
                for(const auto& device:inventory.devices){
                    uint32_t slot{};
                    if(device->GetXInputDeviceIndex(&slot) && slot<4)identified_slots|=1u<<slot;
                }
                return inventory.failed || (identified_slots&occupied_slots)==occupied_slots;
            });
        }else{
            inventory.updated.wait_for(lock,300ms,[&]{return inventory.failed;});
        }
    }
    api->UnregisterCallback(token);
    std::vector<BoundXboxSource> result;
    if(inventory.failed)throw std::runtime_error("GameInput inventory allocation failed");
    for(const auto& device:inventory.devices){
        if(auto source=bind_device(api,device,clock))result.push_back(std::move(*source));
    }
    return result;
}

}
