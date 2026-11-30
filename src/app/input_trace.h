#pragma once
#include "input/input.h"
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mapper::app {
// Opt-in PC diagnostic. The input callback only copies bounded records;
// formatting and file I/O happen on the dedicated writer thread.
class InputTrace final {
public:
    enum class Kind { Buttons, Axes, Touch, Imu, All, Capture };
    struct Statistics { std::uint64_t recorded{}, dropped{}, max_queued{}; bool write_failed{}; };
    InputTrace(const std::filesystem::path&, std::string stage, Kind);
    ~InputTrace();
    InputTrace(const InputTrace&)=delete;
    InputTrace& operator=(const InputTrace&)=delete;
    void record(const input::UnifiedPhysicalInputFrame&) noexcept;
    bool set_stage(std::string stage, Kind kind); // diagnostic owner thread only
    Statistics close() noexcept;
private:
    struct Row {
        std::uint8_t stage{};
        std::uint64_t sequence{},arrival_ns{},sample_ns{},measurement_ns{},measurement_segment{};
        std::int64_t logical{},logical_min{},logical_max{};
        std::uint32_t unit{};
        std::uint16_t collection{},ordinal{},usage_page{},usage{};
        std::uint32_t field_index{};
        std::uint16_t vendor_id{},product_id{};
        std::uint8_t report_id{},origin{},timing{};
        std::int8_t exponent{};
        bool valid{},unit_known{},exponent_known{},physical_known{},measurement_known{};
        double physical{};
        char edge{'='};
    };
    void enqueue(Row) noexcept;
    void writer() noexcept;
    static constexpr std::size_t capacity=32768;
    static constexpr std::size_t edge_capacity=65536;
    std::vector<Row> queue_;
    std::vector<std::int64_t> last_buttons_;
    std::vector<std::int64_t> last_capture_values_;
    const input::HidInputDescription* capture_description_{};
    std::vector<std::string> capture_paths_;
    std::atomic<bool> capture_metadata_failed_{};
    std::mutex mutex_;
    std::condition_variable ready_;
    std::ofstream output_;
    std::thread worker_;
    struct Stage {std::string name;Kind kind{Kind::All};};
    std::array<Stage,64> stages_{};
    std::atomic<std::uint8_t> current_stage_{};
    std::uint8_t stage_count_{1};
    std::size_t head_{},tail_{},size_{};
    bool stopping_{},closed_{};
    Statistics stats_;
};
}
