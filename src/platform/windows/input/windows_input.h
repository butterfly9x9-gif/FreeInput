#pragma once

#include "input/input.h"
#include "input/report_router.h"
#include "input/protocol.h"

#include <atomic>
#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mapper::platform::windows::input {

enum class NextReportStatus : std::uint8_t { Report, Cancelled, Disconnected, Error };

// Optional M1-only read timing. Fixed storage is allocated before the reader
// starts; no file or console I/O occurs on a report/control callback.
struct HidReadDiagnosticRow {
    enum class Kind : std::uint8_t { Report, ReadError, Open, Close, Cancel, GetFeature, SendFeature, Write };
    Kind kind{Kind::Report};
    std::uint64_t thread_id{};
    std::uint64_t read_submit_ns{}, read_submit_end_ns{};
    std::uint64_t wait_enter_ns{}, wait_return_ns{}, result_return_ns{};
    std::uint64_t next_submit_ns{}, next_submit_end_ns{};
    std::uint64_t callback_begin_ns{}, callback_end_ns{};
    std::uint64_t event_begin_ns{}, event_end_ns{};
    std::uint32_t bytes{}, os_error{};
    std::int32_t result{};
    std::uint8_t report_id{}, byte1{}, prefix_size{};
    bool immediate{}, next_immediate{}, pending_after{};
    std::uint64_t imu_fingerprint{};
    std::array<std::uint8_t, 16> prefix{};
};

class HidReadDiagnostics final {
public:
    static constexpr std::size_t capacity = 16384;
    static constexpr std::size_t invalid_index = std::numeric_limits<std::size_t>::max();
    HidReadDiagnostics();
    std::size_t append(const HidReadDiagnosticRow&) noexcept;
    void callback(std::size_t, std::uint64_t begin_ns, std::uint64_t end_ns) noexcept;
    std::size_t recorded() const noexcept;
    std::size_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }
    // Call only after the DeviceRuntime/reader/control workers have stopped.
    bool write_csv(const std::filesystem::path&) const;
private:
    std::unique_ptr<HidReadDiagnosticRow[]> rows_;
    std::atomic<std::size_t> next_{0}, dropped_{0};
};

std::uint64_t hid_diagnostic_now_ns() noexcept;
std::uint64_t hid_diagnostic_thread_id() noexcept;

// The OS boundary is injectable for deterministic platform tests. The real
// implementation owns one overlapped ReadFile handle and re-arms before next()
// returns a completed report to the source-driven dispatch thread.
struct HidEndpoint {
    virtual ~HidEndpoint() = default;
    virtual bool begin_read() = 0;
    virtual NextReportStatus next(mapper::input::OwnedRawReport&) = 0;
    virtual void cancel_read() noexcept = 0;
    virtual int get_feature(std::span<std::uint8_t>) = 0;
    virtual int send_feature(std::span<const std::uint8_t>) = 0;
    virtual int write(std::span<const std::uint8_t>) = 0;
    virtual void close() noexcept = 0;
    virtual void set_read_diagnostics(HidReadDiagnostics*) noexcept {}
    virtual std::size_t last_read_diagnostic_index() const noexcept { return HidReadDiagnostics::invalid_index; }
};

struct HidApi {
    virtual ~HidApi() = default;
    virtual std::vector<mapper::input::DeviceCandidate> enumerate() = 0;
    virtual std::unique_ptr<HidEndpoint> open(const mapper::input::PlatformDeviceLocator&) = 0;
    // Optional read-only HID field metadata query. No reader or protocol is
    // created; platform-specific capability types remain behind this edge.
    virtual bool describe_input(const mapper::input::PlatformDeviceLocator&,
                                mapper::input::HidInputDescription&) { return false; }
};

class WindowsHidDiscovery final : public mapper::input::DeviceDiscovery {
public:
    explicit WindowsHidDiscovery(HidApi& api) : api_(api) {}
    std::vector<mapper::input::DeviceCandidate> enumerate() override;
    bool describe_input(const mapper::input::PlatformDeviceLocator&,
                        mapper::input::HidInputDescription&);
private:
    HidApi& api_;
};

// One interface locator, one OS input reader. A process-wide locator claim
// rejects a second transport for the same HID interface, including a second
// instance of this class. Feature/output calls use the endpoint's separate
// control handle; only next() ever reads input from the OS.
class WindowsHidTransport final : public mapper::input::DeviceTransport {
public:
    explicit WindowsHidTransport(HidApi& api) : api_(api) {}
    ~WindowsHidTransport() override { close(); }
    WindowsHidTransport(const WindowsHidTransport&) = delete;
    WindowsHidTransport& operator=(const WindowsHidTransport&) = delete;

    bool open(const mapper::input::PlatformDeviceLocator&) override;
    void close() noexcept override;
    int get_feature(std::span<std::uint8_t>) override;
    int send_feature(std::span<const std::uint8_t>) override;
    int write(std::span<const std::uint8_t>) override;
    bool start_receiving(void* context, Receive callback) override;
    void stop_receiving() noexcept override;
    bool arm_report_wait() override;
    mapper::input::ReportWaitStatus wait_next_report(mapper::input::OwnedRawReport&,
                                                      std::uint32_t timeout_ms) override;
    void finish_report_wait() noexcept override;
    void cancel_report_wait() noexcept override;
    // Configure only before open/start; the normal product path leaves this null.
    void set_read_diagnostics(std::shared_ptr<HidReadDiagnostics> diagnostics) noexcept {
        diagnostics_ = std::move(diagnostics);
    }

private:
    void receive_loop() noexcept;
    HidApi& api_;
    std::unique_ptr<HidEndpoint> endpoint_;
    std::string claimed_locator_;
    mapper::input::ReportRouter router_;
    std::mutex control_mutex_;
    std::thread reader_;
    std::atomic<bool> stopping_{false};
    void* callback_context_{};
    Receive callback_{};
    std::uint64_t sequence_{};
    std::shared_ptr<HidReadDiagnostics> diagnostics_;
};

// No enumeration or device I/O occurs when constructed. A diagnostic tool may
// explicitly enumerate candidates; it does not choose a protocol driver.
std::unique_ptr<HidApi> make_win32_hid_api();

} // namespace mapper::platform::windows::input
