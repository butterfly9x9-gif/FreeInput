#pragma once
#include "core/behavior/source.h"
#include "core/behavior/condition.h"

namespace mapper::core::behavior {
struct ConditionSource {
    enum class Signal { Travel, Contact, Reports, Enabled, CursorVisible, CursorHidden };
    Signal signal{};
    bool cursor()const{return signal==Signal::CursorVisible||signal==Signal::CursorHidden;}
    Source source;
    Condition rule;
    double low{.2},high{1};
    int sign{},sector{-1};
    bool inside(const Observation& f,bool held)const{
        if(signal==Signal::Contact)return !f.fingers.empty();
        const auto v=source.pair(f);
        const double amount=sign?sign*source.scalar(f):std::min(1.,v.length());
        const double margin=held?.03:0;
        if(amount<std::max(.005,low-margin)||amount>high+margin)return false;
        return sector<0||int((v.bearing()+22.5)/45)%8==sector;
    }
};
}
