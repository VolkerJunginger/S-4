// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace esc_dsp {

struct SamplePlaybackRange {
    unsigned begin=0, end=0;
    unsigned constrain(unsigned cursor) const {
        return cursor>=begin&&cursor<end?cursor:begin;
    }
};

struct SampleWindow {
    unsigned offset=0, length=0, capacity=0, rate=48000;
    float axis=1.f, rateRatio=1.f;
    float tile=0.f, first=0.f, last=0.f;

    static SampleWindow select(unsigned frames,unsigned rate,unsigned capacity,float start,float safety){
        SampleWindow window;
        const auto total=unsigned((uint64_t(frames)*rate+47999)/48000);
        window.capacity=capacity;
        window.rate=rate;
        window.length=std::min(total,capacity);
        window.rateRatio=float(rate)/48000.f;
        window.axis=float(frames)*window.rateRatio;
        window.offset=unsigned(std::round(double(total-window.length)*std::clamp(start,0.f,1.f)));
        // A short sample repeats to fill the original ring. TIME traverses
        // one copy, selected away from the head crossing zone when possible.
        window.tile=float((capacity-window.length)/(2*window.length)*window.length);
        window.first=std::max(window.tile,safety);
        window.last=std::max(window.first,std::min(window.tile+window.length-1,capacity-safety));
        return window;
    }

    SamplePlaybackRange playbackRange(unsigned frames) const {
        auto toOutputFrame=[&](unsigned frame){
            return unsigned((uint64_t(frame)*48000+rate-1)/rate);
        };
        return {std::min(frames-1,toOutputFrame(offset)),
                std::min(frames,toOutputFrame(offset+length))};
    }

    float position(float source) const {
        return std::clamp((offset+source)/axis,0.f,1.f);
    }
    // TIME is a backward offset, expressed as a fraction of the selectable span.
    // Once outside the START window the target wraps within that window.
    float time(float knob, unsigned dryCursor, bool follow) const {
        if (!follow) return knob;
        if (last<=first) return 0.f;
        const float head=float(dryCursor)*rateRatio;
        const float phase=(head-offset-knob*(length-1))/float(length);
        const float source=tile+(phase-std::floor(phase))*length;
        return std::clamp((source-first)/(last-first),0.f,1.f);
    }

    float target(float time) const {
        const float source=first+(last-first)*time;
        return position(std::fmod(source,float(length)));
    }
};

} // namespace esc_dsp
