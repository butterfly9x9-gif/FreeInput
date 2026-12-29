#pragma once
#include <set>
#include "output/runtime.h"
#include <atomic>
#include <array>
#include <span>
#include <functional>
#include <string>

namespace mapper::platform::windows::output {
using mapper::output::Status;
using mapper::output::Capabilities;
using mapper::output::Delivery;
using mapper::output::SessionAdapter;
constexpr auto pad_families = mapper::output::family(mapper::output::Family::Buttons) |
    mapper::output::family(mapper::output::Family::Axes) | mapper::output::family(mapper::output::Family::Hats);
constexpr auto desktop_families = mapper::output::family(mapper::output::Family::Keyboard) |
    mapper::output::family(mapper::output::Family::MouseButton) | mapper::output::family(mapper::output::Family::MouseMotion);

// PC SDK boundary, NOT a portable target packet or SDK private ABI. Numbered
// target channels: ten legacy HMButton bits, four centered axes, two positive
// trigger axes, one octant hat. Profile binding must explicitly use this shape.
struct GamepadState {
    std::uint32_t buttons{};
    std::array<float,6> axes{.5f,.5f,.5f,.5f,0,0};
    std::uint8_t hat{}; // 0 neutral, 1..8 clockwise starting North
};
// A safe concrete SDK binding is NOT available yet: audited CreateController
// performs maintenance. No helper launcher/default implementation is supplied.
// Implementations must have bounded submit and thread-safe nonblocking cancel.
struct GamepadApi {
    virtual ~GamepadApi() = default;
    virtual Status open() = 0;
    virtual Status submit(const GamepadState&) = 0;
    virtual Status drain(std::chrono::milliseconds) = 0;
    virtual void cancel() noexcept = 0;
    virtual void close() noexcept = 0;
    virtual std::string diagnostic() const {return {};}
};
class GamepadSession final : public SessionAdapter {
public:
    explicit GamepadSession(std::shared_ptr<GamepadApi>);
    Status open() override;
    Capabilities capabilities() const override;
    Status validate(const core::UnifiedOutputFrame&) const;
    Status submit_delivery(const Delivery&) override;
    Status drain(std::chrono::milliseconds) override;
    void cancel() noexcept override;
    void close() noexcept override;
    std::string diagnostic() const {return api_->diagnostic();} // after worker stop
private:
    std::shared_ptr<GamepadApi> api_;
    bool opened_{};
    std::atomic<bool> cancelled_{};
};

struct DesktopOperation {
    core::EventKind kind{};
    std::uint16_t code{}; // Windows virtual key 1..254; mouse 1=L,2=R,3=M,4=X1,5=X2
    bool pressed{};
    std::int32_t x{},y{}; // exact relative counts, never absolute coordinates
    bool scan_code{};
};
struct DesktopApi {
    virtual ~DesktopApi() = default;
    virtual Status open() { return Status::Ok; }
    virtual void close() noexcept {}
    // One ordered operation. Success means accepted by OS, not applied by app.
    virtual Status send(const DesktopOperation&) = 0;
    virtual std::uint32_t last_error() const noexcept {return 0;}
};
struct DesktopStatistics {
    std::uint64_t attempts{}, successful{}, failures{}, partial_deliveries{};
    double net_x{},net_y{},absolute_x{},absolute_y{};
    std::uint32_t last_error{};
    std::uint64_t owned_release_attempts{}, owned_release_successful{}, owned_release_failures{};
    std::size_t owned_held{};
    std::uint64_t keyboard_down{}, keyboard_up{}, mouse_down{}, mouse_up{};
    std::uint64_t first_success_return_ns{},last_success_return_ns{};
};
struct MouseSubmissionTiming {
    std::uint64_t count{}, duration_ns{}, interval_count{}, retained_intervals{}, max_ns{};
    std::uint64_t p50_ns{}, p95_ns{}, p99_ns{};
    double submissions_per_second{}; // (count-1)/first-to-last successful completion window
};
struct DurationTiming {
    std::uint64_t count{},retained{},p50_ns{},p95_ns{},p99_ns{},max_ns{};
};
// Merely constructs a wrapper. SendInput is called ONLY by send(). Tests never
// create this implementation; injected fake API uses the same session path.
std::shared_ptr<DesktopApi> make_win32_desktop_api();
struct DeliveryProgress {
    Status status{Status::Ok};
    std::uint64_t delivery_id{};
    bool gamepad_accepted{};
    std::size_t desktop_operations_accepted{};
};
class DesktopSession final : public SessionAdapter {
public:
    explicit DesktopSession(std::shared_ptr<DesktopApi>,bool release_owned_on_close=false,
                            std::function<std::uint64_t()> diagnostic_clock={});
    ~DesktopSession() override {close();}
    Status open() override;
    Capabilities capabilities() const override;
    Status validate(const core::UnifiedOutputFrame&) const;
    Status submit_delivery(const Delivery&) override;
    Status drain(std::chrono::milliseconds) override;
    void cancel() noexcept override;
    void close() noexcept override;
    const DeliveryProgress& progress() const noexcept { return progress_; } // after flush/stop
    const DesktopStatistics& statistics() const noexcept {return statistics_;} // after stop/join
    MouseSubmissionTiming mouse_timing() const; // snapshot only after stop/join; bounded interval ring
    DurationTiming api_call_timing() const; // one DesktopApi::send call, not OS/game receipt
    DurationTiming observation_to_api_return_timing() const; // source callback to completed send
private:
    std::shared_ptr<DesktopApi> api_;
    bool opened_{};
    std::atomic<bool> cancelled_{};
    DeliveryProgress progress_;
    DesktopStatistics statistics_;
    bool release_owned_{};
    std::set<std::pair<core::EventKind,std::uint16_t>> held_;
    std::function<std::uint64_t()> diagnostic_clock_;
    std::array<std::uint64_t,8192> motion_intervals_{};
    std::uint64_t motion_count_{}, motion_first_{}, motion_last_{}, motion_max_{};
    std::array<std::uint64_t,8192> api_durations_{}, observation_to_api_{ };
    std::uint64_t api_count_{},api_max_{},observation_to_api_count_{},observation_to_api_max_{};
};
// One Runtime route: pad first, then desktop events in their original order.
// Prevalidate BOTH payloads before any side effect. Backend errors are fail-stop;
// accepted prefix must never be replayed. No cross-backend atomicity is promised.
class PcSession final : public SessionAdapter {
public:
    PcSession(std::shared_ptr<GamepadApi>,std::shared_ptr<DesktopApi>);
    Status open() override;
    Capabilities capabilities() const override;
    Status submit_delivery(const Delivery&) override;
    Status drain(std::chrono::milliseconds) override;
    void cancel() noexcept override;
    void close() noexcept override;
    const DeliveryProgress& progress() const noexcept { return progress_; }
private:
    GamepadSession pad_;
    DesktopSession desktop_;
    bool opened_{}, failed_{};
    DeliveryProgress progress_;
};
} // namespace mapper::platform::windows::output
