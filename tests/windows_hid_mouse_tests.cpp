#include "platform/windows/output/hid_mouse_api.h"
#include <iostream>
#include <stdexcept>
using namespace mapper;
namespace pc=platform::windows::output;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Mouse final:pc::HidMouseTransport {
    unsigned opened{},closed{};bool fail{};
    std::vector<pc::HidMouseReport> reports;
    output::Status open() override{++opened;return output::Status::Ok;}
    output::Status submit(const pc::HidMouseReport& r) override{if(fail)return output::Status::Error;reports.push_back(r);return output::Status::Ok;}
    void close() noexcept override{++closed;}
};
struct Keyboard final:pc::DesktopApi {
    std::vector<pc::DesktopOperation> sent;
    output::Status send(const pc::DesktopOperation& o) override{sent.push_back(o);return output::Status::Ok;}
};
int main()try{
    auto mouse=std::make_shared<Mouse>();auto keyboard=std::make_shared<Keyboard>();
    auto api=pc::make_hid_mouse_api(mouse,keyboard);
    check(mouse->opened==0,"construction created output before consent");
    check(api->open()==output::Status::Ok,"mouse open");
    check(api->send({core::EventKind::MouseButton,1,true})==output::Status::Ok,"left press");
    api->send({core::EventKind::MouseMotion,0,false,123456,-76543});
    check(mouse->reports.back().buttons==1&&mouse->reports.back().x==123456&&mouse->reports.back().y==-76543,"movement preserves exact counts and held button");
    api->send({core::EventKind::MouseWheel,0,false,-2,0});
    check(mouse->reports.back().wheel==-2&&mouse->reports.back().buttons==1&&mouse->reports.back().x==0,"wheel down two steps preserves buttons without replaying movement");
    api->send({core::EventKind::MouseButton,5,true});
    check(mouse->reports.back().wheel==0,"button change must not replay wheel impulse");
    check(mouse->reports.back().buttons==17&&mouse->reports.back().x==0,"button state must not replay previous relative motion");
    api->send({core::EventKind::Keyboard,65,true});
    check(keyboard->sent.size()==1&&keyboard->sent[0].kind==core::EventKind::Keyboard,"mouse leaked into standard output");
    mouse->fail=true;
    check(api->send({core::EventKind::MouseMotion,0,false,1,2})==output::Status::Error&&keyboard->sent.size()==1,"failed HID output fell back to SendInput");
    mouse->fail=false;api->close();api->close();
    check(mouse->closed==1&&mouse->reports.back().buttons==0&&mouse->reports.back().x==0,"shutdown neutralization and idempotence");
    check(api->send({core::EventKind::MouseMotion,0,false,1,0})==output::Status::Closed,"closed mouse accepted movement");
    std::cout<<"HID_MOUSE_PASS: independent transport, exact counts, held buttons, keyboard routing, failure, neutral close; hardware=NOT_RUN\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
