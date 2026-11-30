#pragma once
#include "contracts/motion_result.h"
#include <array>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

namespace mapper::app {
// Single producer on the Core executor. The callback copies a bounded value;
// CSV formatting and disk I/O run only on the writer thread.
class QuaternionDiagnosticTrace final {
public:
    struct Statistics {std::uint64_t recorded{},dropped{},max_queued{};bool write_failed{};};
    explicit QuaternionDiagnosticTrace(const std::filesystem::path&,bool anomaly_only=false);
    ~QuaternionDiagnosticTrace();
    void record(const core::quaternion_motion::Result&) noexcept;
    Statistics close() noexcept;
private:
    void writer() noexcept;
    static constexpr std::size_t capacity=32768;
    std::vector<core::quaternion_motion::Result> queue_;
    static constexpr std::size_t context=256;
    std::array<core::quaternion_motion::Result,context> history_{};
    std::size_t history_next_{},history_count_{};
    std::mutex mutex_;
    std::condition_variable ready_;
    std::ofstream output_;
    std::thread worker_;
    std::size_t head_{},tail_{},size_{};
    bool stopping_{},closed_{};
    bool anomaly_only_{};
    unsigned captures_{},post_remaining_{};
    Statistics stats_;
};
}
