#pragma once
#include "msaa.h"

namespace lu {
inline BYTE* clientBase() {
    auto base=reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp!=0x4e9f065d || nt->OptionalHeader.SizeOfImage!=0x1718000)
        return nullptr;
    return base;
}

template<class Fn>
bool replaceSlot(BYTE* base,unsigned table,unsigned function,Fn& original,Fn replacement) {
    auto slot=reinterpret_cast<void**>(base+table);
    auto expected=base+function;
    if (*slot!=expected) return false;

    // The dispatch table lives for the process lifetime, across device resets.
    HMODULE module=nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(replacement),&module)) return false;
    DWORD prior=0;
    if (!VirtualProtect(slot,sizeof *slot,PAGE_READWRITE,&prior)) return false;
    original=reinterpret_cast<Fn>(expected);
    auto previous=InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(replacement),expected);
    DWORD unused=0;
    VirtualProtect(slot,sizeof *slot,prior,&unused);
    return previous==expected;
}
} // namespace lu
