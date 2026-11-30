#pragma once
#include "core/core.h"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
namespace mapper::config {
struct ProfileInputSource {
    std::uint64_t instance{};
    std::string physical_id, driver;
};
struct ProfileFeedbackRoute {
    int slot{};
    std::uint64_t source_instance{};
};
struct ProfileVirtualOutput {
    int slot{};
    std::string profile_id;
};
// Immutable validated configuration. GUI/CLI share the same parse/compile/save service.
class ProfileDocument {
public:
    static ProfileDocument parse(std::string_view);
    static ProfileDocument load(const std::filesystem::path&);
    void save(const std::filesystem::path&) const;
    const core::CompiledPlan& plan() const noexcept {return plan_;}
    const std::string& id() const noexcept {return id_;}
    const std::string& name() const noexcept {return name_;}
    const std::string& json() const noexcept {return json_;}
    const std::vector<ProfileInputSource>& input_sources() const noexcept {return input_sources_;}
    const std::vector<ProfileFeedbackRoute>& feedback_routes() const noexcept {return feedback_routes_;}
    const std::vector<ProfileVirtualOutput>& virtual_outputs() const noexcept {return virtual_outputs_;}
    void validate_capabilities(const input::DeviceCapabilities&) const;
private:
    ProfileDocument(std::string,std::string,std::string,core::CompiledPlan,
        std::vector<ProfileInputSource>,std::vector<ProfileFeedbackRoute>,std::vector<ProfileVirtualOutput>);
    std::string id_,name_,json_;
    core::CompiledPlan plan_;
    std::vector<ProfileInputSource> input_sources_;
    std::vector<ProfileFeedbackRoute> feedback_routes_;
    std::vector<ProfileVirtualOutput> virtual_outputs_;
};
class ProfileService {
public:
    using Apply=std::function<void(const ProfileDocument&)>; // rejection throws; no parallel Mapping runtime
    void select(ProfileDocument,const Apply&);
    void reload(const std::filesystem::path&,const Apply&);
    void save(const std::filesystem::path&) const;
    const std::optional<ProfileDocument>& current() const noexcept {return current_;}
private:
    std::optional<ProfileDocument> current_;
};
}
