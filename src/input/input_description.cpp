#include "input/input_description.h"
#include "input/translator.h"
#include "input/hid_report_decoder.h"

namespace mapper::input {
InputDescription inspect_input(const ProtocolRegistry& registry,const ProtocolCandidate& candidate) {
    HidReportDecoder decoder;
    // A native standard descriptor is consumed directly. No FreeHid roundtrip.
    const auto match=registry.select(candidate);
    if(!match.driver)return {};
    if(match.driver->id()=="generic-hid" || candidate.source_kind==InputSourceKind::NativeState) {
        if(!candidate.hid_description || !decoder.configure(*candidate.hid_description))return {};
    } else {
        const auto bytes=freehid::describe_input(registry,candidate);
        if(!bytes || !decoder.configure(*bytes))return {};
    }
    return {decoder.description(),decoder.frame().capabilities};
}
bool input_supports_feedback(const ProtocolRegistry& registry,const ProtocolCandidate& candidate) {
    if(candidate.source_kind==InputSourceKind::NativeState)return candidate.device.capabilities.feedback_low_high;
    return freehid::supports_low_high_feedback(registry,candidate);
}
}
