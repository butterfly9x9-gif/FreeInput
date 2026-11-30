#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <hidsdi.h>
#include <setupapi.h>

#include <array>
#include <algorithm>
#include <stdexcept>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

std::vector<std::wstring> dse_paths()
{
    GUID guid{};
    HidD_GetHidGuid(&guid);
    HDEVINFO devices = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (devices == INVALID_HANDLE_VALUE) return {};
    std::vector<std::wstring> result;
    for (DWORD index = 0;; ++index) {
        SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
        if (!SetupDiEnumDeviceInterfaces(devices, nullptr, &guid, index, &iface)) {
            if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
            continue;
        }
        DWORD bytes = 0;
        SetupDiGetDeviceInterfaceDetailW(devices, &iface, nullptr, 0, &bytes, nullptr);
        if (!bytes) continue;
        std::vector<std::uint8_t> storage(bytes);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailW(devices, &iface, detail, bytes, nullptr, nullptr))
            continue;
        HANDLE file = CreateFileW(detail->DevicePath, 0,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES attributes{sizeof(attributes)};
        const bool match = HidD_GetAttributes(file, &attributes) &&
            attributes.VendorID == 0x054c && attributes.ProductID == 0x0df2;
        CloseHandle(file);
        if (match) result.emplace_back(detail->DevicePath);
    }
    SetupDiDestroyDeviceInfoList(devices);
    return result;
}

}
struct Field { unsigned short page, usage; int kind,value; float normalized; };
int wmain(int argc,wchar_t** argv) {
 if(argc!=2)return 2;
 auto before=dse_paths(); auto dll=LoadLibraryW(argv[1]);if(!dll)return 3;
 auto open=(int(*)(int,const char*,const char*,int))GetProcAddress(dll,"mapper_hm203_open");
 auto send=(int(*)(int,const Field*,int,const void*,int,int))GetProcAddress(dll,"mapper_hm203_submit");
 auto close=(int(*)(int))GetProcAddress(dll,"mapper_hm203_close");
 if(!open||!send||!close||open(0,"dualsense-edge",nullptr,1)!=0)return 4;
 HANDLE h=INVALID_HANDLE_VALUE;int result=0;
 try {
  for(int n=0;n<50 && h==INVALID_HANDLE_VALUE;n++) {
   for(auto& p:dse_paths()) if(std::find(before.begin(),before.end(),p)==before.end()) {
    h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);break;
   }
   if(h==INVALID_HANDLE_VALUE)std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  if(h==INVALID_HANDLE_VALUE)throw std::runtime_error("new virtual DSE not found");
  for(auto [left,right]:std::vector<std::pair<int,int>>{{0,0},{1,0},{64,0},{255,0},{0,0},{0,1},{0,128},{0,255},{255,255},{0,0}}) {
   Field f[]={{1,0x33,2,left,left/255.f},{1,0x34,2,right,right/255.f}};
   if(send(0,f,2,nullptr,0,0))throw std::runtime_error("production submit failed");
   bool seen=false;auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
   while(std::chrono::steady_clock::now()<deadline) {
    std::array<unsigned char,64> b{};OVERLAPPED ov{};ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);DWORD got=0;
    bool ok=ReadFile(h,b.data(),64,&got,&ov)!=0;
    if(!ok && GetLastError()==ERROR_IO_PENDING) {
     if(WaitForSingleObject(ov.hEvent,100)==WAIT_OBJECT_0)ok=GetOverlappedResult(h,&ov,&got,FALSE)!=0;
     else {CancelIoEx(h,&ov);GetOverlappedResult(h,&ov,&got,TRUE);}
    }
    CloseHandle(ov.hEvent);
    unsigned expected=(left>0?4:0)|(right>0?8:0);
    if(ok && got==64 && b[0]==1 && b[5]==left && b[6]==right && (b[9]&12)==expected) {
     std::cout<<"PASS actual_HID id=1 L="<<int(b[5])<<" R="<<int(b[6])<<" digital="<<int(b[9]&12)<<std::endl;seen=true;break;
    }
   }
   if(!seen)throw std::runtime_error("expected trigger state not observed on HID read");
  }
 }catch(const std::exception& e){std::cerr<<e.what()<<std::endl;result=5;}
 if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);
 if(close(0)!=0)result=6;
 FreeLibrary(dll);return result;
}
