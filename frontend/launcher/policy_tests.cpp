#include "policy.h"
#include <iostream>
void Check(bool ok){if(!ok)throw std::runtime_error("Launcher policy failed");}
int main(){
 using namespace freeinput::desktop;
 Check(!ParseOption(L"").standard);Check(ParseOption(L"--standard").standard);
 Check(ParseOption(L"--previous").previous);Check(ParseOption(L"--previous-standard").standard);
 bool rejected=false;try{ParseOption(L"--exe=elsewhere");}catch(...){rejected=true;}Check(rejected);
 for(auto v:{L"",L"..",L"../old",L"..\\old",L"C:\\temp",L"a/b",L"a:b",L"version ",L"v..1"})Check(!ValidVersion(v));
 Check(ValidVersion(L"0.3.1-preview-a15f"));
 Check(HostPath(L"C:/Program Files/FreeInput",true,L"0.3.1")==std::filesystem::path(L"C:/Program Files/FreeInput/versions/0.3.1/Mapper.Frontend.exe"));
 Check(HostPath(L"C:/portable",false,L"")==std::filesystem::path(L"C:/portable/Mapper.Frontend.exe"));
 std::cout<<"LAUNCHER_POLICY_PASS\n";
}
