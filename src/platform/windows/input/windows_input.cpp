#include "platform/windows/input/windows_input.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <functional>
#include <iomanip>
#include <stdexcept>
#include <unordered_set>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace mapper::platform::windows::input {
namespace {
std::mutex claims_mutex;
std::unordered_set<std::string> claimed_paths;

std::string claim_key(std::string path)
{
    std::transform(path.begin(), path.end(), path.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return path;
}

void record_control(HidReadDiagnostics* diagnostics, HidReadDiagnosticRow::Kind kind,
                    std::span<const std::uint8_t> bytes, std::uint64_t begin, int result) noexcept
{
    if (!diagnostics) return;
    HidReadDiagnosticRow row;
    row.kind = kind;
    row.thread_id = hid_diagnostic_thread_id();
    row.event_begin_ns = begin;
    row.event_end_ns = hid_diagnostic_now_ns();
    row.result = result;
    row.prefix_size = static_cast<std::uint8_t>(std::min(bytes.size(), row.prefix.size()));
    std::copy_n(bytes.begin(), row.prefix_size, row.prefix.begin());
    diagnostics->append(row);
}
}

std::uint64_t hid_diagnostic_now_ns() noexcept
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

std::uint64_t hid_diagnostic_thread_id() noexcept
{
    return static_cast<std::uint64_t>(GetCurrentThreadId());
}

HidReadDiagnostics::HidReadDiagnostics() : rows_(std::make_unique<HidReadDiagnosticRow[]>(capacity)) {}

std::size_t HidReadDiagnostics::append(const HidReadDiagnosticRow& row) noexcept
{
    const auto index = next_.fetch_add(1, std::memory_order_relaxed);
    if (index >= capacity) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        return invalid_index;
    }
    rows_[index] = row;
    return index;
}

void HidReadDiagnostics::callback(std::size_t index, std::uint64_t begin_ns,
                                  std::uint64_t end_ns) noexcept
{
    if (index == invalid_index || index >= capacity) return;
    rows_[index].callback_begin_ns = begin_ns;
    rows_[index].callback_end_ns = end_ns;
}

std::size_t HidReadDiagnostics::recorded() const noexcept
{
    return std::min(next_.load(std::memory_order_relaxed), capacity);
}

bool HidReadDiagnostics::write_csv(const std::filesystem::path& path) const
{
    if (std::filesystem::exists(path)) throw std::invalid_argument("HID read diagnostic already exists");
    std::ofstream out(path, std::ios::binary | std::ios::out);
    if (!out) return false;
    out << "kind,thread_id,read_submit_ns,read_submit_end_ns,immediate,wait_enter_ns,wait_return_ns,"
           "result_return_ns,next_submit_ns,next_submit_end_ns,next_immediate,pending_after,"
           "callback_begin_ns,callback_end_ns,event_begin_ns,event_end_ns,bytes,report_id,byte1,"
           "imu_fingerprint,os_error,result,prefix_hex\n";
    for (std::size_t i = 0, n = recorded(); i < n; ++i) {
        const auto& r = rows_[i];
        out << static_cast<unsigned>(r.kind) << ',' << r.thread_id << ','
            << r.read_submit_ns << ',' << r.read_submit_end_ns << ',' << r.immediate << ','
            << r.wait_enter_ns << ',' << r.wait_return_ns << ',' << r.result_return_ns << ','
            << r.next_submit_ns << ',' << r.next_submit_end_ns << ',' << r.next_immediate << ','
            << r.pending_after << ',' << r.callback_begin_ns << ',' << r.callback_end_ns << ','
            << r.event_begin_ns << ',' << r.event_end_ns << ',' << r.bytes << ','
            << unsigned(r.report_id) << ',' << unsigned(r.byte1) << ',' << r.imu_fingerprint << ','
            << r.os_error << ',' << r.result << ',';
        for (unsigned j = 0; j < r.prefix_size; ++j)
            out << std::hex << std::setw(2) << std::setfill('0') << unsigned(r.prefix[j]);
        out << std::dec << '\n';
    }
    out.flush();
    return static_cast<bool>(out);
}

std::vector<mapper::input::DeviceCandidate> WindowsHidDiscovery::enumerate()
{
    return api_.enumerate();
}

bool WindowsHidDiscovery::describe_input(const mapper::input::PlatformDeviceLocator& locator,
                                         mapper::input::HidInputDescription& result)
{
    return api_.describe_input(locator, result);
}

bool WindowsHidTransport::open(const mapper::input::PlatformDeviceLocator& locator)
{
    close();
    if (locator.opaque.empty()) return false;
    const auto key = claim_key(locator.opaque);
    {
        std::lock_guard lock(claims_mutex);
        if (!claimed_paths.insert(key).second) return false;
    }
    std::unique_ptr<HidEndpoint> endpoint;
    try { endpoint = api_.open(locator); }
    catch (...) { endpoint.reset(); }
    if (!endpoint) {
        std::lock_guard lock(claims_mutex);
        claimed_paths.erase(key);
        return false;
    }
    if (diagnostics_) {
        endpoint->set_read_diagnostics(diagnostics_.get());
        HidReadDiagnosticRow row;
        row.kind = HidReadDiagnosticRow::Kind::Open;
        row.thread_id = hid_diagnostic_thread_id();
        row.event_begin_ns = row.event_end_ns = hid_diagnostic_now_ns();
        diagnostics_->append(row);
    }
    claimed_locator_ = key;
    endpoint_ = std::move(endpoint);
    sequence_ = 0;
    router_.reset();
    return true;
}

