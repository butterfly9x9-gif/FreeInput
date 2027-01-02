#pragma once
#include "app/live/calibration.h"
#include "config/orbit/physical.h"
#include "platform/windows/logical_stream.h"

namespace mapper::platform::windows::live {
namespace session=mapper::app::live;
struct Entry {
    session::Device device;
    config::orbit::SourceLayout layout;
    fi_stream::Choice choice;
    fi_stream::Identity identity;
};
Entry describe_source(fi_stream::Choice,fi_stream::Identity);
Entry select_source(std::vector<Entry>,std::string_view key);
std::vector<Entry> enumerate(fi_stream::Discovery&);
std::string describe_sources(const std::vector<Entry>&);
std::vector<app::InputEndpoint> selected_endpoints(fi_stream::Discovery&,fi_stream::Choice);
// Maps a logical report stream to the execution clock. The reader owns the
// spans it produces until the next read and has no device discovery policy.
class ReportReader {
    session::Time measurement_{},segment_{};
    std::vector<core::behavior::Finger> fingers_;
public:
    void arm(fi_stream::Stream&,bool ordered);
    session::Read read(fi_stream::Stream&,unsigned wait,session::Frame&);
};
class Input final : public session::Source,public session::Clock {
    std::unique_ptr<fi_stream::Stream> stream_;
    std::mutex lifetime_;
    bool monitor_{};
    fi_stream::Choice choice_{};
    ReportReader reader_;
public:
    session::Time now()const noexcept override{return fi_stream::Stream::now();}
    session::Attach connect(const session::Device&,bool feedback)override;
    void arm(bool ordered)override;
    void disarm()noexcept override;
    bool lost()const noexcept override{return !stream_||stream_->terminal.load();}
    session::Read read(unsigned,session::Frame&)override;
    void disconnect()noexcept override;
    void monitor(bool enabled){monitor_=enabled;}
    std::string preview(const session::Estimate&);
    std::vector<app::InputEndpoint> endpoints();
    bool rumble(std::uint64_t,const std::array<std::uint8_t,2>&);
    std::uint64_t instance();
};
}
