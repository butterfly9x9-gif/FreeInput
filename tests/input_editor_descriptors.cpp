#include "app/input_field_listing.h"
#include "input/input_description.h"
#include "input/generic_hid.h"
#include "input/joycon_pair.h"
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
 ProtocolRegistry registry;registry.add(driver);
 // Exercise the exact discovery boundary: public standard descriptor bytes
 // from FreeHid, parsed by FreeInput. Never list a translator's internal fields.
 dump(std::string(driver.id()),inspect_input(registry,c).hid);
}
void generic_and_pair(){
 ProtocolRegistry r;SwitchBluetoothDriver left{SwitchController::JoyConLeft},right{SwitchController::JoyConRight};r.add(left);r.add(right);
 ProtocolCandidate c;c.source_kind=InputSourceKind::RawReport;c.device.identity={0x057e,0x2006,1,1,5,0,Bus::Bluetooth};
 const auto l=inspect_input(r,c).hid;c.device.identity.product_id=0x2007;
 const auto rr=inspect_input(r,c).hid;
 if(!l||!rr)throw std::runtime_error("pair standard descriptors missing");
 dump("joycon-pair",joycon_pair_description(*l,*rr));
 // An unrelated manufacturer: two samples, different Report ID and unit
 // exponent; no translator registration, model identity or private fields.
 std::vector<std::uint8_t> bytes{0x05,0x20,0x09,0x76,0xa1,1,0x85,7,0x16,0,0x80,0x26,0xff,0x7f,
     0x75,16,0x95,2,0x67,0x12,0xf0,0,0,0x55,0x0d};
 for(unsigned axis=0;axis<3;++axis){bytes.insert(bytes.end(),{0x0a,static_cast<std::uint8_t>(0x57+axis),4,0x81,2});}
 bytes.push_back(0xc0);
 bytes.insert(bytes.end(),{0x05,0x20,0x09,0x73,0xa1,1,0x67,0x11,0xe0,0,0});
 for(unsigned axis=0;axis<3;++axis){bytes.insert(bytes.end(),{0x0a,static_cast<std::uint8_t>(0x53+axis),4,0x81,2});}
 bytes.push_back(0xc0);
 GenericHidLayout layout;if(!GenericHidLayout::parse(bytes,layout))throw std::runtime_error("generic fixture parse");
 GenericHidDriver generic;ProtocolRegistry registry;registry.add(generic);
 auto description=layout.description();
 c.device.identity={0x1234,0xabcd,1,0x20,0x76,0,Bus::Usb};c.hid_description=&description;
 dump("generic-hid",inspect_input(registry,c).hid);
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
 generic_and_pair();
 return 0;
}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
