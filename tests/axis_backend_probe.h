#pragma once
#include "core/core.h"
#include <algorithm>
#include <iostream>
#include <memory>

// Feed descriptor-addressed input through the production Core, without hardware.
inline void probe_axes(const mapper::config::ProfileDocument& doc) {
 using namespace mapper;
 std::vector<core::HidFieldSelector> selectors;
 auto add=[&](const auto& s){if(s&&std::find(selectors.begin(),selectors.end(),*s)==selectors.end())selectors.push_back(*s);};
 for(const auto& b:doc.plan().configuration().bindings){add(b.source.hid);if(b.stick_processing)add(b.stick_processing->other_axis.hid);}
 auto desc=std::make_shared<input::HidInputDescription>();
 for(const auto& s:selectors){
  std::uint16_t parent=UINT16_MAX;
  for(const auto& c:s.collection_path){
   auto found=std::find_if(desc->collections.begin(),desc->collections.end(),[&](const auto& v){return v.parent==parent&&v.usage_page==c.usage_page&&v.usage==c.usage&&v.instance==c.instance;});
   if(found==desc->collections.end()){desc->collections.push_back({c.usage_page,c.usage,parent,c.instance,1});parent=std::uint16_t(desc->collections.size()-1);}
   else parent=std::uint16_t(found-desc->collections.begin());
  }
  input::HidInputField f;f.kind=input::HidFieldKind::Axis;f.usage_page=s.usage_page;f.usage=s.usage;f.report_id=s.report_id;
  f.variable=true;f.logical_min=-32768;f.logical_max=32767;f.bit_size=16;f.link_collection=parent;f.control_index=desc->fields.size();desc->fields.push_back(f);
 }
 core::CoreProcessor processor(doc.plan());
 unsigned seq=0;
 for(const auto xy:std::array<std::array<int,2>,9>{{{0,0},{16384,0},{16384,28000},{-16384,0},{0,16384},{28000,16384},{0,-16384},{32767,-32768},{0,0}}}){
  input::UnifiedPhysicalInputFrame f;f.identity={0x1234,0x5678,1,1,5,0,input::Bus::Usb};f.valid=true;f.sequence=++seq;f.timestamp_ns=seq*10000000ULL;
  f.hid_description=desc;f.capabilities.axis_count=desc->fields.size();f.axes.resize(desc->fields.size());
  for(std::size_t i=0;i<desc->fields.size();++i){const auto& d=desc->fields[i];input::HidReportFieldValue v;
   v.field_index=i;v.usage_page=d.usage_page;v.usage=d.usage;v.report_id=d.report_id;v.bit_size=d.bit_size;v.variable=true;v.logical_min=-32768;v.logical_max=32767;
   v.logical_value=xy[(d.usage==0x31||d.usage==0x34)?1:0];f.axes[i]=std::int16_t(v.logical_value);f.hid_report_fields.push_back(v);
  }
  const auto out=processor.process(f);
  std::cout<<seq<<','<<xy[0]<<','<<xy[1];
  for(const auto& v:out.hid_fields)std::cout<<','<<v.target.field.usage_page<<':'<<v.target.field.usage<<':'<<v.value;
  std::cout<<'\n';
 }
}
