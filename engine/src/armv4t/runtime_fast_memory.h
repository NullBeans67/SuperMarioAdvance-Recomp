// runtime_fast_memory.h - inline paths for the guest accesses that dominate
// recompiled code: EWRAM, IWRAM, VRAM and cartridge ROM reads, EWRAM/IWRAM
// writes, their cycle cost and the flag updates between them.
//
// Included at the end of runtime_arm.h, and only by the generated sources of
// a game (GBARECOMP_FAST_MEMORY, set in GbaGame.cmake). Anything these paths do
// not accept takes the ordinary out-of-line call: I/O registers, palette, OAM,
// BIOS, save memory, the cartridge GPIO window, open bus, mirrors past the end
// of a region, and every access while an override or write observer is
// installed. The table is rebuilt by runtime_refresh_fast_memory().
#pragma once

#include <stdint.h>

#include "runtime_fast_memory_table.h"

GBARECOMP_RT_DATA RuntimeFastRegion g_runtime_fast_read[256];  // by address bits 24-31
GBARECOMP_RT_DATA RuntimeFastRegion g_runtime_fast_write[256];

#define GBARECOMP_FAST_READ(name, type, slow)                                   \
    static inline type name(uint32_t addr) {                                    \
        const RuntimeFastRegion* r = &g_runtime_fast_read[addr >> 24];          \
        const uint32_t off = addr & r->mask;                                    \
        if (__builtin_expect(off - r->first <= r->span, 1)) {                   \
            type v;                                                             \
            if (__builtin_expect(r->disturbs_idle, 0)) ++g_idle_disturb_epoch;  \
            __builtin_memcpy(&v, r->base + off, sizeof v);                                \
            return v;                                                           \
        }                                                                       \
        return slow(addr);                                                      \
    }
#define GBARECOMP_FAST_WRITE(name, type, slow)                                  \
    static inline void name(uint32_t addr, type v) {                            \
        const RuntimeFastRegion* r = &g_runtime_fast_write[addr >> 24];         \
        const uint32_t off = addr & r->mask;                                    \
        if (__builtin_expect(off - r->first <= r->span, 1)) {                   \
            __builtin_memcpy(r->base + off, &v, sizeof v);                                \
            ++g_idle_disturb_epoch;                                             \
            return;                                                             \
        }                                                                       \
        slow(addr, v);                                                          \
    }

GBARECOMP_FAST_READ(runtime_fast_read_u32, uint32_t, bus_read_u32)
GBARECOMP_FAST_READ(runtime_fast_read_u16, uint16_t, bus_read_u16)
GBARECOMP_FAST_READ(runtime_fast_read_u8, uint8_t, bus_read_u8)
GBARECOMP_FAST_WRITE(runtime_fast_write_u32, uint32_t, bus_write_u32)
GBARECOMP_FAST_WRITE(runtime_fast_write_u16, uint16_t, bus_write_u16)
GBARECOMP_FAST_WRITE(runtime_fast_write_u8, uint8_t, bus_write_u8)

// gba::waits_access_cycles over the live table. Regions 0Eh/0Fh (SRAM) and
// addresses above 0FFFFFFFh stay out of line.
static inline uint32_t runtime_fast_mem_cycles(uint32_t addr, uint32_t width,
                                               uint32_t sequential) {
    const uint32_t region = addr >> 24;
    if (__builtin_expect(region >= 0xEu, 0))
        return runtime_mem_cycles(addr, width, sequential);
    if (width == 4u)
        return 1u + (sequential ? g_runtime_waits.s32[region] : g_runtime_waits.n32[region]);
    return 1u + (sequential ? g_runtime_waits.s16[region] : g_runtime_waits.n16[region]);
}

// Same results as arm_set_nz* in runtime_arm.cpp. CPSR keeps N, Z, C and V in
// bits 31, 30, 29 and 28.
static inline void runtime_fast_flags(uint32_t clear, uint32_t r, uint32_t cv) {
    g_cpu.cpsr = (g_cpu.cpsr & ~clear) | (r & 0x80000000u) |
                 ((uint32_t)(r == 0u) << 30) | cv;
}
static inline void runtime_fast_set_nz(uint32_t r) {
    runtime_fast_flags(0xC0000000u, r, 0u);
}
static inline void runtime_fast_set_nzc_logic(uint32_t r, uint32_t carry) {
    runtime_fast_flags(0xE0000000u, r, (uint32_t)(carry != 0u) << 29);
}
static inline void runtime_fast_set_nzcv_add(uint32_t a, uint32_t b, uint32_t r) {
    runtime_fast_flags(0xF0000000u, r, ((uint32_t)(r < a) << 29) |
                       (((~(a ^ b) & (a ^ r)) >> 31) << 28));
}
static inline void runtime_fast_set_nzcv_sub(uint32_t a, uint32_t b, uint32_t r) {
    runtime_fast_flags(0xF0000000u, r, ((uint32_t)(a >= b) << 29) |
                       ((((a ^ b) & (a ^ r)) >> 31) << 28));
}

#define bus_read_u32(addr) runtime_fast_read_u32(addr)
#define bus_read_u16(addr) runtime_fast_read_u16(addr)
#define bus_read_u8(addr) runtime_fast_read_u8(addr)
#define bus_write_u32(addr, value) runtime_fast_write_u32(addr, value)
#define bus_write_u16(addr, value) runtime_fast_write_u16(addr, value)
#define bus_write_u8(addr, value) runtime_fast_write_u8(addr, value)
#define runtime_mem_cycles(addr, width, seq) runtime_fast_mem_cycles(addr, width, seq)
#define arm_set_nz(r) runtime_fast_set_nz(r)
#define arm_set_nzc_logic(r, carry) runtime_fast_set_nzc_logic(r, carry)
#define arm_set_nzcv_add(a, b, r) runtime_fast_set_nzcv_add(a, b, r)
#define arm_set_nzcv_sub(a, b, r) runtime_fast_set_nzcv_sub(a, b, r)
