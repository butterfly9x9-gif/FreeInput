#include "app/input_trace.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace mapper::app {
namespace {
bool finger_field(const input::HidInputDescription& d,std::uint16_t node) noexcept {
    while(node<d.collections.size()) {
        const auto& c=d.collections[node];
        if(c.usage_page==0x0d && c.usage==0x22)return true;
        node=c.parent;
    }
    return false;
}
}
InputTrace::InputTrace(const std::filesystem::path& path,std::string stage,Kind kind)
    :queue_(capacity),last_buttons_(edge_capacity),last_capture_values_(edge_capacity) {
    stages_[0]={std::move(stage),kind};
    if(std::filesystem::exists(path))throw std::invalid_argument("input trace already exists");
    output_.open(path,std::ios::out|std::ios::binary);
    if(!output_)throw std::runtime_error("cannot open input trace");
    output_<<"stage,sequence,arrival_ns,sample_ns,measurement_ns,measurement_segment,measurement_known,origin,timing,report_id,collection,ordinal,field_index,usage_page,usage,valid,logical,logical_min,logical_max,unit_known,unit,exponent_known,exponent,physical_known,physical,edge,vid,pid";
    if(kind==Kind::Capture)output_<<",collection_path";
    output_<<'\n';
    std::fill(last_buttons_.begin(),last_buttons_.end(),std::numeric_limits<std::int64_t>::min());
    std::fill(last_capture_values_.begin(),last_capture_values_.end(),std::numeric_limits<std::int64_t>::min());
    worker_=std::thread([this]{writer();});
}
InputTrace::~InputTrace(){close();}
bool InputTrace::set_stage(std::string stage,Kind kind) {
    if(stage_count_==stages_.size() || closed_ ||
       ((stages_[0].kind==Kind::Capture)!=(kind==Kind::Capture)))return false;
    const auto next=stage_count_++;
    stages_[next]={std::move(stage),kind};
    current_stage_.store(next,std::memory_order_release);
    return true;
}
void InputTrace::enqueue(Row row) noexcept {
    std::lock_guard lock(mutex_);
    if(size_==capacity){++stats_.dropped;return;}
    queue_[tail_]=row;tail_=(tail_+1)%capacity;++size_;
    stats_.max_queued=std::max<std::uint64_t>(stats_.max_queued,size_);
    ready_.notify_one();
}
void InputTrace::record(const input::UnifiedPhysicalInputFrame& frame) noexcept {
    if(!frame.hid_description)return;
    const auto stage=current_stage_.load(std::memory_order_acquire);
    const auto kind=stages_[stage].kind;
    const auto& d=*frame.hid_description;
    if(kind==Kind::Capture && capture_metadata_failed_.load(std::memory_order_relaxed))return;
    if(kind==Kind::Capture && !capture_description_)try {
        capture_description_=&d;
        capture_paths_.reserve(d.fields.size());
        for(const auto& field:d.fields) {
            std::vector<std::string> parts;
            for(auto node=field.link_collection;node<d.collections.size();node=d.collections[node].parent) {
                const auto& c=d.collections[node];
                parts.push_back(std::to_string(c.usage_page)+":"+std::to_string(c.usage)+":"+std::to_string(c.instance));
            }
            std::string path;
            for(auto it=parts.rbegin();it!=parts.rend();++it)path+=(path.empty()?"":"/")+*it;
            capture_paths_.push_back(std::move(path));
        }
    }catch(...){capture_metadata_failed_.store(true,std::memory_order_relaxed);return;}
    if(kind==Kind::Capture && capture_description_!=&d){capture_metadata_failed_.store(true,std::memory_order_relaxed);return;} // never relabel a queued field after a source change
    for(const auto& v:frame.hid_report_fields) {
        if(v.field_index>=d.fields.size())continue;
        const auto& field=d.fields[v.field_index];
        const bool button=field.kind==input::HidFieldKind::Button && field.variable &&
            (field.usage_page==9 || (field.usage_page==1 && field.usage>=0x90 && field.usage<=0x93));
        const bool sensor=field.usage_page==0x20 &&
            ((field.usage>=0x453 && field.usage<=0x455) ||
             (field.usage>=0x457 && field.usage<=0x459));
        const bool raw_sensor=field.usage_page==0xff00 && field.usage>=0x100 && field.usage<=0x105;
        const bool touch=field.usage_page==0x0d || finger_field(d,field.link_collection);
        const bool axis=(field.usage_page==1 && !touch) &&
            (field.kind==input::HidFieldKind::Axis || field.kind==input::HidFieldKind::Hat);
        if(!((kind==Kind::Buttons && button) || (kind==Kind::Axes && axis) ||
             (kind==Kind::Touch && touch) || (kind==Kind::Imu && (sensor||raw_sensor)) ||
             kind==Kind::All || (kind==Kind::Capture && (button||axis||touch))))continue;
        if(kind==Kind::Capture) {
            if(v.field_index>=edge_capacity || !v.valid)continue;
            if(last_capture_values_[v.field_index]==v.logical_value)continue;
            last_capture_values_[v.field_index]=v.logical_value;
        }
        Row row{};row.stage=stage;row.sequence=frame.sequence;row.arrival_ns=frame.timestamp_ns;
        row.sample_ns=frame.timestamp_ns;row.origin=static_cast<std::uint8_t>(frame.provenance.origin);
        row.collection=field.link_collection;row.ordinal=v.sample_ordinal;
        row.report_id=v.report_id;row.field_index=v.field_index;
        row.vendor_id=frame.identity.vendor_id;row.product_id=frame.identity.product_id;
        row.usage_page=field.usage_page;row.usage=field.usage;row.valid=v.valid;
        row.logical=v.logical_value;row.logical_min=field.logical_min;row.logical_max=field.logical_max;
        row.unit_known=field.unit.has_value();row.unit=field.unit.value_or(0);
        row.exponent_known=field.unit_exponent.has_value();row.exponent=field.unit_exponent.value_or(0);
        if(sensor && v.valid) {
            double physical=double(v.logical_value);
            if(field.physical_min && field.physical_max && field.logical_max>field.logical_min)
                physical=double(*field.physical_min)+(physical-double(field.logical_min))*
                    double(*field.physical_max-*field.physical_min)/double(field.logical_max-field.logical_min);
            physical*=std::pow(10.0,field.unit_exponent.value_or(0));
            row.physical_known=std::isfinite(physical);row.physical=physical;
        }
        if(sensor||raw_sensor)for(const auto& time:frame.hid_sensor_sample_times)
            if(time.collection_index==field.link_collection && time.sample_ordinal==v.sample_ordinal){
                row.sample_ns=time.timestamp_ns;row.timing=static_cast<std::uint8_t>(time.timing);
                if(time.measurement_time){row.measurement_known=true;row.measurement_ns=time.measurement_time->timestamp_ns;
                    row.measurement_segment=time.measurement_time->segment;}
                break;
            }
        if((button || (touch && field.usage_page==0x0d && field.usage==0x42)) && v.field_index>=edge_capacity)
            row.edge='?'; // Value retained, but no claim that an untracked edge was complete.
        if((button || (touch && field.usage_page==0x0d && field.usage==0x42)) && v.field_index<edge_capacity) {
            const auto previous=last_buttons_[v.field_index];
            if(v.valid && previous!=std::numeric_limits<std::int64_t>::min()) {
                if(previous==0 && v.logical_value!=0)row.edge='D';
                else if(previous!=0 && v.logical_value==0)row.edge='U';
            } else if(v.valid && v.logical_value!=0)row.edge='D';
            if(v.valid)last_buttons_[v.field_index]=v.logical_value;
            if(kind==Kind::Buttons && row.edge=='=')continue;
        }
        enqueue(row);
    }
}
void InputTrace::writer() noexcept {
    for(;;){
        Row row{};
        {
            std::unique_lock lock(mutex_);
            ready_.wait(lock,[&]{return stopping_||size_;});
            if(!size_ && stopping_)break;
            row=queue_[head_];head_=(head_+1)%capacity;--size_;
        }
        output_<<stages_[row.stage].name<<','<<row.sequence<<','<<row.arrival_ns<<','<<row.sample_ns<<','
               <<row.measurement_ns<<','<<row.measurement_segment<<','<<row.measurement_known<<','<<unsigned(row.origin)<<','
               <<unsigned(row.timing)<<','<<unsigned(row.report_id)<<','<<row.collection<<','
               <<row.ordinal<<','<<row.field_index<<','<<row.usage_page<<','<<row.usage<<','
               <<row.valid<<','<<row.logical<<','<<row.logical_min<<','<<row.logical_max<<','
               <<row.unit_known<<','<<row.unit<<','<<row.exponent_known<<','<<int(row.exponent)<<','
               <<row.physical_known<<','<<row.physical<<','<<row.edge<<','
               <<row.vendor_id<<','<<row.product_id;
        if(stages_[row.stage].kind==Kind::Capture)
            output_<<','<<(row.field_index<capture_paths_.size()?capture_paths_[row.field_index]:std::string{});
        output_<<'\n';
        // Button-only traces contain edges, not a 1 kHz stream. Make an
        // observed Down visible to the supervising test tool before the
        // user is instructed to unplug; this never blocks the input callback.
        if(stages_[row.stage].kind==Kind::Buttons || stages_[row.stage].kind==Kind::Capture)output_.flush();
        ++stats_.recorded;
    }
    output_.flush();if(!output_)stats_.write_failed=true;
}
InputTrace::Statistics InputTrace::close() noexcept {
    {
        std::lock_guard lock(mutex_);
        if(closed_)return stats_;
        stopping_=true;closed_=true;
    }
    ready_.notify_one();if(worker_.joinable())worker_.join();
    output_.close();if(!output_ || capture_metadata_failed_.load(std::memory_order_relaxed))stats_.write_failed=true;
    return stats_;
}
}
