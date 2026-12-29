#pragma once
#include "gba_bus.h"
#include <array>
#include <cstdint>
#include <cstring>
#include "runtime_arm.h"
namespace gba { class GbaBus; }
namespace gbarecomp {
// Classify only; never execute or interpret guest semantics. Unknown/device
// accesses terminate a native slice before the instruction's effects begin.
// What one opcode needs from the live registers, decoded once.
struct MultiplayerSliceRule {
    enum Kind : std::uint8_t { Unknown, Safe, Unsafe, Memory, Block };
    std::uint32_t word=0, imm=0;
    Kind kind=Unknown;
    std::uint8_t rn=0, rm=0, shift=0;
    bool load=false, add=false, by_register=false, pre=false;
};
extern std::array<MultiplayerSliceRule,65536> g_multiplayer_thumb_rules;
inline bool multiplayer_plain_memory(std::uint32_t lo,std::uint32_t hi,bool load) {
    if (hi<lo) return false;
    if (lo>=0x02000000 && hi<0x04000000) return true;
    if (lo>=0x05000000 && hi<0x08000000) return true;
    // Conservative cartridge subset: no GPIO, EEPROM, save or unmapped bus.
    return load && lo>=0x08000100 && hi<0x0a000000;
}
// The complete check, for every mode and region.
bool multiplayer_slice_check(const gba::GbaBus&,const ArmCpuState&);
// Cartridge Thumb code, which is nearly all of a game, without a call.
inline bool multiplayer_slice_safe(const gba::GbaBus& bus,const ArmCpuState& cpu) {
    const auto pc=cpu.R[15], off=pc&0x01ffffffu;
    if ((cpu.cpsr&CPSR_T_BIT) && pc>=0x08000000u && pc<0x0e000000u && !(pc&1u) && bus.rom_ptr() && off+2u<=bus.rom_size()) {
        std::uint16_t word; std::memcpy(&word,bus.rom_ptr()+off,2);
        if (word<0x4800u) return true;
        const auto& r=g_multiplayer_thumb_rules[word];
        if (r.kind==MultiplayerSliceRule::Safe) return true;
        if (r.kind==MultiplayerSliceRule::Memory && r.rn!=15) {
            const auto base=cpu.R[r.rn], at=r.by_register ? cpu.R[r.rm]<<r.shift : r.imm;
            const auto address=(r.pre ? (r.add ? base+at : base-at) : base)&~3u;
            return multiplayer_plain_memory(address,address+3u,r.load);
        }
    }
    return multiplayer_slice_check(bus,cpu);
}
}
