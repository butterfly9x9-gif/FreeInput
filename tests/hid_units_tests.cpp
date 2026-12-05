#include "contracts/hid_units.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::input;
void expect(const HidInputField& f,std::int64_t value,HidQuantity q,float expected) {
    const auto actual=hid_quantity_si(f,value,q);
    if(!actual || std::abs(*actual-expected)>0.0001f)throw std::runtime_error("HID standard unit conversion mismatch");
}
int main(){try {
    HidInputField f;f.logical_min=-1'000'000'000;f.logical_max=1'000'000'000;
    f.unit=0xE011;expect(f,100,HidQuantity::Acceleration,1);
    f.unit_exponent=-4;expect(f,9'806'650,HidQuantity::Acceleration,9.80665f);
    f.unit=0xE013;f.unit_exponent=0;expect(f,100,HidQuantity::Acceleration,2.54f);
    f.unit=0xF014;expect(f,180,HidQuantity::AngularVelocity,std::numbers::pi_v<float>);
    f.unit=0xF012;f.unit_exponent=-6;expect(f,1'000'000,HidQuantity::AngularVelocity,1);
    f.unit=0x1001;f.unit_exponent=-3;expect(f,1000,HidQuantity::Time,1);
    f.unit.reset();f.unit_exponent=0;expect(f,1,HidQuantity::Acceleration,9.80665f);
    f.logical_min=0;f.logical_max=100;f.physical_min=-180;f.physical_max=180;
    expect(f,100,HidQuantity::AngularVelocity,std::numbers::pi_v<float>);
    f.physical_min=0;f.physical_max=0;expect(f,90,HidQuantity::AngularVelocity,std::numbers::pi_v<float>/2);
    f.unit=0x11;
    if(hid_quantity_si(f,1,HidQuantity::AngularVelocity))throw std::runtime_error("wrong dimension accepted");
    std::cout<<"Independent standard HID physical ranges and units passed\n";
}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
