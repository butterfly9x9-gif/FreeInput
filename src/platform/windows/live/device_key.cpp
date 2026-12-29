#include "platform/windows/live/device_key.h"
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <stdexcept>
#include <climits>

namespace mapper::platform::windows::live {
// Preserve the identifier previously persisted by Orbit. Both enumeration
// and re-opening a source must derive this from the same logical ID bytes.
std::string device_key(std::string_view id){
    UCHAR digest[32];
    if(id.size()>ULONG_MAX||!BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,
        nullptr,0,reinterpret_cast<PUCHAR>(const_cast<char*>(id.data())),
        static_cast<ULONG>(id.size()),digest,sizeof digest)))
        throw std::runtime_error("device identity unavailable");
    constexpr char hex[]="0123456789ABCDEF";
    std::string key="pad-";
    for(int i=0;i<16;++i){
        key+=hex[digest[i]>>4];
        key+=hex[digest[i]&15];
    }
    return key;
}
}
