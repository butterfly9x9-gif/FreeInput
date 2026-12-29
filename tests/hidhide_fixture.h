#pragma once
#include "platform/windows/hidhide/hidhide_host.h"
#include <algorithm>
#include <stdexcept>

// In-memory CLI only. The fixture never starts a process or contacts a driver.
struct HidHideFixture {
  std::vector<std::wstring> hidden{L"HID\\OLD"};bool cloak=false;int writes=0;
  std::wstring app;
  bool fail_cloak=false,fail_release=false;
  static std::string text(const std::wstring& value){
    auto bytes=std::filesystem::path(value).u8string();
    return {bytes.begin(),bytes.end()};
  }
  windows_host::hidhide::CommandResult run(const std::vector<std::wstring>& args){
   const auto& op=args.at(0);
   if(op==L"--app-list")return {0,app.empty()?"":"--app-reg \""+text(app)+"\"\n",""};
   if(op==L"--dev-list"){std::string text;for(const auto& p:hidden)text+="--dev-hide \""+HidHideFixture::text(p)+"\"\n";return {0,text,""};}
   if(op==L"--cloak-state")return {0,cloak?"--cloak-on":"--cloak-off",""};
   if(op==L"--inv-state")return {0,"--inv-off",""};
   if(op==L"--dev-gaming")return {0,"[]",""};
   ++writes;
   if(op==L"--app-reg"){app=args.at(1);return {0,"",""};}
   if(op==L"--app-unreg"&&app==args.at(1)){app.clear();return {0,"",""};}
   if(fail_release&&op==L"--dev-unhide")return {1,"","unable to unhide"};
   if(fail_cloak&&op==L"--cloak-on"){cloak=true;return {1,"","failed after mutation"};}
   if(op==L"--cloak-on"){cloak=true;return {0,"",""};}
   if(op==L"--cloak-off"){cloak=false;return {0,"",""};}
   if(op==L"--dev-hide"){hidden.push_back(args.at(1));return {0,"",""};}
   if(op==L"--dev-unhide"){std::erase(hidden,args.at(1));return {0,"",""};}
   throw std::runtime_error("unexpected cloak consent command");
  }
};
