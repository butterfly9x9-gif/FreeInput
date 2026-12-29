#include "core/workspace/resolver.h"
#include <array>
#include <bit>
#include <iostream>
#include <stdexcept>

namespace {
using namespace mapper::core::workspace;
using Masks=std::array<unsigned,4>;
void verify(const Masks& options, unsigned reserved) {
    Requests graph;
    for (unsigned i=0;i<4;++i) for (unsigned j=0;j<4;++j)
        if (options[i] & (1u<<j)) graph[std::to_string(i)].insert(std::to_string(j));
    const auto solution=solve(graph,reserved?Resources{"0"}:Resources{});

    // Independent oracle: intersect all maximum-cardinality assignments.
    // 0 is unmatched. Each resource is represented by its bit.
    int maximum=-1;
    Masks intersection{}, current{};
    auto enumerate=[&](auto&& self,unsigned i,unsigned taken,int size) -> void {
        if (i==4) {
            if (size>maximum) { maximum=size; intersection=current; }
            else if (size==maximum) for (int k=0;k<4;++k) intersection[k]&=current[k];
            return;
        }
        current[i]=0;
        self(self,i+1,taken,size);
        for (unsigned left=options[i]&~taken;left;left&=left-1) {
            auto bit=left&(~left+1);
            current[i]=bit;
            self(self,i+1,taken|bit,size+1);
        }
    };
    enumerate(enumerate,0,reserved,0);
    for (unsigned i=0;i<4;++i) {
        auto forced=intersection[i]?std::to_string(std::countr_zero(intersection[i])):"";
        if (solution.at(std::to_string(i)).selected!=forced)
            throw std::runtime_error("forced edge differs from exhaustive matching");
    }
}
}
int main() {
    std::vector<unsigned> masks;
    for (unsigned m=0;m<16;++m) if (std::popcount(m)>=2) masks.push_back(m);
    unsigned count=0;
    for (auto a:masks) for (auto b:masks) for (auto c:masks) for (auto d:masks)
        for (unsigned reserved:{0u,1u}) { verify({a,b,c,d},reserved); ++count; }
    std::cout<<count<<" independent maximum matching checks\n";
    return count==29282?0:1;
}
