#include "multiplayer_slice.h"
#include "arm_decode.h"
#include "thumb_decode.h"
#include "gba_bus.h"
#include <cstring>
#include <array>

namespace gbarecomp {
std::array<MultiplayerSliceRule,65536> g_multiplayer_thumb_rules;
namespace {
using Rule=MultiplayerSliceRule;
constexpr auto plain_memory=multiplayer_plain_memory;
auto& thumb_rules=g_multiplayer_thumb_rules;
bool opcode(const gba::GbaBus& b,std::uint32_t pc,bool thumb,std::uint32_t& word) {
    const auto width=thumb ? 2u : 4u;
    const std::uint8_t* bytes=nullptr; std::uint32_t off=0;
    if (pc<0x4000 && pc+width<=0x4000 && b.bios() && b.bios()->loaded()) {
        word=thumb ? b.bios()->read16(pc) : b.bios()->read32(pc); return true;
    }
    if (pc>=0x02000000 && pc<0x03000000) { bytes=b.ewram_ptr(); off=pc&0x3ffff; }
    else if (pc>=0x03000000 && pc<0x04000000) { bytes=b.iwram_ptr(); off=pc&0x7fff; }
    else if (pc>=0x08000000 && pc<0x0e000000) {
        off=pc&0x01ffffff;
        if (!b.rom_ptr() || off+width>b.rom_size()) return false;
        bytes=b.rom_ptr();
    }
    if (!bytes || pc&(width-1)) return false;
    word=0; for (unsigned i=0;i<width;++i) word|=std::uint32_t(bytes[off+i])<<(i*8);
    return true;
}
Rule make_rule(const armv4t::Instr& i,std::uint32_t word) {
    using namespace armv4t;
    Rule r; r.word=word; r.kind=Rule::Unsafe;
    if (i.is_undefined) return r;
    switch (i.op) {
    case IrOp::LDR: case IrOp::LDRB: case IrOp::LDRH: case IrOp::LDRSB: case IrOp::LDRSH:
    case IrOp::STR: case IrOp::STRB: case IrOp::STRH: {
        r.load=i.op!=IrOp::STR && i.op!=IrOp::STRB && i.op!=IrOp::STRH;
        r.rn=i.mem.rn; r.imm=i.mem.imm_offset; r.add=i.mem.add; r.pre=i.mem.pre_indexed;
        if (i.mem.by_register) {
            const auto& shift=i.mem.reg_offset;
            if (shift.by_register || shift.type!=ShiftType::LSL || shift.imm_or_rs>4) return r;
            r.by_register=true; r.rm=shift.rm; r.shift=static_cast<std::uint8_t>(shift.imm_or_rs);
        }
        r.kind=Rule::Memory; return r;
    }
    case IrOp::LDM: case IrOp::STM:
        r.rn=i.block.rn; r.load=i.op==IrOp::LDM; r.kind=Rule::Block; return r;
    case IrOp::AND: case IrOp::EOR: case IrOp::SUB: case IrOp::RSB:
    case IrOp::ADD: case IrOp::ADC: case IrOp::SBC: case IrOp::RSC:
    case IrOp::TST: case IrOp::TEQ: case IrOp::CMP: case IrOp::CMN:
    case IrOp::ORR: case IrOp::MOV: case IrOp::BIC: case IrOp::MVN:
    case IrOp::B: case IrOp::BL: case IrOp::BX: case IrOp::BL_prefix: case IrOp::BL_suffix:
    case IrOp::MUL: case IrOp::MLA: case IrOp::UMULL: case IrOp::UMLAL: case IrOp::SMULL: case IrOp::SMLAL:
    case IrOp::MRS: case IrOp::MSR:
        r.kind=Rule::Safe; return r;
    default: return r;
    }
}
std::array<Rule,8192> arm_rules; // direct-mapped by opcode word
}
bool multiplayer_slice_check(const gba::GbaBus& bus,const ArmCpuState& cpu) {
    const auto pc=cpu.R[15]; const bool thumb=cpu.cpsr&CPSR_T_BIT;
    std::uint32_t word;
    // Actual bytes first, so RAM code changes and different cartridges stay isolated.
    if (thumb && pc>=0x08000000 && pc<0x0e000000 && !(pc&1) && bus.rom_ptr() && (pc&0x01ffffff)+2<=bus.rom_size()) {
        std::uint16_t half; std::memcpy(&half,bus.rom_ptr()+(pc&0x01ffffff),2); word=half;
    } else if (!opcode(bus,pc,thumb,word)) return false;
    // Thumb formats 1..5 contain only ALU/register/branch operations.
    if (thumb && word < 0x4800u) return true;
    // Classification depends on opcode bits and live registers, never on the PC.
    auto& r=thumb ? thumb_rules[word] : arm_rules[(word*0x9e3779b1u)>>19];
    if (r.kind==Rule::Unknown || r.word!=word)
        r=make_rule(thumb ? armv4t::ThumbDecoder::decode(static_cast<std::uint16_t>(word),0) : armv4t::ArmDecoder::decode(word,0),word);
    if (r.kind==Rule::Safe) return true;
    if (r.kind==Rule::Unsafe) return false;
    const auto reg=[&](unsigned n) { return n==15 ? pc+(thumb ? 4u : 8u) : cpu.R[n]; };
    auto base=reg(r.rn);
    if (r.kind==Rule::Block) return base>=64 && plain_memory(base-64,base+64,r.load);
    if (thumb && r.rn==15) base&=~3u;
    const auto off=r.by_register ? reg(r.rm)<<r.shift : r.imm;
    const auto address=r.pre ? (r.add ? base+off : base-off) : base;
    // Cover byte, halfword, aligned-word and signed-unaligned accesses.
    return plain_memory(address&~3u,(address&~3u)+3,r.load);
}
}
