#include "core/gyro/target_mapping.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::core::gyro_motion;
void check(bool ok){if(!ok)throw std::runtime_error("game response check failed");}
int main(){try{
    GameResponse r;for(auto& c:r.curves)c={{.1,0},{.5,1},{1,4}};
    r.curves[2]={{.2,0},{.6,.7},{1,2}};r.curves[3]=r.curves[2];validate(r);
    check(calibrated_stick({0,0},r)==std::array<double,2>{});
    check(std::abs(calibrated_stick({1,0},r)[0]-.5)<1e-12);
    check(std::abs(calibrated_stick({0,-.7},r)[1]+.6)<1e-12);
    auto diagonal=calibrated_stick({1,.7},r);check(std::abs(diagonal[0]-.5)<1e-12&&std::abs(diagonal[1]-.6)<1e-12);
    auto full=calibrated_stick({100,100},r);check(std::hypot(full[0],full[1])<=1.000001);
    r.horizontal_sign=-1;check(calibrated_stick({1,0},r)[0]<0);
    JoystickMapping mapping;mapping.game_response=r;validate(mapping);check(stick({1,0},mapping)[0]==-16384);
    check(stick({NAN,0},mapping)==std::array<std::int32_t,2>{});
    bool rejected=false;r.curves[0][1].radians_per_second=0;try{validate(r);}catch(const std::invalid_argument&){rejected=true;}check(rejected);
    std::cout<<"PASS calibrated target mapping: signs, axis asymmetry, neutral, saturation, invalid models\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
