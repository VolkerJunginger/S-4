// SPDX-License-Identifier: MIT
#pragma once
#include "sample_browser/native/sample_file.hpp"

namespace esc_dsp {

// Import is limited to the native recording capacity. Repeat short files so
// the original interpolation and grain-size bounds remain valid.
struct GrainSample {
    cornflakes::SampleFile pcm;

    unsigned length(unsigned rate, unsigned capacity) const {
        return std::min(capacity, unsigned((pcm.left.size() * uint64_t(rate) + 47999) / 48000));
    }

    void nextDryFrame(unsigned& cursor, unsigned begin, unsigned end, float (&frame)[2]) const {
        frame[0] = std::clamp(pcm.left[cursor], -1.f, 1.f);
        frame[1] = std::clamp(pcm.right[cursor], -1.f, 1.f);
        if (++cursor == end) cursor = begin;
    }

    float read(unsigned frame, unsigned rate, bool right) const {
        const auto& channel = right ? pcm.right : pcm.left;
        const uint64_t position = uint64_t(frame) * 48000;
        const auto i = std::min<size_t>(position / rate, channel.size() - 1);
        const auto next = std::min(i + 1, channel.size() - 1);
        const float fraction = float(position % rate) / rate;
        const float a = std::clamp(channel[i], -1.f, 1.f);
        const float b = std::clamp(channel[next], -1.f, 1.f);
        return a + (b - a) * fraction;
    }
};

} // namespace esc_dsp
