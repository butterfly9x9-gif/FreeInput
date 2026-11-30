// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#include "input/standard_hid_output.h"
#include "input/generic_hid.h"
#include <iostream>

int main() {
    using namespace mapper::input;
    // Synthetic basic input, deliberately unrelated to any user's device.
    // A real private protocol feeds the same API from DeviceRuntime.
    UnifiedPhysicalInputFrame source{};
    source.valid=true;
    source.capabilities.button_count=2;
    source.capabilities.axis_count=2;
    source.buttons={true,false};
    source.axes={8192,-16384}; // numbered basic axes use signed 16-bit values
    source.timestamp_ns=1'000'000;
    source.sequence=1;
    std::string error;
    auto encoder=StandardHidOutput::create(source,&error);
    if(!encoder){std::cerr<<error;return 1;}
    StandardHidInput report;
    if(!encoder->encode(source,report,&error)){std::cerr<<error;return 2;}
    GenericHidLayout parser;
    const char* parse_error{};
    if(!GenericHidLayout::parse(*report.report_descriptor,parser,&parse_error))return 3;
    UnifiedPhysicalInputFrame decoded{};
    decoded.buttons.resize(parser.description().buttons);
    decoded.axes.resize(parser.description().axes);
    decoded.hats.resize(parser.description().hats);
    if(!parser.decode(report.input_report,decoded,source.timestamp_ns,source.sequence))return 4;
    if(decoded.buttons.size()!=2||!decoded.buttons[0]||decoded.buttons[1]||
       decoded.axes.size()!=2||decoded.axes[0]!=8192||decoded.axes[1]!=-16384)return 5;
    std::cout<<"Standard HID roundtrip: "<<decoded.buttons.size()<<" buttons, "
             <<decoded.axes.size()<<" axes; no platform or mapping engine\n";
}
