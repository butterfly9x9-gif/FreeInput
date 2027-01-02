#include "freeinput/runtime.h"
#include "freeinput/sources.h"
#include <cstring>
int main(){
    static_assert(sizeof(fi_frame_v1)==96);
    if(fi_sources_list_v1(nullptr)||fi_sources_open_v1(nullptr,"absent")||
        fi_sources_read_v1(nullptr)||fi_sources_arm_v1(nullptr,FI_REPORTS)||
        fi_sources_poll_v1(nullptr,0,nullptr)!=-1)return 6;
    fi_sources_close_v1(nullptr);
    fi_sources_free_v1(nullptr);
    auto cal=fi_calibration_create_v1();
    if(!cal||fi_sources_calibration_v1(nullptr,cal)||fi_runtime_calibration_v1(nullptr,cal)
       ||fi_sources_recalibrate_v1(nullptr))return 8;
    fi_calibration_free_v1(cal);
    fi_runtime* r=nullptr;
    if(fi_runtime_preview_v1(r))return 5;
    if(fi_runtime_resolve_gravity_v1(r,1)||fi_runtime_recalibrate_v1(r)||fi_runtime_start_v1(r,0)||fi_runtime_pause_v1(r,1)||fi_runtime_stop_v1(r))return 1;
    if(fi_runtime_prepare_v1(nullptr,nullptr)||!std::strlen(fi_runtime_error_v1()))return 2;
    if(!fi_runtime_close_v1(&r)||fi_runtime_close_v1(nullptr))return 3;
    auto capabilities=fi_runtime_environment_v1();
    if(!capabilities||!std::strstr(capabilities,"bridgeAbiRequired"))return 4;
    auto visibility=fi_runtime_visibility_v1(nullptr);
    if(!visibility||!std::strstr(visibility,"state")||!std::strstr(visibility,"recoveryJournal"))return 7;
    return 0;
}
