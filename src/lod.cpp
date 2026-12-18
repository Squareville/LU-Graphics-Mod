#include "lod.h"
#include "client_hook.h"
#include <atomic>

namespace lu::lod {
namespace {
std::atomic<float> scale{1.f};
Select original=nullptr;

int __fastcall choose(void* ranges,void*,const Camera* camera,const void* node) {
    return select(original,ranges,camera,node,scale.load(std::memory_order_relaxed));
}

bool install() {
    // Only replace the stock NiRangeLODData selector. Other clients and
    // existing overrides retain their own selection behavior.
    auto base=clientBase();
    return base && replaceSlot(base,0x1154200,0xd24920,original,&choose);
}
} // namespace

void setDistance(unsigned percent) {
    if (percent==100) {
        scale.store(1.f,std::memory_order_relaxed);
        return;
    }
    static const bool installed=install();
    if (installed) scale.store(100.f/percent,std::memory_order_relaxed);
}
} // namespace lu::lod
