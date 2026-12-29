// runtime_fast_memory_table.h - one entry of the direct-access table.
#pragma once

#include <stdint.h>

// Offsets [first, first + span] of a region are plain memory for any width up
// to 32 bits. A closed region has first = UINT32_MAX and mask = 0.
typedef struct RuntimeFastRegion {
    uint8_t* base;
    uint32_t mask;
    uint32_t first;
    uint32_t span;
    uint32_t disturbs_idle; // the read must count as an idle-loop disturbance
} RuntimeFastRegion;
