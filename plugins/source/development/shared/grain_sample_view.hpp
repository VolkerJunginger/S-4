// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace esc_dsp {

struct SampleView {
    float playhead = 0;
    float target = 0;
    float windowStart = 0, windowEnd = 1;
    std::array<float,8> grains{{-1,-1,-1,-1,-1,-1,-1,-1}};

    // Three 8-bit positions fit exactly in a Pd float and one shader uniform.
    // Delays count backward from the full, frozen recording head. Short files
    // are repeated inside that buffer, so show the span in the head's tile.
    static float packGrain(float firstDelay,float headDelay,float lastDelay,
                           float capacity,float length,float axis,float offset=0) {
        return packPositions(capacity-firstDelay,capacity-headDelay,capacity-lastDelay,
                             capacity,length,axis,offset);
    }

    static float packPositions(float first,float head,float last,
                               float capacity,float length,float axis,float offset) {
        const float shift=std::floor(head/capacity)*capacity;
        first-=shift;
        head-=shift;
        last-=shift;
        const float tile=std::floor(head/length)*length;
        auto bin=[&](float pos){
            const float normalized=std::clamp((offset+pos-tile)/axis,0.f,1.f);
            return unsigned(std::round(normalized*255.f));
        };
        const float lo=std::clamp(std::min(first,last),tile,tile+length);
        const float hi=std::clamp(std::max(first,last),tile,tile+length);
        return float(bin(lo)|(bin(head)<<8)|(bin(hi)<<16));
    }
};

} // namespace esc_dsp
