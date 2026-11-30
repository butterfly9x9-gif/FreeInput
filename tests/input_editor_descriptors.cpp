#include "app/input_field_listing.h"
#include "input/protocols/ps4.h"
#include "input/protocols/ps5_dse.h"
#include "input/protocols/switch_pro.h"
#include "input/protocols/xbox_hid_state.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::input;
using namespace mapper::input::protocols;
void dump(std::string id,std::shared_ptr<const HidInputDescription> d){
 if(!d)throw std::runtime_error("Missing production descriptor: "+id);
 for(const auto& row:mapper::app::input_field_rows(id,*d))std::cout<<row<<'\n';
}
void protocol(const ProtocolDriver& driver,unsigned vid,unsigned pid,Bus bus){
 ProtocolCandidate c;c.source_kind=InputSourceKind::RawReport;
 c.device.identity={std::uint16_t(vid),std::uint16_t(pid),1,1,5,0,bus};
 auto device=driver.create(c);if(!device)throw std::runtime_error("Fixture not supported");
 dump(std::string(driver.id()),device->declared_hid_description());
}
int main(){try{
 for(auto id:{"native-state","xbox360-wired-usb","xbox360-wireless-receiver"})dump(id,xbox_hid::description(10,255));
 for(auto id:{"xbox-bluetooth-hid","xbox-gip-wired-usb"})dump(id,xbox_hid::description(11,1023));
 protocol(Ps4Driver{},0x054c,0x05c4,Bus::Usb);
 protocol(Ps5DseDriver{},0x054c,0x0df2,Bus::Usb);
 protocol(Ps5WiredDriver{},0x054c,0x0ce6,Bus::Usb);
 protocol(Ps5BluetoothDriver{true},0x054c,0x0df2,Bus::Bluetooth);
 protocol(Ps5BluetoothDriver{},0x054c,0x0ce6,Bus::Bluetooth);
 protocol(SwitchProDriver{},0x057e,0x2009,Bus::Usb);
 protocol(SwitchBluetoothDriver{SwitchController::Pro},0x057e,0x2009,Bus::Bluetooth);
 protocol(SwitchBluetoothDriver{SwitchController::JoyConLeft},0x057e,0x2006,Bus::Bluetooth);
 protocol(SwitchBluetoothDriver{SwitchController::JoyConRight},0x057e,0x2007,Bus::Bluetooth);
 return 0;
}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
