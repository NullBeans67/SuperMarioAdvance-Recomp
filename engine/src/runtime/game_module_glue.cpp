// Compiled together with the translated code on the player's PC.
#include "game_module.h"

extern "C" const DispatchEntry kDispatchTable[];
extern "C" const unsigned kDispatchTableLen;
extern "C" const DispatchEntry kBiosDispatchTable[];
extern "C" const unsigned kBiosDispatchTableLen;

// The library has no C runtime of its own (nothing to install, nothing to link),
// so the registrations the translated code makes at start-up are run here.
typedef void (*Constructor)(void);
extern "C" Constructor __CTOR_LIST__[];

extern "C" __declspec(dllexport) const GbaGameModule* gbarecomp_game_module(void) {
    static const GbaGameModule module = {GBARECOMP_GAME_MODULE_ABI, GBARECOMP_GAME_MODULE_KEY,
        kDispatchTable, kDispatchTableLen, kBiosDispatchTable, kBiosDispatchTableLen};
    static bool started = false;
    if (!started) {
        started = true;
        unsigned long long n = 0;
        while (__CTOR_LIST__[n + 1]) ++n;     // entry 0 is a marker
        for (; n; --n) __CTOR_LIST__[n]();
    }
    return &module;
}
