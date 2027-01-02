#define NOMINMAX
#include <Windows.h>
#include <cfgmgr32.h>
#include "platform/windows/hidhide/hidhide_host.h"
#include "platform/windows/hidhide/driver_snapshot.h"
#include <iostream>
#include <stdexcept>
#include "hidhide_fixture.h"

using namespace windows_host::hidhide;
void check(bool value,const char* text){if(!value)throw std::runtime_error(text);}
void cloak_consent_tests(){
 using State=HidHideFixture;
 State state;
 const auto executor=[&](const auto& args){return state.run(args);};
 HidHideHost host({},executor,[](const auto& path)->std::optional<GamingDevice>{return GamingDevice{path,L"HID\\NEW",L"USB\\PHYSICAL"};});
 check(!host.ensure_cloak_enabled().success&&!state.cloak&&state.writes==0,"existing entries require consent with zero mutation");
 check(host.ensure_physical_device_hidden({L"\\\\?\\hid#new"}).success,"selected new entry added");
 check(host.ensure_cloak_enabled({L"hid\\old"}).success&&state.cloak,"case-insensitive exact consent enables original and selected entries");
 check(host.restore_owned().success&&!state.cloak&&state.hidden==std::vector<std::wstring>{L"HID\\OLD"},"restore original off state without deleting original list");
 State changed;HidHideHost raced({},[&](const auto& args){return changed.run(args);});changed.hidden.push_back(L"HID\\AFTER_PROMPT");
 check(!raced.ensure_cloak_enabled({L"HID\\OLD"}).success&&changed.writes==0,"list growth after consent refuses global enable");
 State concurrent;HidHideHost shared({},[&](const auto& args){return concurrent.run(args);});
 check(shared.ensure_cloak_enabled({L"HID\\OLD"}).success,"approved start");concurrent.hidden.push_back(L"HID\\OTHER_APP");
 check(!shared.restore_owned().success&&concurrent.cloak&&concurrent.hidden.size()==2,"concurrent hidden devices prevent global disable and remain intact");
 State enabled;enabled.cloak=true;HidHideHost external({},[&](const auto& args){return enabled.run(args);});
 check(external.ensure_cloak_enabled().success&&external.restore_owned().success&&enabled.cloak&&enabled.writes==0,"preexisting enabled cloak remains owned externally");
 State selected;HidHideHost same({},[&](const auto& args){return selected.run(args);},[](const auto& path)->std::optional<GamingDevice>{return GamingDevice{path,L"HID\\OLD",L"USB\\PHYSICAL"};});
 check(same.ensure_physical_device_hidden({L"\\\\?\\hid#old"}).success&&same.ensure_cloak_enabled({L"HID\\OLD"}).success,"selected device already in disabled list can start after consent");
 check(same.restore_owned().success&&!selected.cloak&&selected.hidden.size()==1,"selected preexisting entry survives stop");
 std::cout<<"PASS explicit cloak consent, exact list, stale consent, original off/on restore, concurrent edits and preexisting selected device (fake executor)\n";
}
void snapshot_tests(){
 const auto path=HidHideHost::current_mapper_executable_path().parent_path()/L"\u6d4b\u8bd5 \u73a9\u5bb6"/L"FreeInput.Orbit.exe";
 const auto image=driver_image_name(path);
 std::wstring list=L"\\Device\\OldVolume\\stale.exe";
 list.push_back(0);
 list+=image;
 list.push_back(0);
 list+=L"\\Device\\AnotherVolume\\later.exe";
 list.append(3,0);
 HidHideStatus status;
 status.native_image_names=true;
 status.applications=decode_driver_list(list);
 check(status.applications.size()==3&&status.applications[1]==image,"preserve Unicode, unmounted volume and subsequent paths");
 check(status.lists_application(path)&&status.lists_application(path.parent_path()/L"FREEINPUT.ORBIT.EXE"),"exact NT image match");
 check(!status.lists_application(path.parent_path()/L"other.exe"),"different executable is not owned");
 check(decode_driver_list(std::wstring(1,0)).empty(),"empty HidHide list");
 for(const auto& bad:{std::wstring{},std::wstring(L"bad"),std::wstring(L"bad\0",4),
                      std::wstring(L"a\0\0b\0\0",6),std::wstring(L"broken\npath\0\0",13)}){
   bool rejected=false;
   try{decode_driver_list(bad);}catch(const std::runtime_error&){rejected=true;}
   check(rejected,"malformed list must not be treated as a valid baseline");
 }
 std::cout<<"PASS Unicode HidHide snapshot, padded/empty lists, exact image identity and malformed data\n";
}
int main(int argc,char** argv){
 try{
  snapshot_tests();
  cloak_consent_tests();
  if(argc==2 && std::string(argv[1])=="--probe-readonly"){
   // Enumerate actual Windows paths; do not construct one from a VID/PID.
   const GUID hid={0x4d1e55b2,0xf16f,0x11cf,{0x88,0xcb,0x00,0x11,0x11,0x00,0x00,0x30}};
   ULONG length{};check(CM_Get_Device_Interface_List_SizeW(&length,const_cast<GUID*>(&hid),nullptr,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)==CR_SUCCESS,"interface size");
   std::vector<wchar_t> paths(length);
   check(CM_Get_Device_Interface_ListW(const_cast<GUID*>(&hid),nullptr,paths.data(),length,CM_GET_DEVICE_INTERFACE_LIST_PRESENT)==CR_SUCCESS,"interface list");
   HidHideHost host;std::wstring error;const auto status=host.query_status(&error);check(status.has_value(),"query status");int found=0;
   for(const wchar_t* p=paths.data();*p;p+=wcslen(p)+1){
    const std::wstring path=p;if(path.find(L"vid_04b4&pid_2410&mi_02")==std::wstring::npos)continue;
    ++found;PhysicalInputIdentity input{path};
    auto old=match_physical_gaming_device(input,status->gaming_devices),current=host.match_selected_device(input,*status);
    std::wcout<<L"path="<<path<<L" gaming_list_match="<<static_cast<int>(old.status)<<L" resolved="<<static_cast<int>(current.status)<<L" instance="<<current.device_instance_path<<L'\n';
    check(current.status==MatchStatus::Matched,"physical receiver identity resolution");
    input.expected_instance=current.device_instance_path;check(host.match_selected_device(input,*status).status==MatchStatus::Matched,"pinned identity");
    const auto assessment=host.assess_configuration(HidHideHost::current_mapper_executable_path(),input);
    check(assessment.readiness==ConfigurationReadiness::Ready||assessment.readiness==ConfigurationReadiness::NeedsConsent,"read-only readiness");
   }
   check(found>0,"receiver absent");std::cout<<"PASS read-only physical identity; no configuration or driver changes\n";return 0;
  }
  const std::wstring path=L"\\\\?\\hid#vendor-receiver";
  GamingDevice device{path,L"HID\\RECEIVER",L"USB\\PHYSICAL"};int calls=0;std::vector<std::wstring> hidden;
  const auto execute=[&](const std::vector<std::wstring>& args)->CommandResult{
   auto op=args.at(0);
   if(op==L"--app-list")return {0,"",""};
   if(op==L"--dev-list")return {0,hidden.empty()?"":"--dev-hide \"HID\\RECEIVER\"\n",""};
   if(op==L"--cloak-state")return {0,"--cloak-off",""};
   if(op==L"--inv-state")return {0,"--inv-off",""};
   if(op==L"--dev-gaming")return {0,"[]",""};
   if(op==L"--dev-hide"){check(args.at(1)==device.device_instance_path,"must hide exact HID collection, not parent");hidden.push_back(args.at(1));return {0,"",""};}
   if(op==L"--dev-unhide"){check(args.at(1)==device.device_instance_path,"restore exact entry");hidden.clear();return {0,"",""};}
   throw std::runtime_error("unexpected command");
  };
  HidHideHost host({},execute,[&](const std::wstring& selected)->std::optional<GamingDevice>{++calls;return selected==path?std::optional{device}:std::nullopt;});
  HidHideStatus status{};PhysicalInputIdentity input{path};
  check(host.match_selected_device(input,status).status==MatchStatus::Matched,"vendor collection omitted by gaming filter");
  check(host.assess_configuration(L"C:\\mapper.exe",input).readiness==ConfigurationReadiness::NeedsConsent,"assessment accepts exact physical identity");
  input.expected_instance=L"HID\\CHANGED";check(host.match_selected_device(input,status).status==MatchStatus::InvalidInput,"changed instance rejected");input.expected_instance.clear();
  status.gaming_devices={device,device};const auto before=calls;check(host.match_selected_device(input,status).status==MatchStatus::Ambiguous&&calls==before,"ambiguous enumeration cannot use fallback");
  status.gaming_devices.clear();device.base_container_device_instance_path=L"ROOT\\VIRTUAL";check(host.match_selected_device(input,status).status==MatchStatus::InvalidInput,"virtual rejected");device.base_container_device_instance_path=L"USB\\PHYSICAL";
  check(host.match_selected_device({L"\\\\?\\hid#missing"},status).status==MatchStatus::NoMatch,"missing interface rejected");
  input.expected_instance=device.device_instance_path;check(host.ensure_physical_device_hidden(input).success,"fake mutation postcondition");check(host.restore_owned().success&&hidden.empty(),"owned entry restored");
  std::cout<<"PASS exact vendor HID identity, readiness, instance pin, ambiguity, virtual/missing rejection, owned restore (fake executor)\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
