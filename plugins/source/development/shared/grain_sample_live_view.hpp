// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>

namespace esc_dsp {

inline constexpr unsigned liveWaveformBins = 256;
using LivePeaks = std::array<float, 2 * liveWaveformBins>;

// Display-only PCM envelope. Four history cells per screen column keep
// scrolling smooth at the fixed scale without a second PCM recording.
template<unsigned Seconds>
class LiveHistory {
    static constexpr unsigned cells = 4 * liveWaveformBins;
    static constexpr unsigned framesPerCell = 48000 * Seconds / cells;
    static constexpr unsigned probeStep = 12;
    static_assert(48000 * Seconds % cells == 0);

    std::array<std::array<float,2>,cells> history{};
    std::array<float,2> peak{};
    unsigned head = 0, frames = 0, nextProbe = 0;

public:
    void capture(const float* left, const float* right, unsigned count) {
        while(count){
            const unsigned take = std::min(count, framesPerCell - frames);
            for(;nextProbe<frames+take;nextProbe+=probeStep){
                const unsigned sample = nextProbe-frames;
                peak[0]=std::min({peak[0],left[sample],right[sample]});
                peak[1]=std::max({peak[1],left[sample],right[sample]});
            }
            frames+=take;
            if(frames==framesPerCell){
                history[head]=peak;
                head=(head+1)%cells;
                frames=nextProbe=0;
                peak={};
            }
            left+=take;
            right+=take;
            count-=take;
        }
    }

    void readOlder(LivePeaks& peaks, float windowStart, float gain=1.f) const {
        const unsigned end=unsigned(windowStart*liveWaveformBins);
        for(unsigned bin=0;bin<end;++bin){
            float low=0.f, high=0.f;
            for(unsigned i=0;i<4;++i){
                const auto& cell=history[(head+4*bin+i)%cells];
                low=std::min(low,cell[0]);
                high=std::max(high,cell[1]);
            }
            peaks[2*bin]=low*gain;
            peaks[2*bin+1]=high*gain;
        }
    }
};


// Sample the existing DSP recording at GUI rate. Bound the work to eight
// evenly spaced observations per column, on a fixed time axis, regardless of recording capacity.
// The reader receives a delay measured in recording frames from the newest PCM.
template<class Read>
void readLivePeaks(LivePeaks& peaks, unsigned capacity, unsigned axisFrames, Read&& read) {
    constexpr unsigned probes = 8;
    for (unsigned bin = 0; bin < liveWaveformBins; ++bin) {
        float low = 0.f, high = 0.f;
        for (unsigned i = 0; i < probes; ++i) {
            const unsigned delay = axisFrames - 1 -
                ((bin * probes + i) * axisFrames) / (liveWaveformBins * probes);
            if (delay >= capacity) continue;
            auto value = read(delay);
            low = std::min({low, value.l, value.r});
            high = std::max({high, value.l, value.r});
        }
        peaks[2 * bin] = low;
        peaks[2 * bin + 1] = high;
    }
}

} // namespace esc_dsp
