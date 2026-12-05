#include "app/session_control.h"
namespace mapper::app {
SessionCommand session_command(int key,bool serve,bool profile) noexcept {
    if(serve && (key=='q'||key=='Q'))return SessionCommand::Quit;
    if(profile && (key=='r'||key=='R'))return SessionCommand::Reload;
    return SessionCommand::None;
}
output::Status finish_session(ValidationApp& app,const char* reason,std::ostream& out) {
    out<<"stop_reason="<<reason<<" shutdown_begin=1\n"<<std::flush;
    app.stop_desktop_motion();
    const auto closed=app.session().shutdown();
    out<<"shutdown_complete=1\n"<<std::flush;
    app.observation()->print(out);app.print_desktop_safety(out);
    const auto a=app.session().stats();const auto o=app.session().output_stats();
    out<<"runtime_accepted="<<a.runtime_accepted<<" runtime_decode_failures="<<a.runtime_decode_failures
       <<" runtime_native_accepted="<<a.runtime_native_accepted
       <<" core_frames="<<a.core_frames<<" standard_hid_consumed="<<a.standard_hid_consumed
       <<" mailbox_max="<<a.max_pending<<" retries="<<a.retries
       <<" cancelled_events="<<a.cancelled_events<<" input_errors="<<a.input_errors
       <<" output_accepted="<<o.accepted<<" delivered="<<o.delivered<<" backpressure="<<o.backpressure
       <<" coalesced="<<o.coalesced<<" cancelled="<<o.cancelled<<" invalid="<<o.invalid
       <<" output_depth="<<o.depth<<" output_max_depth="<<o.max_depth
       <<" final_release="<<a.final_release_delivered<<" shutdown_status="<<static_cast<int>(closed)
       <<" HIDMAESTRO_E2E=NOT_RUN\n"<<std::flush;
    out<<"core_disconnects="<<a.core_disconnects
       <<" core_held_buttons_before_disconnect="<<a.core_held_buttons_before_disconnect
       <<" core_disconnect_sources_removed="<<a.core_disconnect_sources_removed
       <<" core_disconnect_release_edges="<<a.core_disconnect_release_edges
       <<" core_shutdown_called="<<a.core_shutdown_called
       <<" core_sources_after_shutdown="<<a.core_sources_after_shutdown
       <<" core_release_evidence=PHYSICAL_STATE_AND_CONFIGURED_DIGITAL_EVENTS_DISTINCT\n"<<std::flush;
    const auto& m=a.motion;
    out<<"motion_pipeline clutch_checks="<<m.clutch_checks<<" clutch_invalid="<<m.clutch_invalid
       <<" clutch_pressed="<<m.clutch_pressed<<" clutch_blocked="<<m.clutch_blocked
       <<" aim_samples="<<m.aim_samples<<" filter_changed_samples="<<m.filter_changed_samples
       <<" shaping_changed_samples="<<m.shaping_changed_samples
       <<" gyro_mouse_abs_counts="<<m.gyro_mouse_counts
       <<" blocked_gyro_mouse_abs_counts="<<m.blocked_gyro_mouse_counts
       <<" flick_mouse_abs_counts="<<m.flick_mouse_counts<<'\n';
    return closed;
}
const char* session_stop_reason(StopRequest request,bool terminal,DesktopStopState desktop,
                               output::Status failure,bool elapsed) noexcept {
    // An observed fault/terminal input cannot be hidden by a coincident deadline.
    if(terminal || failure!=output::Status::Ok || desktop.faulted) return "ERROR_OR_DISCONNECT";
    if(request==StopRequest::Quit) return "QUIT_COMMAND";
    if(request==StopRequest::Interrupt) return "CTRL_C_OR_BREAK";
    if(desktop.deadline_expired || elapsed) return "DURATION";
    // Unknown closed-gate cause is not assumed to be a normal duration stop.
    return "ERROR_OR_DISCONNECT";
}
int session_exit_code(const AppStats& a,output::Status closed,std::uint64_t failures,std::size_t held,bool require_input) noexcept {
    return closed==output::Status::Ok && !a.input_errors && (!require_input || a.input_frames>0) && a.final_release_delivered && !failures && !held?0:4;
}
int complete_session_log(int code,std::ostream& out,std::ostream& error) {
    out<<"session_summary_complete=1 application_exit_code="<<code<<'\n';out.flush();error.flush();
    if(!out || !error){error<<"SESSION_LOG_WRITE_FAILED intended_exit_code="<<code<<'\n';error.flush();return 5;}
    return code;
}
}
