#include "input/hid_report_decoder.h"
#include "input/active_contacts.h"
#include <cassert>
#include <iostream>

// Hand-authored standard descriptor: independent of every FreeHid encoder.
int main() {
    using namespace mapper::input;
    const std::vector<std::uint8_t> descriptor{
        0x05,0x20,0x09,0x76,0xa1,0x01, // Sensor, angular velocity
        0x16,0x00,0x80,0x26,0xff,0x7f, // signed 16-bit range
        0x75,0x10,0x95,0x01,0x67,0x14,0xf0,0,0, // degrees/s
        0x0a,0x57,0x04,0x81,0x02,
        0x0a,0x58,0x04,0x81,0x02,
        0x0a,0x59,0x04,0x81,0x02,
        0x15,0,0x26,0xfe,0xff,0x55,0x0d, // ms, Null 65535
        0x67,0x01,0x10,0,0,0x0a,0x29,0x05,0x81,0x42,0xc0};
    HidReportDecoder decoder;
    auto check=[](bool ok){if(!ok)throw std::runtime_error("standard HID decoder check failed");};
    check(decoder.configure(descriptor));
    check(decoder.decode(std::vector<std::uint8_t>{90,0,0,0,0,0,0xfc,0xff},1'000'000'000,1));
    const auto readings=normalize_hid_sensors(decoder.frame());
    check(readings.size()==1 && std::abs(readings[0].si[0]-std::numbers::pi/2)<1e-6);
    check(readings[0].measurement_time && readings[0].measurement_time->timestamp_ns==0);
    check(decoder.frame().capabilities.gyro && !decoder.frame().capabilities.accel);
    // Declared modulus is 65535: 65532 -> 2 is a five-millisecond wrap.
    check(decoder.decode(std::vector<std::uint8_t>{90,0,0,0,0,0,2,0},1'008'000'000,2));
    check(decoder.frame().hid_sensor_sample_times.at(0).measurement_time->timestamp_ns==5'000'000);
    check(decoder.decode(std::vector<std::uint8_t>{90,0,0,0,0,0,0xff,0xff},1'016'000'000,3));
    check(decoder.frame().hid_sensor_sample_times.empty()); // Null isn't an invented device clock.
    // Report Count with different Usages declares components, not a time
    // series. Two such Main items remain two independently selectable vectors.
    std::vector<std::uint8_t> vectors{5,0x20,9,0x76,0xa1,1,0x15,0,0x26,0xff,0x7f,
        0x75,16,0x95,3,0x67,0x14,0xf0,0,0};
    for(unsigned i=0;i<2;++i)vectors.insert(vectors.end(),{0x0a,0x57,4,0x0a,0x58,4,0x0a,0x59,4,0x81,2});
    vectors.push_back(0xc0);
    check(decoder.configure(vectors));
    check(decoder.decode(std::vector<std::uint8_t>{1,0,2,0,3,0,4,0,5,0,6,0},10,1));
    const auto independent=normalize_hid_sensors(decoder.frame());
    check(independent.size()==2 && independent[0].sample_ordinal==0 && independent[1].sample_ordinal==0);
    check(independent[0].occurrence==0 && independent[1].occurrence==1 && independent[1].logical[0]==4);
    // Single-contact standard Touch Pad, no Finger collection. Report 1 owns
    // Tip Switch; report 2 owns X/Y with unequal physical coordinate ranges.
    const std::vector<std::uint8_t> pad{
        0x05,0x0d,0x09,0x05,0xa1,1,0x85,1,0x09,0x42,
        0x15,0,0x25,1,0x75,8,0x95,1,0x81,2,
        0x85,2,0x05,1,0x09,0x30,0x26,0xe8,3,0x75,16,0x81,2,
        0x09,0x31,0x26,0xf4,1,0x81,2,0xc0};
    check(decoder.configure(pad));
    check(decoder.decode(std::vector<std::uint8_t>{1,1},1,1));
    check(decoder.frame().touch.size()==1&&decoder.frame().touch[0].active);
    check(decoder.decode(std::vector<std::uint8_t>{2,0xf4,1,0xfa,0},2,2));
    check(decoder.frame().touch[0].active&&std::abs(decoder.frame().touch[0].x-.5)<1e-6&&std::abs(decoder.frame().touch[0].y-.5)<1e-6);
    check(decoder.decode(std::vector<std::uint8_t>{1,0},3,3));
    check(!decoder.frame().touch[0].active&&decoder.frame().touch[0].x==.5);
    check(!decoder.decode(std::vector<std::uint8_t>{2,1},4,4));
    // A report-level Contact Count is not itself a third Finger/contact.
    std::vector<std::uint8_t> multi{5,0x0d,9,5,0xa1,1,0x15,0,0x25,2,0x75,8,0x95,1,9,0x54,0x81,2};
    for(unsigned i=0;i<2;++i)multi.insert(multi.end(),{5,0x0d,9,0x22,0xa1,2,9,0x42,0x25,1,0x81,2,
        5,1,9,0x30,0x25,100,0x81,2,9,0x31,0x81,2,0xc0});
    multi.push_back(0xc0);
    check(decoder.configure(multi));check(decoder.decode(std::vector<std::uint8_t>{2,1,25,75,1,75,25},5,5));
    check(decoder.frame().capabilities.touch_contacts==2&&decoder.frame().touch[0].active&&decoder.frame().touch[1].active);
    check(decoder.frame().touch[0].x==.25f&&decoder.frame().touch[1].y==.25f);
    std::vector<int> ids;
    auto collect=[&](double,double,int id){ids.push_back(id);};
    active_contacts(decoder.frame().touch,collect);
    check(ids.size()==2&&ids[0]!=ids[1]);
    const int remaining=ids[1];
    ids.clear();
    check(decoder.decode(std::vector<std::uint8_t>{1,0,25,75,1,75,25},6,6));
    active_contacts(decoder.frame().touch,collect);
    check(ids.size()==1&&ids[0]==remaining);
    auto native=decoder.frame().touch;
    native[1].has_contact_id=true;
    native[1].contact_id=37;
    ids.clear();
    active_contacts(native,collect);
    check(ids.size()==1&&ids[0]==37);
    std::cout<<"standard descriptor units, timestamps, wrap and null passed\n";
}
