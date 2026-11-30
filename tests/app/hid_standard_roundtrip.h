#pragma once

// Offline-only HID 1.11 witness. The encoder below is independent of the
// production GenericHidLayout descriptor/report parser used as its decoder.
// It proves that a COMPLETE logical report's declared integer Input items can
// be carried by ordinary HID items; it does not encode host timing or the
// protocol's engineering-value companions.
#include "input/generic_hid.h"
#include "input/standard_hid_output.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace mapper::app::test {
inline void hid_standard_roundtrip(const input::UnifiedPhysicalInputFrame& source) {
    if (!source.hid_description) throw std::runtime_error("missing logical HID description");
    // Exercise the actual portable production encoder, not only this older
    // fixture witness. A second parser reads its descriptor and report.
    std::string standard_error;
    auto standard=input::StandardHidOutput::create(source,&standard_error);
    if(!standard)throw std::runtime_error("production HID declaration: "+standard_error);
    input::StandardHidInput standard_report;
    if(!standard->encode(source,standard_report,&standard_error))
        throw std::runtime_error("production HID Input Report: "+standard_error);
    input::GenericHidLayout standard_decoder;
    const char* standard_parse_error{};
    if(!input::GenericHidLayout::parse(*standard_report.report_descriptor,
                                      standard_decoder,&standard_parse_error))
        throw std::runtime_error(standard_parse_error?standard_parse_error:
                                 "production HID descriptor rejected");
    input::UnifiedPhysicalInputFrame standard_decoded;
    standard_decoded.buttons.resize(standard_decoder.description().buttons);
    standard_decoded.axes.resize(standard_decoder.description().axes);
    standard_decoded.hats.resize(standard_decoder.description().hats);
    if(!standard_decoder.decode(standard_report.input_report,standard_decoded,
                                source.timestamp_ns,source.sequence))
        throw std::runtime_error("production HID report rejected");
    const auto& declared=*source.hid_description;
    std::vector<std::uint8_t> descriptor, report;
    struct Expected { std::size_t source_index; std::uint16_t collection; std::int64_t value; };
    std::vector<Expected> expected;
    auto item=[&](std::uint8_t prefix,std::uint32_t value,unsigned bytes) {
        descriptor.push_back(prefix);
        for(unsigned i=0;i<bytes;++i)descriptor.push_back(static_cast<std::uint8_t>(value>>(8*i)));
    };
    // A synthetic HID report has one explicit Report ID, not the private
    // device's wire layout. For this witness all current fields share it.
    if(source.hid_report_fields.empty())throw std::runtime_error("empty HID witness");
    const auto report_id=source.hid_report_fields.front().report_id;
    if(report_id==0)throw std::runtime_error("witness requires numbered report");
    item(0x85,report_id,1);report.push_back(report_id);
    std::size_t bit_cursor{};
    auto append_bits=[&](std::int64_t value,unsigned bits) {
        const std::size_t end=bit_cursor+bits;
        report.resize(1+(end+7)/8);
        const auto raw=static_cast<std::uint64_t>(value);
        for(unsigned i=0;i<bits;++i)
            if((raw>>i)&1U)report[1+(bit_cursor+i)/8]|=std::uint8_t{1}<<((bit_cursor+i)%8);
        bit_cursor=end;
    };
    auto add_field=[&](const input::HidInputField& field,std::uint16_t collection,
                       std::size_t index) {
        if(field.report_id!=report_id || field.bit_size==0 || field.bit_size>32)
            throw std::runtime_error("inconsistent logical HID field");
        // HID Globals persist across Main items. Isolate optional unit and
        // physical-range declarations so absence on the next field stays absent.
        descriptor.push_back(0xa4); // Global Push
        item(0x06,field.usage_page,2);item(0x0a,field.usage,2);
        item(0x17,static_cast<std::uint32_t>(field.logical_min),4);
        item(0x27,static_cast<std::uint32_t>(field.logical_max),4);
        if(field.physical_min)item(0x37,static_cast<std::uint32_t>(*field.physical_min),4);
        if(field.physical_max)item(0x47,static_cast<std::uint32_t>(*field.physical_max),4);
        if(field.unit_exponent)item(0x55,static_cast<std::uint8_t>(*field.unit_exponent)&15U,1);
        if(field.unit)item(0x67,*field.unit,4);
        item(0x75,field.bit_size,1);item(0x95,field.report_count,1);
        item(0x81,2U|(field.relative?4U:0U)|(field.has_null?0x40U:0U),1);
        for(unsigned ordinal=0;ordinal<field.report_count;++ordinal) {
            const auto found=std::find_if(source.hid_report_fields.begin(),source.hid_report_fields.end(),
                [&](const auto& v){return v.field_index==index && v.sample_ordinal==ordinal;});
            if(found==source.hid_report_fields.end() ||
               (!found->valid && !field.has_null))
                throw std::runtime_error("logical report has missing/invalid declared HID item index="+
                    std::to_string(index)+" ordinal="+std::to_string(ordinal));
            expected.push_back({index,collection,found->logical_value});
            append_bits(found->logical_value,field.bit_size);
        }
        descriptor.push_back(0xb4); // Global Pop
    };
    const auto visit=[&](auto&& self,std::uint16_t node)->void {
        const auto& c=declared.collections.at(node);
        item(0x06,c.usage_page,2);item(0x0a,c.usage,2);item(0xa1,c.type,1);
        for(std::size_t i=0;i<declared.fields.size();++i)
            if(declared.fields[i].link_collection==node)add_field(declared.fields[i],node,i);
        for(std::size_t i=0;i<declared.collections.size();++i)
            if(declared.collections[i].parent==node)self(self,static_cast<std::uint16_t>(i));
        descriptor.push_back(0xc0);
    };
    for(std::size_t i=0;i<declared.collections.size();++i)
        if(declared.collections[i].parent==UINT16_MAX)visit(visit,static_cast<std::uint16_t>(i));
    // Optional artifacts for a genuinely independent descriptor/report parser.
    // This runs only in fixtures; production never serializes HID again.
    if(const char* directory=std::getenv("MAPPER_HID_WITNESS_DIR")) {
        static unsigned witness_index{};
        const char* prefix=std::getenv("MAPPER_HID_WITNESS_PREFIX");
        const auto stem=std::string(directory)+"/"+(prefix?prefix:"hid")+"-"+
                        std::to_string(++witness_index);
        std::ofstream descriptor_file(stem+".descriptor",std::ios::binary);
        std::ofstream report_file(stem+".report",std::ios::binary);
        if(!descriptor_file || !report_file)throw std::runtime_error("cannot write HID witness");
        descriptor_file.write(reinterpret_cast<const char*>(descriptor.data()),
                              static_cast<std::streamsize>(descriptor.size()));
        report_file.write(reinterpret_cast<const char*>(report.data()),
                          static_cast<std::streamsize>(report.size()));
        std::ofstream expected_file(stem+".expected");
        for(const auto& item:expected) {
            const auto& f=declared.fields[item.source_index];
            auto root=item.collection;
            while(declared.collections[root].parent!=UINT16_MAX)
                root=declared.collections[root].parent;
            const auto& application=declared.collections[root];
            expected_file << f.usage_page << ' ' << f.usage << ' ' << unsigned(f.report_id)
                          << ' ' << unsigned(f.bit_size) << ' ' << f.logical_min
                          << ' ' << f.logical_max << ' ' << unsigned(f.has_null)
                          << ' ' << unsigned(f.relative) << ' ' << item.value
                          << ' ' << f.unit.value_or(0) << ' ' << int(f.unit_exponent.value_or(0))
                          << ' ' << f.physical_min.value_or(0) << ' ' << f.physical_max.value_or(0)
                          << ' ' << unsigned(f.variable) << ' ' << application.usage_page
                          << ' ' << application.usage << '\n';
        }
        if(!descriptor_file || !report_file || !expected_file)
            throw std::runtime_error("incomplete HID witness");
        // Validate the production bytes with the same external parser. The
        // older witness above remains an independent layout oracle.
        const auto production_stem=stem+"-production";
        std::ofstream production_descriptor(production_stem+".descriptor",std::ios::binary);
        std::ofstream production_report(production_stem+".report",std::ios::binary);
        std::ofstream production_expected(production_stem+".expected");
        production_descriptor.write(reinterpret_cast<const char*>(standard_report.report_descriptor->data()),
                                    static_cast<std::streamsize>(standard_report.report_descriptor->size()));
        production_report.write(reinterpret_cast<const char*>(standard_report.input_report.data()),
                                static_cast<std::streamsize>(standard_report.input_report.size()));
        bool count_written=false;
        for(const auto& item:expected) {
            const auto& f=declared.fields[item.source_index];
            const auto parent=declared.collections[item.collection].parent;
            if(!count_written && declared.origin==input::HidInputDescription::Origin::ProtocolLogical &&
               parent!=UINT16_MAX && declared.collections[item.collection].usage_page==0x0d &&
               declared.collections[item.collection].usage==0x22 &&
               declared.collections[parent].usage_page==0x0d &&
               declared.collections[parent].usage==0x05) {
                const auto fingers=std::count_if(declared.collections.begin(),declared.collections.end(),
                    [&](const auto& c){return c.parent==parent && c.usage_page==0x0d && c.usage==0x22;});
                const auto already=std::any_of(declared.fields.begin(),declared.fields.end(),
                    [&](const auto& field){return field.link_collection==parent &&
                        field.usage_page==0x0d && field.usage==0x54;});
                if(fingers>=2 && fingers<=255 && !already) {
                    const auto active=std::count_if(source.touch.begin(),source.touch.end(),
                        [](const auto& contact){return contact.active;});
                    production_expected << "13 84 " << unsigned(f.report_id) << " 8 0 "
                                        << fingers << " 0 0 " << active
                                        << " 0 0 0 0 1 13 5\n";
                    count_written=true;
                }
            }
            auto root=item.collection;
            while(declared.collections[root].parent!=UINT16_MAX)
                root=declared.collections[root].parent;
            const auto& application=declared.collections[root];
            auto wire_value=item.value;
            if(f.has_null && (wire_value<f.logical_min || wire_value>f.logical_max)) {
                const auto signed_field=f.logical_min<0;
                const auto lower=f.logical_min-1;
                const auto lower_fits=signed_field &&
                    lower>=-(std::int64_t{1}<<(f.bit_size-1));
                wire_value=lower_fits?lower:f.logical_max+1;
            }
            production_expected << f.usage_page << ' ' << f.usage << ' ' << unsigned(f.report_id)
                                << ' ' << unsigned(f.bit_size) << ' ' << f.logical_min
                                << ' ' << f.logical_max << ' ' << unsigned(f.has_null)
                                << ' ' << unsigned(f.relative) << ' ' << wire_value
                                << ' ' << f.unit.value_or(0) << ' ' << int(f.unit_exponent.value_or(0))
                                << ' ' << f.physical_min.value_or(0) << ' ' << f.physical_max.value_or(0)
                                << ' ' << unsigned(f.variable) << ' ' << application.usage_page
                                << ' ' << application.usage << '\n';
        }
        if(!production_descriptor || !production_report || !production_expected)
            throw std::runtime_error("incomplete production HID witness");
    }
    input::GenericHidLayout independent_decoder;const char* error{};
    if(!input::GenericHidLayout::parse(descriptor,independent_decoder,&error))
        throw std::runtime_error(error?error:"independent HID descriptor parse failed");
    const auto parsed=independent_decoder.description();
    if(parsed.fields.size()!=expected.size())throw std::runtime_error("HID field count changed in descriptor roundtrip");
    input::UnifiedPhysicalInputFrame decoded{};
    decoded.buttons.resize(parsed.buttons);decoded.axes.resize(parsed.axes);decoded.hats.resize(parsed.hats);
    if(!independent_decoder.decode(report,decoded,source.timestamp_ns,source.sequence))
        throw std::runtime_error("independent HID report decode failed");
    if(decoded.hid_report_fields.size()!=expected.size())throw std::runtime_error("HID report count changed");
    for(std::size_t i=0;i<expected.size();++i) {
        const auto& field=parsed.fields[i];const auto& value=decoded.hid_report_fields[i];
        const auto& source_field=declared.fields[expected[i].source_index];
        const auto& original=declared.collections[expected[i].collection];
        const auto& roundtrip=parsed.collections.at(field.link_collection);
        if(field.usage_page!=source_field.usage_page || field.usage!=source_field.usage ||
           field.report_id!=source_field.report_id ||
           field.bit_size!=source_field.bit_size || field.report_count!=source_field.report_count ||
           field.logical_min!=source_field.logical_min || field.logical_max!=source_field.logical_max ||
           field.physical_min!=source_field.physical_min || field.physical_max!=source_field.physical_max ||
           field.unit!=source_field.unit || field.unit_exponent!=source_field.unit_exponent ||
           field.variable!=source_field.variable || field.relative!=source_field.relative ||
           field.has_null!=source_field.has_null ||
           value.logical_value!=expected[i].value ||
           original.usage_page!=roundtrip.usage_page || original.usage!=roundtrip.usage ||
           original.type!=roundtrip.type || original.instance!=roundtrip.instance)
            throw std::runtime_error("HID declaration/value/collection changed in roundtrip index="+
                std::to_string(i)+" source-field="+std::to_string(expected[i].source_index)+
                " usage="+std::to_string(field.usage)+" value="+
                std::to_string(value.logical_value)+" expected="+std::to_string(expected[i].value)+
                " range="+std::to_string(field.logical_min)+":"+std::to_string(field.logical_max)+
                " expected-range="+std::to_string(source_field.logical_min)+":"+std::to_string(source_field.logical_max)+
                " physical="+std::to_string(field.physical_min.has_value())+":"+std::to_string(field.physical_max.has_value())+
                " expected-physical="+std::to_string(source_field.physical_min.has_value())+":"+std::to_string(source_field.physical_max.has_value())+
                " unit="+std::to_string(field.unit.has_value())+" expected-unit="+std::to_string(source_field.unit.has_value())+
                " collection="+std::to_string(roundtrip.usage)+":"+std::to_string(roundtrip.instance)+
                " expected-collection="+std::to_string(original.usage)+":"+std::to_string(original.instance));
    }
    std::cout << "hid_1_11_roundtrip origin=" << static_cast<unsigned>(declared.origin)
              << " descriptor_bytes=" << descriptor.size()
              << " report_bytes=" << report.size()
              << " input_items=" << expected.size()
              << " parser=GenericHidLayout fixture_only=1\n";
}
} // namespace mapper::app::test
