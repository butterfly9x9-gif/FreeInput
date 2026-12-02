#include "platform/windows/output/hid_mouse_api.h"
#include "platform/windows/output/hidmaestro_official/official_session.h"
#include <stdexcept>

namespace mapper::platform::windows::output {
namespace {
class OfficialMouse final:public HidMouseTransport {
    std::shared_ptr<official::Bridge> bridge_;
    std::string directory_;
    int slot_;
    bool authorized_,opened_{};
public:
    OfficialMouse(const std::filesystem::path& dll,const std::filesystem::path& directory,int slot,bool authorized):
        bridge_(std::make_shared<official::Bridge>(dll,directory)),directory_(directory.string()),slot_(slot),authorized_(authorized){}
    ~OfficialMouse() override{close();}
    Status open() override{
        if(opened_)return Status::Invalid;
        if(bridge_->open(slot_,"freeinput-relative-mouse",directory_,authorized_)!=0)
            throw std::runtime_error("VIRTUAL_MOUSE_OPEN_FAILED: "+bridge_->last_error());
        opened_=true;return Status::Ok;
    }
    Status submit(const HidMouseReport& report) override{
        if(!opened_)return Status::Closed;
        std::vector<official::Bridge::Field> fields;
        fields.reserve(8);
        for(unsigned i=0;i<5;++i)fields.push_back({9,static_cast<std::uint16_t>(i+1),1,(report.buttons>>i)&1,0});
        fields.push_back({1,0x30,2,report.x,0});fields.push_back({1,0x31,2,report.y,0});fields.push_back({1,0x38,2,report.wheel,0});
        if(bridge_->submit(slot_,fields)!=0)throw std::runtime_error("VIRTUAL_MOUSE_SUBMIT_FAILED: "+bridge_->last_error());
        return Status::Ok;
    }
    void close() noexcept override{if(opened_){try{bridge_->close(slot_);}catch(...){}opened_=false;}}
};
}
std::shared_ptr<DesktopApi> make_official_hid_mouse_api(const std::filesystem::path& dll,const std::filesystem::path& profiles,int slot,bool authorized){
    return make_hid_mouse_api(std::make_shared<OfficialMouse>(dll,profiles,slot,authorized),make_win32_desktop_api());
}
}
