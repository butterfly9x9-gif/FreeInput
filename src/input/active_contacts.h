#pragma once
#include "contracts/physical_frame.h"

namespace mapper::input {
// A HID collection without Contact ID retains the same identity when a
// preceding slot lifts. Do this before projecting down to active points.
template<typename Visit>
void active_contacts(std::span<const TouchContact> slots,Visit visit){
    for(std::size_t i=0;i<slots.size();++i){
        const auto& t=slots[i];
        if(!t.active)continue;
        int id=t.has_contact_id?int(t.contact_id):-1-int(i);
        visit(t.x,t.y,id);
    }
}
}
