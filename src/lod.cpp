#include "lod.h"
#include "msaa.h"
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
    auto base=reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp!=0x4e9f065d || nt->OptionalHeader.SizeOfImage!=0x1718000)
        return false;
    auto slot=reinterpret_cast<void**>(base+0x1154200);
    auto expected=base+0xd24920;
    if (*slot!=expected) return false;

    // The dispatch table lives for the process lifetime, across device resets.
    HMODULE module=nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(&scale),&module)) return false;
    DWORD prior=0;
    if (!VirtualProtect(slot,sizeof *slot,PAGE_READWRITE,&prior)) return false;
    original=reinterpret_cast<Select>(expected);
    auto previous=InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(&choose),expected);
    DWORD unused=0;
    VirtualProtect(slot,sizeof *slot,prior,&unused);
    return previous==expected;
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
