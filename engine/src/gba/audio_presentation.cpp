// audio_presentation.cpp - see audio_presentation.h.
#include "audio_presentation.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace gba {

AudioPresentation::AudioPresentation(const GbaAudio& source, bool enhanced)
    : sigs_(source.shadow_sigs_), enhanced_(enhanced && !source.shadow_sigs_.empty()) {
    reset();
    if (enhanced_) saved_.resize(kDepth);
}

void AudioPresentation::reset() {
    core_ = Core{};
    core_.shadow.init(sigs_);
    queue_.clear();
    stale_ = false;
    for (auto& s : saved_) s.tick = UINT32_MAX;
}

void AudioPresentation::save(uint32_t tick) {
    if (!enhanced_) return;
    auto& s = saved_[tick % kDepth];
    s.core = core_;  // reuses the slot's buffers
    s.tick = tick;
}

void AudioPresentation::load(uint32_t tick) {
    queue_.clear();
    if (!enhanced_) { stale_ = false; return; }
    const auto& s = saved_[tick % kDepth];
    if (s.tick == tick) {
        core_ = s.core;
        stale_ = false;
        return;
    }
    ++restarts_;
    reset();
}

void AudioPresentation::driver_tick(const GbaAudio& source, uint32_t pc, bool thumb) {
    if (stale_) reset();
    if (!enhanced_ || source.sample_rate() != 65536u) return;
    // A suspended console can dispatch the same entry twice. The driver mixes
    // once per VBlank (about 1097 samples), so a near repeat is that same tick.
    if (core_.ticked && core_.cursor - core_.last_tick < 256u) return;
    core_.ticked = true;
    core_.last_tick = core_.cursor;
    core_.shadow.frame_hook(source.shadow_mem_, core_.cursor, thumb ? (pc | 1u) : pc);
}

void AudioPresentation::mix(const GbaAudio& source, uint32_t slot,
                            GbaAudio::StereoFrame canon, GbaAudio::StereoFrame psg) {
    if (stale_) reset();
    bool substitute = false;
    float left = 0.0f, right = 0.0f;
    if (enhanced_ && source.sample_rate() == 65536u) {
        std::string degraded;
        core_.shadow.render(source.shadow_mem_, source.fifo_a_.samples[slot],
                            source.fifo_b_.samples[slot], left, right, degraded);
        if (!degraded.empty()) {
            ++reverts_;
            std::fprintf(stderr, "[audio] netplay MP2K shadow DEGRADED: %s\n", degraded.c_str());
        }
        ++core_.cursor;
        substitute = core_.shadow.live();
        ++samples_;
        if (substitute) ++live_;
    }
    if (substitute) {
        canon = source.blend_shadow(psg, left, right, core_.low_pass);
    } else {
        core_.low_pass[0].primed = core_.low_pass[1].primed = false;
    }
    core_.pending[slot] = canon;
}

void AudioPresentation::commit(uint32_t samples, const uint8_t* rate_tags) {
    for (uint32_t i = 0; i < samples; ++i) queue_.push_back({core_.pending[i], rate_tags[i]});
}

void AudioPresentation::take(std::vector<int16_t>& stereo, std::vector<Block>& blocks) {
    stereo.clear();
    blocks.clear();
    if (seam_ && !queue_.empty()) {
        const int off_left = heard_.left - queue_.front().frame.left;
        const int off_right = heard_.right - queue_.front().frame.right;
        const int n = std::min<int>(kSeamFrames, static_cast<int>(queue_.size()));
        for (int i = 0; i < n; ++i) {
            const float k = 1.0f - static_cast<float>(i) / static_cast<float>(n);
            const float w = k * k * (3.0f - 2.0f * k);  // flat at both ends
            auto& f = queue_[static_cast<std::size_t>(i)].frame;
            const auto add = [w](int16_t v, int off) {
                return static_cast<int16_t>(std::clamp(v + static_cast<int>(static_cast<float>(off) * w), -32767, 32767));
            };
            f.left = add(f.left, off_left);
            f.right = add(f.right, off_right);
        }
        seam_ = false;
    }
    if (!queue_.empty()) heard_ = queue_.back().frame;
    stereo.reserve(queue_.size() * 2);
    for (const auto& q : queue_) {
        if (!q.rate_tag) continue;  // unknown rate: never guessed, as in GbaAudio
        const uint32_t rate = GbaAudio::kDefaultSampleRate << (q.rate_tag - 1u);
        if (blocks.empty() || blocks.back().rate != rate) blocks.push_back({rate, 0});
        ++blocks.back().frames;
        stereo.push_back(q.frame.left);
        stereo.push_back(q.frame.right);
    }
    queue_.clear();
}

void AudioPresentation::log_summary() const {
    if (!enhanced_ || !samples_) return;
    std::fprintf(stderr, "[audio] netplay MP2K shadow: live %.1f%% of %.1f s (replays included), "
                 "reverts %llu, restarts %llu\n",
                 100.0 * static_cast<double>(live_) / static_cast<double>(samples_),
                 static_cast<double>(samples_) / 65536.0,
                 static_cast<unsigned long long>(reverts_), static_cast<unsigned long long>(restarts_));
}

}  // namespace gba
