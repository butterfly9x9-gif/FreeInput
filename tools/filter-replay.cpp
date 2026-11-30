#include "config/profile_document.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <memory>
#include <map>
using namespace mapper;
int main(int argc,char** argv)try{
 if(argc!=4 && !(argc==3 && std::string(argv[2])=="--inspect"))throw std::runtime_error("usage: mapper_filter_replay profile.json calibrated-trace.csv output.csv (one independent run per Profile)");
 const auto document=config::ProfileDocument::load(argv[1]);
 const core::GyroConfig* gyro=nullptr;
 for(const auto& b:document.plan().configuration().bindings)if(b.enabled&&b.gyro){if(gyro)throw std::runtime_error("select a Profile with one enabled Simple binding");gyro=&*b.gyro;}
 const auto& motions=document.plan().configuration().quaternion_motions;
 const core::gyro_filter::Config* parameters=gyro?&gyro->filter:motions.size()==1?&motions[0].filter:nullptr;
 if(!parameters)throw std::runtime_error("select one motion configuration");
 if(argc==3){std::cout<<std::setprecision(17);
  std::cout<<"mode="<<int(parameters->mode)<<'\n'<<"peak_w="<<parameters->peak_w<<'\n'<<"peak_stop="<<parameters->peak_stop<<'\n';
  std::cout<<"parameter_version="<<parameters->parameter_version<<'\n';
  if(parameters->parameter_version>=2)std::cout<<"observation_window="<<parameters->observation_window<<'\n';
  else {std::cout<<"amplitude_window="<<parameters->amplitude_window<<'\n';
  std::cout<<"direction_window="<<parameters->direction_window<<'\n';}
  std::cout<<"event_window="<<parameters->event_window<<'\n';
  if(parameters->parameter_version<3)std::cout<<"fade="<<parameters->fade<<'\n';
  std::cout<<"reverse_time="<<parameters->reverse_time<<'\n';
  if(parameters->parameter_version<3)std::cout<<"reverse_ratio="<<parameters->reverse_ratio<<'\n';
  if(parameters->parameter_version<3)std::cout<<"opposition="<<parameters->opposition<<'\n';
  if(parameters->parameter_version<3)std::cout<<"lobe_age="<<parameters->lobe_age<<'\n';
  std::cout<<"minimum_angle="<<parameters->minimum_angle<<'\n';
  if(parameters->parameter_version<3)std::cout<<"reference_cap="<<parameters->reference_cap<<'\n';
  std::cout<<"reference_speed="<<parameters->reference_speed<<'\n';
  std::cout<<"base_tau="<<parameters->base_tau<<'\n';
  std::cout<<"rise_tau="<<parameters->rise_tau<<'\n';
  std::cout<<"strength_limit="<<parameters->strength_limit<<'\n';
  std::cout<<"mix_low="<<parameters->mix_low<<'\n';
  std::cout<<"mix_high="<<parameters->mix_high<<'\n';
  std::cout<<"peak_tau="<<parameters->peak_tau<<'\n';
  std::cout<<"brake_history="<<parameters->brake_history<<'\n';
  std::cout<<"confirm="<<parameters->confirm<<'\n';
  std::cout<<"peak_min="<<parameters->peak_min<<'\n';
  std::cout<<"peak_limit="<<parameters->peak_limit<<'\n';
  std::cout<<"correction_limit="<<parameters->correction_limit<<'\n';
  std::cout<<"max_gap="<<parameters->max_gap<<'\n';
  return 0;
 }
 if(!gyro)throw std::runtime_error("calibrated physical trace replay requires Simple; Quaternion must use the production spatial pipeline");
 std::ifstream input(argv[2]);std::ofstream output(argv[3]);if(!input||!output)throw std::runtime_error("cannot open replay files");
 auto split=[](const std::string& s){std::vector<std::string> out;std::istringstream in(s);std::string x;while(std::getline(in,x,','))out.push_back(x);return out;};
 std::string line;std::getline(input,line);auto columns=split(line);std::map<std::string,size_t> index;
 for(size_t i=0;i<columns.size();++i)index.emplace(columns[i],i);
 struct Stream {std::unique_ptr<core::gyro_filter::Engine> engine=std::make_unique<core::gyro_filter::Engine>();uint64_t last{};std::string segment;};
 std::map<std::string,Stream> streams;
 output<<"sample,source,sequence,timestamp_ns,dt_s,h,v,out_h,out_v,wx,dx,px,cx,sx,wr,dr,pr,cr,sr,g,peak,stop,raw_events,residual_events,limited,reset\n"<<std::setprecision(17);
 size_t samples=0;double correction=0,energy=0;unsigned limited=0;
 while(std::getline(input,line)){
  const auto row=split(line);if(row.size()!=columns.size())throw std::runtime_error("truncated trace");
  auto get=[&](const std::string& name)->const std::string&{return row.at(index.at(name));};
  const auto ts=std::stoull(get("measurement_timestamp_ns"));
  const auto source=get("source_instance");
  auto& stream=streams[source+":"+get("vid")+":"+get("pid")];auto& engine=stream.engine;
  if(get("calibration_status")!="READY"){engine->reset();stream.last=0;continue;}
  if(stream.segment!=get("clock_segment")){engine->reset();stream.last=0;stream.segment=get("clock_segment");}
  if(!stream.last){stream.last=ts;continue;}
  // Match Simple's high-water policy: equal time is not an integration interval;
  // backwards input clears Filter but does not fabricate a new elapsed interval.
  if(ts<=stream.last){if(ts<stream.last)engine->reset();continue;}
  const auto elapsed=ts-stream.last;stream.last=ts;
  if(elapsed>gyro->max_gap_ns){engine->reset();continue;}
  const double dt=double(elapsed)*1e-9;
  const double rates[]={std::stod(get("calibrated_gx_rad_s")),std::stod(get("calibrated_gy_rad_s")),std::stod(get("calibrated_gz_rad_s"))};
  core::gyro_filter::Vec2 x{rates[gyro->horizontal_axis]*gyro->horizontal_sign,rates[gyro->vertical_axis]*gyro->vertical_sign};
  auto y=engine->process(x,dt,gyro->filter);const auto& d=engine->diagnostic;
  correction+=norm(y-x)*dt;energy+=dot(y,y)*dt;limited+=d.limited;
  output<<get("sample_index")<<','<<source<<','<<get("source_sequence")<<','<<ts<<','<<dt<<','<<x.x<<','<<x.y<<','<<y.x<<','<<y.y<<','<<d.wx<<','<<d.dx<<','<<d.px<<','<<d.cx<<','<<d.sx<<','<<d.wr<<','<<d.dr<<','<<d.pr<<','<<d.cr<<','<<d.sr<<','<<d.mix<<','<<d.peak<<','<<d.stop<<','<<d.raw_events<<','<<d.residual_events<<','<<d.limited<<','<<int(d.reset)<<'\n';++samples;
 }
 std::cout<<std::setprecision(17)<<"samples="<<samples<<" correction_rad="<<correction<<" energy="<<energy<<" limited="<<limited<<'\n';
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
