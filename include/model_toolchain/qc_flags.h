#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
namespace model_toolchain {
struct QcHeaderFlag { const char* command; std::uint32_t bit; };
inline constexpr std::array<QcHeaderFlag,9> qcHeaderFlags{{
    {"$opaque",0x4}, {"$mostlyopaque",0x8}, {"$obsolete",0x200},
    {"$staticprop",0x10}, {"$noforcedfade",0x800}, {"$forcephonemecrossfade",0x1000},
    {"$ambientboost",0x10000}, {"$donotcastshadows",0x20000},
    {"$casttextureshadows",0x40000}
}};
inline constexpr std::uint32_t qcHeaderFlagMask=[] {
    std::uint32_t mask=0x2000; // $constantdirectionallight requires a scalar argument.
    for(const auto& entry:qcHeaderFlags) mask|=entry.bit;
    return mask;
}();
inline bool apply_qc_header_flag(const std::string& command,std::uint32_t& flags) {
    for(const auto& entry:qcHeaderFlags) if(command==entry.command) {
        if(entry.bit==0x4) flags=(flags|0x4u)&~0x8u;
        else if(entry.bit!=0x8 || !(flags&0x4)) flags|=entry.bit;
        return true;
    }
    return false;
}
inline void validate_qc_header_flags(std::uint32_t flags) {
    if((flags&~qcHeaderFlagMask) || ((flags&0xcu)==0xcu))
        throw std::runtime_error("header flags outside experimental QC profile");
}
}