void WindowsHidTransport::close() noexcept
{
    stop_receiving();
    const auto close_begin = endpoint_ && diagnostics_ ? hid_diagnostic_now_ns() : 0;
    {
        std::lock_guard lock(control_mutex_);
        if (endpoint_) endpoint_->close();
        endpoint_.reset();
    }
    if (close_begin) {
        HidReadDiagnosticRow row;
        row.kind = HidReadDiagnosticRow::Kind::Close;
        row.thread_id = hid_diagnostic_thread_id();
        row.event_begin_ns = close_begin;
        row.event_end_ns = hid_diagnostic_now_ns();
        diagnostics_->append(row);
    }
    if (!claimed_locator_.empty()) {
        std::lock_guard lock(claims_mutex);
        claimed_paths.erase(claimed_locator_);
        claimed_locator_.clear();
    }
    router_.disconnect();
}

int WindowsHidTransport::get_feature(std::span<std::uint8_t> bytes)
{
    std::lock_guard lock(control_mutex_);
    const auto begin = diagnostics_ ? hid_diagnostic_now_ns() : 0;
    const auto result = endpoint_ ? endpoint_->get_feature(bytes) : -1;
    record_control(diagnostics_.get(), HidReadDiagnosticRow::Kind::GetFeature, bytes, begin, result);
    return result;
}

int WindowsHidTransport::send_feature(std::span<const std::uint8_t> bytes)
{
    std::lock_guard lock(control_mutex_);
    const auto begin = diagnostics_ ? hid_diagnostic_now_ns() : 0;
    const auto result = endpoint_ ? endpoint_->send_feature(bytes) : -1;
    record_control(diagnostics_.get(), HidReadDiagnosticRow::Kind::SendFeature, bytes, begin, result);
    return result;
}

int WindowsHidTransport::write(std::span<const std::uint8_t> bytes)
{
    std::lock_guard lock(control_mutex_);
    const auto begin = diagnostics_ ? hid_diagnostic_now_ns() : 0;
    const auto result = endpoint_ ? endpoint_->write(bytes) : -1;
    record_control(diagnostics_.get(), HidReadDiagnosticRow::Kind::Write, bytes, begin, result);
    return result;
}

bool WindowsHidTransport::start_receiving(void* context, Receive callback)
{
    if (!endpoint_ || reader_.joinable() || !callback || !endpoint_->begin_read()) return false;
    callback_context_ = context;
    callback_ = callback;
    stopping_.store(false, std::memory_order_release);
    router_.reset();
    try { reader_ = std::thread([this] { receive_loop(); }); }
    catch (...) {
        stopping_.store(true, std::memory_order_release);
        endpoint_->cancel_read();
        router_.cancel();
        return false;
    }
    return true;
}

void WindowsHidTransport::receive_loop() noexcept
{
    while (!stopping_.load(std::memory_order_acquire)) {
        mapper::input::OwnedRawReport completed;
        const auto status = endpoint_->next(completed);
        if (stopping_.load(std::memory_order_acquire)) break;
        if (status != NextReportStatus::Report) {
            router_.disconnect();
            const auto event = status == NextReportStatus::Disconnected
                ? mapper::input::TransportEventKind::Disconnected
                : mapper::input::TransportEventKind::Error;
            try { callback_(callback_context_, {event, {}}); }
            catch (...) { /* Callback failure cannot escape the reader thread. */ }
            break;
        }
        completed.sequence = ++sequence_;
        const auto callback_begin = diagnostics_ ? hid_diagnostic_now_ns() : 0;
        const auto diagnostic_index = diagnostics_ ? endpoint_->last_read_diagnostic_index() : HidReadDiagnostics::invalid_index;
        router_.publish(completed.bytes, completed.arrival_timestamp_ns, completed.sequence);
        try {
            callback_(callback_context_, {mapper::input::TransportEventKind::Report,
                {completed.bytes, completed.arrival_timestamp_ns, completed.sequence}});
            if (diagnostics_)
                diagnostics_->callback(diagnostic_index, callback_begin, hid_diagnostic_now_ns());
        } catch (...) {
            if (diagnostics_)
                diagnostics_->callback(diagnostic_index, callback_begin, hid_diagnostic_now_ns());
            router_.disconnect();
            stopping_.store(true, std::memory_order_release);
            endpoint_->cancel_read();
            break;
        }
    }
}

void WindowsHidTransport::stop_receiving() noexcept
{
    stopping_.store(true, std::memory_order_release);
    router_.cancel();
    if (endpoint_) endpoint_->cancel_read();
    if (reader_.joinable() && reader_.get_id() != std::this_thread::get_id()) reader_.join();
}

bool WindowsHidTransport::arm_report_wait() { return reader_.joinable() && router_.arm(); }

mapper::input::ReportWaitStatus WindowsHidTransport::wait_next_report(
    mapper::input::OwnedRawReport& report, std::uint32_t timeout_ms)
{
    return router_.wait_next(report, timeout_ms);
}

void WindowsHidTransport::finish_report_wait() noexcept { router_.finish(); }
void WindowsHidTransport::cancel_report_wait() noexcept { router_.cancel(); }

} // namespace mapper::platform::windows::input
