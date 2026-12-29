#pragma once
#include <string>
#include <string_view>
#include <memory>
namespace mapper::app {
// A private, incremental recorder. No source, scheduler or output permissions.
class Recorder {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit Recorder(std::string_view);
    ~Recorder();
    const std::string& description()const;
    std::string step(std::string_view);
};
std::string trace_mapping(std::string_view request);
}
