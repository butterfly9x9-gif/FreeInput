#pragma once
#include "platform/windows/live/source.h"
#include "platform/windows/live/lease.h"
#include "platform/windows/hidhide/selected_lease.h"
#include "platform/windows/output/hidmaestro_official/official_session.h"
#include "platform/windows/output/hidmaestro_official/feedback_router.h"
#include "platform/windows/output/win32_desktop_api.h"

namespace mapper::platform::windows::live {
class Output final : public session::Writer {
    std::shared_ptr<output::DesktopApi> desktop_=output::make_win32_desktop_api();
    std::unique_ptr<output::official::Bridge> bridge_;
    std::string profiles_;
    void check(int);
public:
    Output()=default;
    explicit Output(std::unique_ptr<output::official::Bridge> bridge):bridge_(std::move(bridge)){}
    output::official::Bridge& bridge(){return *bridge_;}
    void desktop(session::out::DesktopEvent)override;
    void preflight(bool)const override;
    void open(int,const contracts::VirtualModel&,bool)override;
    void submit(int,const session::out::Report&)override;
    void close(int)override;
};
class Services final : public session::Environment {
    Input& input_;
    Output& output_;
    OutputLease lease_;
    std::unique_ptr<app::HidHideLease> visibility_;
    output::official::FeedbackRouter feedback_;
    bool registered_{};
public:
    Services(Input& in,Output& out);
    std::unique_ptr<session::CursorFeed> watch_cursor()override;
    void lock()override{lease_.acquire(local_data());}
    void unlock()override{lease_.release();}
    void hide()override;
    void restore()override;
    void start_feedback(int)override;
    void stop_feedback()override;
    auto feedback_status()const{return feedback_.stats();}
};
std::filesystem::path module_directory();
}
