#pragma once
#include "input/protocol.h"

namespace mapper::input {
// Owns only private-protocol drivers. Native HID/native OS state are host
// ingress choices and deliberately absent from the translator catalogue.
class TranslatorCatalog final {
public:
    TranslatorCatalog();
    ~TranslatorCatalog();
    TranslatorCatalog(const TranslatorCatalog&) = delete;
    TranslatorCatalog& operator=(const TranslatorCatalog&) = delete;
    void register_with(ProtocolRegistry&) const;
private:
    std::vector<std::unique_ptr<ProtocolDriver>> drivers_;
};
}
