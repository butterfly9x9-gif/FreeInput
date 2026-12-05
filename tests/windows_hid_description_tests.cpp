#include "platform/windows/input/hidp_description.h"
#include "platform/windows/hid_field_values.h"
#include "input/generic_hid.h"
#include "input/hid_report_decoder.h"
#include <array>
#include <iostream>
#include <stdexcept>
using namespace mapper;
namespace win=platform::windows;
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static unsigned array_calls{};
static bool array_failure{};
NTSTATUS __stdcall fake_data(HIDP_REPORT_TYPE,PHIDP_DATA data,PULONG count,PHIDP_PREPARSED_DATA,PCHAR,ULONG){
    check(*count>=2,"data capacity");data[0]={};data[0].DataIndex=0;data[0].On=TRUE;
    data[1]={};data[1].DataIndex=1;data[1].RawValue=0xffffffff;*count=2;return HIDP_STATUS_SUCCESS;
}
NTSTATUS __stdcall fake_array(HIDP_REPORT_TYPE,USAGE page,USHORT collection,USAGE usage,PCHAR buffer,USHORT size,PHIDP_PREPARSED_DATA,PCHAR,ULONG){
    ++array_calls;
    if(array_failure)return HIDP_STATUS_INVALID_REPORT_LENGTH;
    check(page==0x20&&collection==2&&usage>=0x457&&usage<=0x459&&size==5,"array metadata");
    // Three signed 12-bit samples: -1, 256, -2048; unaligned in 5 bytes.
    const std::array<unsigned,3> raw{0xfff,0x100,0x800};
    std::fill(buffer,buffer+size,0);
    for(unsigned n=0;n<3;++n)for(unsigned bit=0;bit<12;++bit)if(raw[n]&(1u<<bit))buffer[(n*12+bit)/8]|=char(1u<<((n*12+bit)%8));
    return HIDP_STATUS_SUCCESS;
}
struct Values:input::HidFieldValueSource {
    HIDP_CAPS caps{};
    bool extract(std::span<const std::uint8_t> r,const input::HidInputDescription& d,std::vector<input::HidFieldValue>& out)override{
        return win::extract_hidp_values(nullptr,caps,r,d,out,{fake_data,fake_array});
    }
};
int main(){try{
    HIDP_CAPS caps{};caps.InputReportByteLength=32;caps.NumberInputButtonCaps=2;
    caps.NumberInputValueCaps=4;caps.NumberInputDataIndices=5;
    std::array<HIDP_LINK_COLLECTION_NODE,3> nodes{};
    nodes[0].LinkUsagePage=1;nodes[0].LinkUsage=5;nodes[0].CollectionType=1;
    nodes[1].LinkUsagePage=0x20;nodes[1].LinkUsage=0x74;nodes[1].IsAlias=TRUE;
    nodes[2].LinkUsagePage=0x20;nodes[2].LinkUsage=0x76;nodes[2].CollectionType=1;
    std::array<HIDP_BUTTON_CAPS,2> buttons{};
    for(auto& b:buttons){b.UsagePage=9;b.NotRange.Usage=1;b.BitField=0;b.IsAbsolute=TRUE;b.ReportID=1;b.ReportCount=1;}
    buttons[0].UsagePage=0xff00;buttons[0].IsAlias=TRUE;
    std::array<HIDP_VALUE_CAPS,4> values{};
    auto& axis=values[0];axis.UsagePage=1;axis.NotRange.Usage=0x30;axis.NotRange.DataIndex=1;
    axis.BitSize=32;axis.ReportCount=1;axis.BitField=2;axis.IsAbsolute=TRUE;axis.ReportID=1;
    axis.LogicalMax=-1; // unsigned 32-bit maximum, not an invalid negative maximum
    for(unsigned n=1;n<4;++n){auto& v=values[n];v.UsagePage=0x20;v.NotRange.Usage=0x456+n;
        v.NotRange.DataIndex=1+n;v.LinkCollection=2;v.BitSize=12;v.ReportCount=3;v.BitField=2;v.IsAbsolute=TRUE;
        v.LogicalMin=-2048;v.LogicalMax=2047;v.ReportID=1;v.Units=0xf014;v.UnitsExp=0;}
    input::HidInputDescription d;
    check(win::input::convert_hidp_input_description(caps,buttons,values,d,nullptr,nodes),"convert native standard capabilities");
    check(d.fields[0].variable&&d.buttons==1&&d.axes==1&&d.fields.size()==11&&d.fields[1].logical_max==4294967295LL,"preferred aliases and unsigned maximum");
    check(d.fields[2].value_array&&d.fields[4].array_slot==2&&d.collections[1].usage==0x76,"array fields and preferred collection");
    Values source;source.caps=caps;
    std::array<std::uint8_t,32> report{};report[0]=1;
    std::vector<input::HidFieldValue> out;
    check(source.extract(report,d,out)&&out.size()==11&&array_calls==3,"extract every array once");
    check(out[1].logical_value==4294967295LL&&out[2].logical_value==-1&&out[3].logical_value==256&&out[4].logical_value==-2048,"unsigned scalar and unaligned signed samples");
    input::ProtocolCandidate candidate;candidate.hid_description=&d;candidate.hid_values=&source;
    input::GenericHidDriver driver;auto device=driver.create(candidate);check(bool(device),"native generic device without translator");
    input::UnifiedPhysicalInputFrame frame;check(device->consume({report,1000,1},frame),"generic native values decoded");
    input::HidReportDecoder decoder;check(decoder.configure(d)&&decoder.accept_fields(frame),"standard normalization");
    auto sensors=normalize_hid_sensors(decoder.frame());
    check(sensors.size()==3&&sensors[0].logical[0]==-1&&sensors[1].logical[1]==256&&sensors[2].logical[2]==-2048,"three native samples survive with ordinals");
    check(decoder.frame().hid_sensor_sample_times.empty(),"no invented timestamps");
    array_failure=true;check(!source.extract(report,d,out)&&out.empty(),"API failure never publishes partial data");array_failure=false;
    nodes[2].Parent=2;check(!win::input::convert_hidp_input_description(caps,buttons,values,d,nullptr,nodes),"collection cycles rejected");
    std::cout<<"Windows standard HID: native aliases, unsigned range, value arrays, sample ordinals, failure atomicity passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
