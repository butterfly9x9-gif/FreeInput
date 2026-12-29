#pragma once
#include "app/live/ports.h"
#include "core/behavior/routes.h"

namespace mapper::app::live {
// Own only committed desktop edges and successfully opened slots. Release
// does not depend on reconstructing the last frame of an interrupted step.
class Delivery {
    struct DeviceState {
        out::Pad pad;
        bool open{},neutral{};
    };
    Writer& writer_;
    Statistics& stats_;
    const out::Targets targets_;
    std::vector<unsigned char> held_;
    std::vector<DeviceState> devices_;
    void flush(int);
    void write(size_t,bool,int=0,int=0,int=0);
public:
    Delivery(Writer&,Statistics&,const std::vector<std::string>&);
    void authorize(Authorization)const;
    void open(bool maintenance);
    void send(std::span<const core::behavior::Change>,out::Stamp);
    bool release(bool closing)noexcept;
    bool ordered()const;
};
}
