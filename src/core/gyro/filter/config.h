#pragma once
#include "core/gyro/filter/statistics.h"
namespace mapper::core::gyro_filter {
enum class Mode {Raw,Observe,Wdp,Peak,Combined};
struct Config {
    Mode mode{Mode::Raw};
    unsigned parameter_version{1};
    unsigned wdp_version{1},peak_version{1}; // Serialized algorithm IDs; current product accepts only ID 1.
    double direction_threshold{.7}; // Retained schema field for old draft decoding; unused by the current algorithm.
    double sample_count{128},sample_reference{1.0471975511965976},base_alpha{.04},confidence_delta{.1}; // omitted legacy Profiles retain both original windows
    double observation_window{.020}; // v2: one time measure for amplitude and direction
    bool peak_w{},peak_stop{};
    double amplitude_window{.012},direction_window{.020},event_window{.190},fade{.020};
    double reverse_time{.003},reverse_ratio{.2},opposition{.75},lobe_age{.080};
    double minimum_angle{.0000174532925199433},reference_cap{.00174532925199433};
    double reference_speed{1.0471975511965976},base_tau{.025},rise_tau{.050},strength_limit{.25};
    double mix_low{.65},mix_high{.90},peak_tau{.040},brake_history{.008},confirm{.003};
    double peak_min{1.0471975511965976},peak_limit{.10},correction_limit{.30},max_gap{.1};
    // Internal offline experiment controls. No player Profile fields: defaults
    // preserve the fixed Stop shape; every search records these six explicitly.
    double stop_peak_multiplier{2},stop_tail_low{.15},stop_tail_high{.45};
    double stop_brake_low{.15},stop_brake_high{.50},stop_direction_cos{.3};
    auto operator<=>(const Config&) const = default;
    void validate() const {
        if(parameter_version!=1 && parameter_version!=2 && parameter_version!=3 && parameter_version!=4 && parameter_version!=5 && parameter_version!=6)throw std::invalid_argument("unsupported Filter parameter version");
        if(parameter_version<6 && (wdp_version!=1 || peak_version!=1))throw std::invalid_argument("algorithm selection requires schema 6");
        if(parameter_version==6) {
            if(wdp_version!=1 || peak_version!=1)throw std::invalid_argument("Retired filter algorithm: reopen the Profile in FreeInput to migrate to the current filter");
            if(!std::isfinite(sample_count)||sample_count<4||sample_count>2048||std::floor(sample_count)!=sample_count ||
               !std::isfinite(sample_reference)||sample_reference<=0 || !std::isfinite(base_alpha)||base_alpha<=0||base_alpha>1 ||
               !std::isfinite(confidence_delta)||confidence_delta<=0||confidence_delta>1 ||
               !std::isfinite(direction_threshold)||direction_threshold<=0||direction_threshold>1)throw std::invalid_argument("invalid sample filter settings");
        }
        if(parameter_version>=2 && (!std::isfinite(observation_window)||observation_window<=0||observation_window>.1))
            throw std::invalid_argument("invalid Filter observation window");
        if(parameter_version>=3) {
            for(double value:{reference_speed,event_window,reverse_time,minimum_angle,base_tau,
                mix_low,mix_high,rise_tau,strength_limit,correction_limit,max_gap})
                if(!std::isfinite(value)||value<=0)throw std::invalid_argument("invalid frozen Filter parameter");
            if(mix_low>=mix_high || mix_high>1 || strength_limit>(parameter_version>=6?.99:parameter_version>=5?.95:.35) || correction_limit>(parameter_version>=6?.99:parameter_version>=5?.95:.35) || event_window>1 ||
               std::ceil(event_window/reverse_time)+1>512)
                throw std::invalid_argument("frozen Filter parameter outside safe bounds");
            if(peak_stop) {
                if(!std::isfinite(stop_peak_multiplier)||stop_peak_multiplier<=1 ||
                   !std::isfinite(stop_tail_low)||!std::isfinite(stop_tail_high)||stop_tail_low<0||stop_tail_low>=stop_tail_high||stop_tail_high>1 ||
                   !std::isfinite(stop_brake_low)||!std::isfinite(stop_brake_high)||stop_brake_low<0||stop_brake_low>=stop_brake_high||stop_brake_high>1 ||
                   !std::isfinite(stop_direction_cos)||stop_direction_cos<0||stop_direction_cos>1)
                    throw std::invalid_argument("invalid offline Stop shape");
                for(double value:{peak_tau,brake_history,confirm,peak_min,peak_limit})
                    if(!std::isfinite(value)||value<=0)throw std::invalid_argument("invalid experimental Stop parameter");
                if(brake_history>.1 || peak_limit>(parameter_version>=6?.99:parameter_version>=5?.95:.15))throw std::invalid_argument("Stop experiment outside safe bounds");
            }
            if(parameter_version>=4 && (peak_w || (mode==Mode::Wdp && peak_stop) ||
               ((mode==Mode::Peak || mode==Mode::Combined) && !peak_stop)))
                throw std::invalid_argument("v4 requires WDP, enabled Peak Stop, or both; PeakW requires explicit legacy migration");
            return;
        }
        for(double value:{amplitude_window,direction_window,event_window,fade,reverse_time,reverse_ratio,
            opposition,lobe_age,minimum_angle,reference_cap,reference_speed,base_tau,rise_tau,strength_limit,
            mix_low,mix_high,peak_tau,brake_history,confirm,peak_min,peak_limit,correction_limit,max_gap})
            if(!std::isfinite(value)||value<=0)throw std::invalid_argument("invalid Gyro Filter parameter");
        if(fade>event_window || mix_low>=mix_high || mix_high>1 || opposition>1 || reverse_ratio>1 ||
           strength_limit>.35 || peak_limit>.15 || correction_limit>.35 ||
           std::max(amplitude_window,direction_window)>.1 || event_window>1 || brake_history>.1)
            throw std::invalid_argument("Gyro Filter parameter outside conservative bounds");
    }
};
}
