#include "input/translator_catalog.h"
#include "input/protocols/ps4.h"
#include "input/protocols/ps5_dse.h"
#include "input/protocols/sdl_reports.h"
#include "input/protocols/switch_pro.h"
#include "input/protocols/switch2.h"
#include "input/protocols/flydigi.h"
#include "input/protocols/gamesir.h"
#include "input/protocols/xbox_bluetooth.h"
#include "input/protocols/xbox360_usb.h"
#include "input/protocols/xbox360_wireless.h"
#include "input/protocols/xbox_gip_usb.h"

namespace mapper::input {
TranslatorCatalog::TranslatorCatalog() {
    using namespace protocols;
    drivers_.push_back(std::make_unique<Ps4Driver>());
    drivers_.push_back(std::make_unique<Ps5DseDriver>());
    drivers_.push_back(std::make_unique<Ps5WiredDriver>());
    drivers_.push_back(std::make_unique<Ps5BluetoothDriver>());
    drivers_.push_back(std::make_unique<Ps5BluetoothDriver>(true));
    drivers_.push_back(std::make_unique<SdlReportDriver>(SdlReportFamily::Luna));
    drivers_.push_back(std::make_unique<SdlReportDriver>(SdlReportFamily::Stadia));
    drivers_.push_back(std::make_unique<SwitchProDriver>());
    for(auto kind:{SwitchController::Pro,SwitchController::JoyConLeft,SwitchController::JoyConRight})
        drivers_.push_back(std::make_unique<SwitchBluetoothDriver>(kind));
    drivers_.push_back(std::make_unique<SwitchGripDriver>());
    drivers_.push_back(std::make_unique<Switch2UsbDriver>());
    drivers_.push_back(std::make_unique<FlydigiDriver>());
    drivers_.push_back(std::make_unique<GameSirDriver>());
    drivers_.push_back(std::make_unique<XboxBluetoothDriver>());
    drivers_.push_back(std::make_unique<Xbox360UsbDriver>());
    drivers_.push_back(std::make_unique<Xbox360WirelessDriver>());
    drivers_.push_back(std::make_unique<XboxGipUsbDriver>());
}
TranslatorCatalog::~TranslatorCatalog() = default;
void TranslatorCatalog::register_with(ProtocolRegistry& registry) const {
    for(const auto& driver:drivers_)registry.add(*driver);
}
}
