// Copyright (c) 2026 SHUxBUTTERFLY
// SPDX-License-Identifier: MIT
// These fixtures never invoke a FreeHid encoder or private protocol parser.
#include "input/hid_report_decoder.h"
#include <iostream>
#include <stdexcept>
using namespace mapper::input;
namespace {
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
using Bytes=std::vector<std::uint8_t>;
void usages_and_arrays() {
    // Mixed singleton/range/singleton must retain declaration order.
    const Bytes d{5,1,9,5,0xa1,1,5,9,9,7,0x19,1,0x29,2,9,8,
        0x15,0,0x25,1,0x75,1,0x95,4,0x81,2,0x75,4,0x95,1,0x81,3,0xc0};
    HidReportDecoder h;check(h.configure(d),"mixed usage declaration");
    const auto& fields=h.description()->fields;
    check(fields.size()==4&&fields[0].usage==7&&fields[1].usage==1&&fields[2].usage==2&&fields[3].usage==8,"mixed usage order");
    check(h.decode(Bytes{5},1,1)&&h.frame().buttons[6]&&h.frame().buttons[1]&&!h.frame().buttons[0],"mixed bitmap values");
    // Extended usage range overrides a different global page. Array selectors
    // index a nonzero Logical Minimum rather than being usage numbers.
    const Bytes array{5,1,9,5,0xa1,1,0x1b,3,0,9,0,0x2b,5,0,9,0,
        0x15,10,0x25,12,0x75,8,0x95,2,0x81,0x40,0xc0};
    check(h.configure(array)&&h.decode(Bytes{10,12},2,2),"extended array decode");
    check(h.frame().buttons[2]&&h.frame().buttons[4]&&!h.frame().buttons[3],"array logical-to-usage lookup");
    check(h.decode(Bytes{255,11},3,3)&&!h.frame().buttons[2]&&h.frame().buttons[3]&&!h.frame().buttons[4],"array null/release");
    // The preferred alias names one control, not another slot in the report.
    const Bytes aliases{5,1,9,5,0xa1,1,0xa9,1,9,0x30,9,0x33,0xa9,0,
        9,0x31,0x15,0,0x25,100,0x75,8,0x95,2,0x81,2,0xc0};
    check(h.configure(aliases)&&h.description()->fields[0].usage==0x30&&h.description()->fields[1].usage==0x31,"delimiter preferred usage");
    // Short local Usage inherits the page at Main; 32-bit Usage overrides it.
    const Bytes page{5,1,9,5,0xa1,1,9,1,5,9,0x15,0,0x25,1,0x75,8,0x95,1,0x81,2,
        0x0b,0x30,0,1,0,0x25,100,0x81,2,0xc0};
    check(h.configure(page)&&h.description()->fields[0].usage_page==9&&h.description()->fields[1].usage_page==1,"local/extended usage pages");
}
void widths_and_padding() {
    // Vary width independently of range, including a bit offset and >32-bit
    // fields. Values are packed here, not by the production translation code.
    for(unsigned width=2;width<=64;++width) {
        Bytes d{5,1,9,8,0xa1,1,0x75,3,0x95,1,0x81,3,
            9,0x30,0x15,0xff,0x25,1,0x75,std::uint8_t(width),0x81,2,0xc0};
        HidReportDecoder h;check(h.configure(d),"scalar width declaration");
        Bytes r((width+3+7)/8);
        for(unsigned bit=0;bit<width;++bit)r[(bit+3)/8]|=1U<<((bit+3)%8);
        check(h.decode(r,1,1)&&h.frame().hid_report_fields[0].logical_value==-1&&h.frame().axes[0]==-32768,"signed unaligned wide field");
    }
    const Bytes padded{5,1,9,5,0xa1,1,0x75,128,0x95,1,0x81,3,
        5,9,9,1,0x15,0,0x25,1,0x75,1,0x81,2,0xc0};
    HidReportDecoder h;Bytes report(17);report[16]=1;
    check(h.configure(padded)&&h.decode(report,1,1)&&h.frame().buttons[0],"large constant padding");
    const Bytes null_button{5,1,9,5,0xa1,1,5,9,9,1,0x15,0,0x25,1,0x75,8,0x95,1,0x81,0x42,0xc0};
    check(h.configure(null_button)&&h.decode(Bytes{255},2,2)&&!h.frame().buttons[0]&&!h.frame().hid_report_fields[0].valid,"null button is not a press");
}
void reports_and_state() {
    // Feature/Output offsets must not advance Input offsets. Globals survive
    // Main items; Push/Pop restores Report ID, units, size and range.
    const Bytes d{5,1,9,5,0xa1,1,0x85,1,5,9,9,1,0x15,0,0x25,1,0x75,8,0x95,1,0x81,2,
        0xa4,0x85,2,5,1,9,0x30,0x25,100,0x91,2,9,0x30,0xb1,2,9,0x30,0x81,2,0xb4,
        9,2,0x81,2,0xc0};
    HidReportDecoder h;check(h.configure(d),"report/global state");
    check(h.decode(Bytes{1,1,0},1,1)&&h.frame().buttons[0],"report one");
    check(h.decode(Bytes{2,100},2,2)&&h.frame().buttons[0]&&h.frame().axes[0]==32767,"independent report two");
    check(h.decode(Bytes{1,0,1},3,3)&&!h.frame().buttons[0]&&h.frame().buttons[1]&&h.frame().axes[0]==32767,"report release and preserved axis");
    const auto description=*h.description();
    HidReportDecoder via_fields;check(via_fields.configure(description)&&via_fields.decode(Bytes{2,50},4,4),"description API also configures byte decoder");
    check(!h.configure(Bytes{0xa1})&&h.decode(Bytes{1,1,0},5,5)&&h.frame().buttons[0],"failed configuration preserves prior descriptor");
}
void sensor_expressions() {
    // Same physical angular velocity expressed four ways, two sensor samples
    // per report with no timestamps. Their ordinals must survive unchanged.
    struct Variant {std::uint32_t unit;std::int8_t exponent;int maximum,physical,value;double expected;};
    const Variant variants[]{
        {0xf014,0,1000,0,90,std::numbers::pi/2}, // degrees/s
        {0xf012,-3,10000,0,1571,1.571},          // milliradians/s
        {0,0,1000,0,90,std::numbers::pi/2},       // standard Usage default
        {0xf014,0,1000,180,500,std::numbers::pi/2}}; // implicit Physical Min=0
    for(auto v:variants) {
        Bytes d{5,0x20,9,0x76,0xa1,1,0x15,0,0x26,std::uint8_t(v.maximum),std::uint8_t(v.maximum>>8),
            0x75,16,0x95,2,0x55,std::uint8_t(v.exponent&15),0x67,std::uint8_t(v.unit),std::uint8_t(v.unit>>8),0,0};
        if(v.physical)d.insert(d.end(),{0x46,std::uint8_t(v.physical),std::uint8_t(v.physical>>8)});
        for(unsigned usage=0x57;usage<=0x59;++usage)d.insert(d.end(),{0x0a,std::uint8_t(usage),4,0x81,2});
        d.push_back(0xc0);Bytes report;
        for(unsigned n=0;n<6;++n)report.insert(report.end(),{std::uint8_t(v.value),std::uint8_t(v.value>>8)});
        HidReportDecoder h;check(h.configure(d)&&h.decode(report,123,1),"sensor standard expression");
        auto r=normalize_hid_sensors(h.frame());
        check(r.size()==2&&r[0].sample_ordinal==0&&r[1].sample_ordinal==1&&std::abs(r[0].si[0]-v.expected)<1e-5&&std::abs(r[1].si[2]-v.expected)<1e-5,"sensor units and repeated fields");
        check(h.frame().hid_sensor_sample_times.empty(),"no fabricated device timestamp");
    }
}
}
int main(){try{usages_and_arrays();widths_and_padding();reports_and_state();sensor_expressions();
    std::cout<<"Independent HID descriptor conformance: usages, arrays, aliases, widths 2-64, padding, reports, globals, units, batches passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
