#include "app/quaternion_diagnostic_trace.h"
#include <algorithm>
#include <iomanip>
#include <numbers>
#include <stdexcept>

namespace mapper::app {
QuaternionDiagnosticTrace::QuaternionDiagnosticTrace(const std::filesystem::path& path,bool anomaly_only):
    queue_(capacity),anomaly_only_(anomaly_only) {
    if(std::filesystem::exists(path))throw std::invalid_argument("quaternion diagnostic trace already exists");
    output_.open(path,std::ios::binary);
    if(!output_)throw std::runtime_error("cannot open quaternion diagnostic trace");
    output_<<std::setprecision(12);
    output_<<"sample_index,source_instance,vid,pid,measurement_timestamp_ns,receive_timestamp_ns,clock_segment,time_basis,dt_s,raw_gx_rad_s,raw_gy_rad_s,raw_gz_rad_s,calibrated_gx_rad_s,calibrated_gy_rad_s,calibrated_gz_rad_s,raw_ax_m_s2,raw_ay_m_s2,raw_az_m_s2,physical_qw,physical_qx,physical_qy,physical_qz,virtual_qw,virtual_qx,virtual_qy,virtual_qz,forward_x,forward_y,forward_z,horizontal_angle_deg,vertical_angle_deg,laser_x_rad,laser_y_rad,calibration_status,sensor_transform_id,reference_id,projection_valid,edge_saturated,sample_ordinal,source_sequence,raw_delta_longitude_rad,corrected_dx_rad,latitude_dy_rad,chart_sheet,chart_changed,frame_mouse_x,frame_mouse_y,frame_stick_x,frame_stick_y,frame_output_available,mouse_dx_rad,attitude_step_rad,mouse_chart_unstable,transport_right_x,transport_right_y,transport_right_z,mouse_a_dx_rad,gravity_horizontal_dx_rad,gravity_horizontal_radius,gravity_horizontal_unreliable,gravity_horizontal_used,gravity_horizontal_switched,mouse_b_dx_rad,local_equator_dx_rad,local_ray_step_rad,local_up_x,local_up_y,local_up_z,local_right_x,local_right_y,local_right_z,local_polar,local_switched,local_reanchored,gravity_ray_mode,gravity_ray_dx_rad,gravity_ray_dy_rad,gravity_ray_start_x,gravity_ray_start_y,gravity_ray_start_z,gravity_ray_predicted_x,gravity_ray_predicted_y,gravity_ray_predicted_z,gravity_ray_world_rotation_x,gravity_ray_world_rotation_y,gravity_ray_world_rotation_z,virtual_imu_valid,virtual_gx_rad_s,virtual_gy_rad_s,virtual_gz_rad_s,virtual_ax_m_s2,virtual_ay_m_s2,virtual_az_m_s2\n";
    worker_=std::thread([this]{writer();});
}
QuaternionDiagnosticTrace::~QuaternionDiagnosticTrace(){close();}
void QuaternionDiagnosticTrace::record(const core::quaternion_motion::Result& value) noexcept {
    if(!value.diagnostic_values)return;
    std::lock_guard lock(mutex_);
    if(closed_)return;
    const auto enqueue=[&](const auto& sample) {
        if(size_==capacity){++stats_.dropped;return;}
        queue_[tail_]=sample;tail_=(tail_+1)%capacity;++size_;
        stats_.max_queued=std::max<std::uint64_t>(stats_.max_queued,size_);
        ready_.notify_one();
    };
    if(!anomaly_only_ || value.laser.gravity_ray_mode || value.has_imu) {enqueue(value);return;}
    // Bounded pre/post context, at most four incident windows. No disk I/O
    // occurs on the Core callback; capture thresholds affect logging only.
    const bool incident=value.laser.chart_changed || value.laser.mouse_chart_unstable || value.laser.gravity_horizontal_switched ||
        value.laser.local_switched || value.laser.local_reanchored ||
        std::abs(value.laser.raw_delta_longitude_rad)>0.5 ||
        std::abs(value.laser.dx)>0.5 ||
        (std::hypot(value.laser.forward.x,value.laser.forward.z)<1e-3 &&
         std::abs(value.laser.dy)>0.001) ||
        std::abs(value.diagnostic_frame_mouse_x)>500;
    // Reserve four additional windows for B/C mode changes, so early ordinary
    // chart incidents cannot consume every capture before the user reaches a pole.
    if(!post_remaining_ && incident && (captures_<4 ||
       ((value.laser.gravity_horizontal_switched || value.laser.local_switched ||
         value.laser.local_reanchored) && captures_<8))) {
        for(std::size_t i=0;i<history_count_;++i)
            enqueue(history_[(history_next_+context-history_count_+i)%context]);
        history_count_=history_next_=0;++captures_;post_remaining_=256;
    }
    if(post_remaining_) {enqueue(value);--post_remaining_;}
    else {
        history_[history_next_]=value;
        history_next_=(history_next_+1)%context;
        history_count_=std::min(history_count_+1,context);
    }
}
void QuaternionDiagnosticTrace::writer() noexcept {
    constexpr auto degrees=180/std::numbers::pi;
    for(;;){
        core::quaternion_motion::Result r;
        {
            std::unique_lock lock(mutex_);
            ready_.wait(lock,[&]{return stopping_||size_;});
            if(!size_&&stopping_)break;
            r=queue_[head_];head_=(head_+1)%capacity;--size_;
        }
        const auto& p=r.laser;
        output_<<stats_.recorded<<','<<r.source_instance<<','<<r.source_id[0]<<','<<r.source_id[1]<<','
            <<r.timestamp_ns<<','<<r.host_arrival_ns<<','<<r.clock_segment<<','<<int(r.time_basis)<<','<<r.interval_seconds<<','
            <<r.diagnostic_raw_gyro.x<<','<<r.diagnostic_raw_gyro.y<<','<<r.diagnostic_raw_gyro.z<<','
            <<r.diagnostic_calibrated_gyro.x<<','<<r.diagnostic_calibrated_gyro.y<<','<<r.diagnostic_calibrated_gyro.z<<','
            <<r.diagnostic_raw_accel.x<<','<<r.diagnostic_raw_accel.y<<','<<r.diagnostic_raw_accel.z<<','
            <<r.physical.w<<','<<r.physical.x<<','<<r.physical.y<<','<<r.physical.z<<','
            <<r.virtual_rotation.w<<','<<r.virtual_rotation.x<<','<<r.virtual_rotation.y<<','<<r.virtual_rotation.z<<','
            <<p.forward.x<<','<<p.forward.y<<','<<p.forward.z<<','
            <<p.horizontal_angle_rad*degrees<<','<<p.vertical_angle_rad*degrees<<','
            <<p.x<<','<<p.y<<",READY,"<<(anomaly_only_?"production-standardized":"candidate-dse-usb")<<','
            <<r.trajectory_segment<<'.'<<p.reference_id<<','
            <<p.valid<<','<<p.edge_saturated<<','<<r.diagnostic_ordinal<<','<<r.diagnostic_sequence<<','
            <<p.raw_delta_longitude_rad<<','<<p.dx<<','<<p.dy<<','
            <<p.chart_sheet<<','<<p.chart_changed<<','
            <<r.diagnostic_frame_mouse_x<<','<<r.diagnostic_frame_mouse_y<<','
            <<r.diagnostic_frame_stick_x<<','<<r.diagnostic_frame_stick_y<<','
            <<r.diagnostic_frame_output<<','<<p.mouse_dx<<','<<p.attitude_step_rad<<','
            <<p.mouse_chart_unstable<<','<<p.transported_right.x<<','
            <<p.transported_right.y<<','<<p.transported_right.z<<','<<p.mouse_a_dx<<','
            <<p.gravity_horizontal_dx<<','<<p.gravity_horizontal_radius<<','
            <<p.gravity_horizontal_unreliable<<','<<p.gravity_horizontal_used<<','
            <<p.gravity_horizontal_switched<<','<<p.mouse_b_dx<<','<<p.local_equator_dx<<','
            <<p.local_ray_step<<','<<p.local_up.x<<','<<p.local_up.y<<','<<p.local_up.z<<','
            <<p.local_right.x<<','<<p.local_right.y<<','<<p.local_right.z<<','
            <<p.local_polar<<','<<p.local_switched<<','<<p.local_reanchored<<','<<p.gravity_ray_mode<<','
            <<p.gravity_ray_dx<<','<<p.gravity_ray_dy<<','
            <<p.gravity_ray_start.x<<','<<p.gravity_ray_start.y<<','<<p.gravity_ray_start.z<<','
            <<p.gravity_ray_predicted.x<<','<<p.gravity_ray_predicted.y<<','<<p.gravity_ray_predicted.z<<','
            <<p.gravity_ray_world_rotation.x<<','<<p.gravity_ray_world_rotation.y<<','
            <<p.gravity_ray_world_rotation.z<<','<<r.has_imu<<','<<r.imu.gyro_rad_s.x<<','<<r.imu.gyro_rad_s.y<<','<<r.imu.gyro_rad_s.z<<','<<r.imu.accel_m_s2.x<<','<<r.imu.accel_m_s2.y<<','<<r.imu.accel_m_s2.z<<'\n';
        ++stats_.recorded;
    }
    output_.flush();if(!output_)stats_.write_failed=true;
}
QuaternionDiagnosticTrace::Statistics QuaternionDiagnosticTrace::close() noexcept {
    {
        std::lock_guard lock(mutex_);
        if(closed_)return stats_;
        if(anomaly_only_ && !captures_)for(std::size_t i=0;i<history_count_;++i) {
            if(size_==capacity){++stats_.dropped;break;}
            queue_[tail_]=history_[(history_next_+context-history_count_+i)%context];
            tail_=(tail_+1)%capacity;++size_;
        }
        closed_=stopping_=true;
    }
    ready_.notify_one();if(worker_.joinable())worker_.join();
    output_.close();if(!output_)stats_.write_failed=true;
    return stats_;
}
}
