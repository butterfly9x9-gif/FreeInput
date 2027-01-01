#pragma once
#include "config/filter_package.h"
#include <atomic>

namespace mapper::app::filters {
using namespace core::filters;
using config::filters::Package;
enum class Failure { None,Script,Output,Memory,Budget,Missing,Invalid };
using Alarm=std::atomic<Failure>;
std::unique_ptr<Processor> instantiate(const Package&,const Parameters&,int,std::shared_ptr<Alarm>,const Curves& curves={});
void validate(const Package&);
}
