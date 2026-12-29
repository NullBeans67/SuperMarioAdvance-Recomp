// audio_presentation.h - host-only enhanced audio for one netplay console.
//
// The canonical mixer of every simulated console stays exactly as it is: its
// samples, timing and serialized state never see this class. It listens to one
// local console (GbaAudio::set_presentation), renders the MP2K shadow beside
// the canon mix and keeps its own output queue for the speakers.
//
// Rollback: the shadow has voices and a verifier of its own, so the netplay
// host saves this private state next to each snapshot (save) and returns to it
// before a replay (load). Replayed frames then advance it over the corrected
// notes and the sound continues without a restart. None of it is hashed, sent
// or stored in a checkpoint.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "gba_audio.h"

namespace gba {

class AudioPresentation {
public:
    AudioPresentation(const GbaAudio& source, bool enhanced);

    bool enhanced() const { return enhanced_; }
    // The console was replaced by a restored one; without a matching load()
    // the shadow starts over and proves itself again.
    void restored() { stale_ = seam_ = true; queue_.clear(); }
    void reset();
    void save(uint32_t tick);
    void load(uint32_t tick);
    void discard() { queue_.clear(); }

    struct Block { uint32_t rate = 0; std::size_t frames = 0; };
    // Moves everything queued into interleaved stereo and its rate runs.
    void take(std::vector<int16_t>& stereo, std::vector<Block>& blocks);
    void log_summary() const;

private:
    friend class GbaAudio;
    void driver_tick(const GbaAudio& source, uint32_t pc, bool thumb);
    void mix(const GbaAudio& source, uint32_t slot, GbaAudio::StereoFrame canon,
             GbaAudio::StereoFrame psg);
    void commit(uint32_t samples, const uint8_t* rate_tags);

    struct Core {
        Mp2kShadow shadow{};
        GbaAudio::PsgLowPass low_pass[2]{};
        uint64_t cursor = 0;
        uint64_t last_tick = 0;
        bool     ticked = false;
        GbaAudio::StereoFrame pending[GbaAudio::kMaxSamplesPerEvent]{};
    };
    struct Saved { uint32_t tick = UINT32_MAX; Core core; };
    struct Queued { GbaAudio::StereoFrame frame; uint8_t rate_tag; };
    // Replays reach a few ticks back; an older restore just starts over.
    static constexpr uint32_t kDepth = 48;

    std::vector<Mp2kSig> sigs_;
    bool enhanced_ = false, stale_ = false;
    Core core_;
    std::vector<Saved> saved_;
    std::vector<Queued> queue_;
    // A correction replaces sound the speakers already played. The next block
    // starts at the last level heard and glides to its own in about 4 ms, so
    // the change of timeline is not a click.
    static constexpr int kSeamFrames = 256;
    GbaAudio::StereoFrame heard_{};
    bool seam_ = false;
    uint64_t samples_ = 0, live_ = 0, reverts_ = 0, restarts_ = 0;
};

}  // namespace gba
