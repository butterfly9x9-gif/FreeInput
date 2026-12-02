#include "platform/windows/output/hid_mouse_api.h"
#include <stdexcept>

namespace mapper::platform::windows::output {
namespace {
class HidMouseApi final:public DesktopApi {
    std::shared_ptr<HidMouseTransport> mouse_;
    std::shared_ptr<DesktopApi> keyboard_;
    std::uint8_t buttons_{};
    bool opened_{};
    std::uint32_t error_{};
public:
    HidMouseApi(std::shared_ptr<HidMouseTransport> m,std::shared_ptr<DesktopApi> k):mouse_(std::move(m)),keyboard_(std::move(k)){}
    ~HidMouseApi() override{close();}
    Status open() override{
        if(opened_)return Status::Invalid;
        auto status=keyboard_->open();if(status!=Status::Ok)return status;
        try{status=mouse_->open();}catch(...){keyboard_->close();throw;}
        if(status!=Status::Ok){keyboard_->close();error_=1;return status;}
        opened_=true;buttons_=0;error_=0;return Status::Ok;
    }
    Status send(const DesktopOperation& op) override{
        if(!opened_)return Status::Closed;
        if(op.kind==core::EventKind::Keyboard){auto s=keyboard_->send(op);error_=keyboard_->last_error();return s;}
        auto next=buttons_;HidMouseReport report;
        if(op.kind==core::EventKind::MouseButton){
            if(op.code<1||op.code>5)return Status::Invalid;
            const auto bit=std::uint8_t(1u<<(op.code-1));
            next=op.pressed?std::uint8_t(next|bit):std::uint8_t(next&~bit);
        }else if(op.kind==core::EventKind::MouseWheel){
            if(op.y||op.x < -100||op.x>100)return Status::Invalid;
            report.wheel=op.x;
        }else if(op.kind==core::EventKind::MouseMotion){
            if(!op.x&&!op.y)return Status::Ok;
            report.x=op.x;report.y=op.y;
        }else return Status::Unsupported;
        report.buttons=next;
        const auto status=mouse_->submit(report);error_=status==Status::Ok?0:1;
        if(status==Status::Ok)buttons_=next;
        return status; // Never silently retry through SendInput after failure.
    }
    void close() noexcept override{
        if(!opened_)return;
        try{mouse_->submit({});}catch(...){}
        mouse_->close();keyboard_->close();opened_=false;buttons_=0;
    }
    std::uint32_t last_error() const noexcept override{return error_;}
};
}
std::shared_ptr<DesktopApi> make_hid_mouse_api(std::shared_ptr<HidMouseTransport> m,std::shared_ptr<DesktopApi> k){
    if(!m||!k)throw std::invalid_argument("mouse and keyboard transports required");
    return std::make_shared<HidMouseApi>(std::move(m),std::move(k));
}
}
