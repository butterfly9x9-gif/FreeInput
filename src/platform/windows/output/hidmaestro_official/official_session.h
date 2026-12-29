#pragma once
#include "output/live/report.h"
#include "output/runtime.h"
#include "contracts/hid_semantics.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace mapper::platform::windows::output::official {
struct CatalogEntry {
    std::string id, type, backend, name;
    bool deployable{};
    unsigned buttons{}, axes{};
    bool hat{};
};
// The DLL is the NativeAOT build of the pinned, unmodified official SDK.
// Catalog and descriptor methods never instantiate HMContext.
class Bridge {
public:
    explicit Bridge(const std::filesystem::path& dll,const std::filesystem::path& custom_dir={});
    ~Bridge();
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
    std::vector<CatalogEntry> catalog() const;
    std::vector<std::uint8_t> descriptor(std::size_t index) const;
    int can_control(std::size_t index,std::uint16_t page,std::uint16_t usage,int kind) const;
    int open(int slot,const std::string& id,const std::string& custom_dir,bool authorized) const;
    using Field=mapper::output::live::Field;
    using SensorSample=mapper::output::live::SensorSample;
    int submit(int slot,const std::vector<Field>& fields,const std::vector<SensorSample>& samples={},bool reset_motion_history=false) const;
    int close(int slot) const;
    void feedback_sink(void (*sink)(int,std::uint8_t,std::uint8_t,void*),void* context) const;
    struct FeedbackCounts { std::int64_t raw{},decoded{},converted{}; };
    FeedbackCounts feedback_counts() const;
    std::string last_error() const;
    std::string motion_status(int slot) const;
private:
    void* module_{};
    int (*count_)(){};
    int (*catalog_directory_)(const char*){};
    int (*entry_)(int,char*,int){};
    int (*descriptor_)(int,std::uint8_t*,int){};
    int (*can_control_)(int,std::uint16_t,std::uint16_t,int){};
    int (*open_)(int,const char*,const char*,int){};
    int (*submit_)(int,const Field*,int,const SensorSample*,int,int){};
    int (*close_)(int){};
    int (*last_error_)(char*,int){};
    int (*motion_status_)(int,char*,int){};
    int (*feedback_sink_)(void (*)(int,std::uint8_t,std::uint8_t,void*),void*){};
    int (*feedback_snapshot_)(std::int64_t*,std::int64_t*,std::int64_t*){};
};
class Session final : public mapper::output::SessionAdapter {
public:
    Session(std::shared_ptr<Bridge>,std::string profile,std::string custom_dir,int slot,bool maintenance_authorized,
        std::vector<core::HidOutputValue> required_targets={},std::string mapping_detail={});
    mapper::output::Status inspect(); // descriptor/binding only; no HMContext or device
    mapper::output::Status open() override;
    mapper::output::Capabilities capabilities() const override;
    mapper::output::Status submit_delivery(const mapper::output::Delivery&) override;
    mapper::output::Status inspect_targets(const std::vector<core::HidOutputValue>&) const override;
    mapper::output::Status drain(std::chrono::milliseconds) override;
    void cancel() noexcept override;
    void close() noexcept override;
    std::string diagnostic() const {return error_;}
    const std::string& motion_summary() const noexcept {return motion_summary_;}
    int slot() const noexcept {return slot_;}
private:
    std::shared_ptr<Bridge> bridge_;
    std::string profile_,custom_dir_,error_,mapping_detail_;
    std::string motion_summary_;
    int slot_{};
    bool authorized_{},opened_{},cancelled_{};
    std::string type_;
    std::size_t catalog_index_{};
    mapper::input::HidInputDescription description_;
    std::vector<core::HidOutputValue> required_targets_;
    std::vector<Bridge::Field> convert(const core::UnifiedOutputFrame&) const;
    std::vector<Bridge::SensorSample> convert_samples(const core::UnifiedOutputFrame&) const;
};
// One formal App Output route may own several official SDK instances. A
// delivery is split by explicit target slot; no physical input identity is
// inferred from, or copied into, the output profile.
class GroupSession final : public mapper::output::SessionAdapter {
public:
    explicit GroupSession(std::vector<std::shared_ptr<Session>> sessions);
    mapper::output::Status open() override;
    mapper::output::Capabilities capabilities() const override;
    mapper::output::Status submit_delivery(const mapper::output::Delivery&) override;
    mapper::output::Status inspect_targets(const std::vector<core::HidOutputValue>&) const override;
    mapper::output::Status drain(std::chrono::milliseconds) override;
    void cancel() noexcept override;
    void close() noexcept override;
    std::string diagnostic() const;
    std::string motion_summary() const;
private:
    std::vector<std::shared_ptr<Session>> sessions_;
    bool opened_{};
};
}
