#pragma once
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace mapper::core::workspace {
// A lease holds exclusive access from load through publication. None of the
// planner, editor or journal needs to know an OS path or locking primitive.
struct Lease {
    virtual ~Lease() = default;
    virtual std::optional<std::string> read(bool backup) = 0;
    virtual int recovery_revision(int minimum) = 0;
    virtual void publish(std::string_view bytes, bool recovering) = 0;
};
std::unique_ptr<Lease> open_directory(std::string_view utf8);
}
