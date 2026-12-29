#pragma once
#include <cmath>
#include <stdexcept>
namespace mapper::core::gyro_clutch {
enum class Mode { HoldOff, HoldOn, Toggle };
struct Settings {
 Mode mode{Mode::HoldOff}; bool unipolar{}; int direction{1};
 double press{0.5}, release{0.4};
 bool operator==(const Settings&) const = default;
};
inline void validate(const Settings& s) {
 if((s.mode!=Mode::HoldOff&&s.mode!=Mode::HoldOn&&s.mode!=Mode::Toggle)||
    (s.direction!=1&&s.direction!=-1)||!std::isfinite(s.press)||!std::isfinite(s.release)||
    s.release<0||s.press>1||s.release>=s.press)throw std::invalid_argument("invalid gyro clutch thresholds/mode");
}
// One state per physical source instance; no clocks, platform handles or button gesture state.
struct State {
 bool held{}, enabled{true}, valid{};
 void update(const Settings& s,bool available,double value) {
  if(!available){held=false;enabled=true;valid=false;return;}
  const bool next=held?value>s.release:value>=s.press;
  // An already held control on connection/profile reload is not a new toggle edge.
  if(s.mode==Mode::Toggle&&valid&&next&&!held)enabled=!enabled;
  held=next;valid=true;
 }
 bool allows(const Settings& s) const {return valid&&(s.mode==Mode::HoldOff?!held:s.mode==Mode::HoldOn?held:enabled);}
};
}
