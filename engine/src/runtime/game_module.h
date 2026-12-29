#pragma once
// The library with the translated game code. It is made on the player's own PC,
// from the player's own cartridge and firmware images, and is never distributed.
#include "native_program.h"

#define GBARECOMP_GAME_MODULE_ABI 1u

struct GbaGameModule {
    unsigned abi;
    const char* key;                 // package, images and options it was made from
    const DispatchEntry* cart;
    unsigned cart_count;
    const DispatchEntry* bios;
    unsigned bios_count;
};
typedef const GbaGameModule* (*GbaGameModuleEntry)(void);   // "gbarecomp_game_module"
