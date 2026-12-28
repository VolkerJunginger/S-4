// Fixed Factory 2.2.0 layout. Apply only after the browser hook's image check.
#pragma once
#include "host_layout.hpp"
#include <algorithm>
#include <array>
#include <string_view>

namespace cornflakes::host {
struct StartVisibility {
    uintptr_t pd = 0;
    uintptr_t hiddenBox = 0;
    bool loaded = false;
    bool released = false;
};

template<class Read, class SetVisible>
void updateStartVisibility(StartVisibility& state, uintptr_t base, Read read, SetVisible setVisible) {
    constexpr std::array<uintptr_t,5> owners{{
        kUserMaterial, 0x8b5c80, 0x8b60d8, 0x8b6530, 0x8b6988
    }};
    constexpr uintptr_t viewOffset = 0x44a8;
    constexpr uintptr_t pageController = 0x210b8;
    constexpr uintptr_t parameterView = 0xf6b0;
    constexpr uintptr_t seventhBox = 0x130 + 6 * 0xd90;
    constexpr uintptr_t labelString = 0x180 + 0x278;

    const auto box = [&]() -> uintptr_t {
        if(state.pd<0x3450)return 0;
        const auto user=state.pd-0x3430;
        const auto owner=user-0x20;
        if(pointer(read,user)!=base+kUserProcessor||pointer(read,user+0x80)!=owner)return 0;
        const auto ownerType=pointer(read,owner);
        if(ownerType<base||std::find(owners.begin(),owners.end(),ownerType-base)==owners.end())return 0;
        const auto view=owner+viewOffset;
        const auto panel=view+parameterView;
        const auto control=panel+seventhBox;
        if(pointer(read,view)!=base+0x8d77e8||
           pointer(read,owner+pageController+0x70)!=user||
           pointer(read,owner+pageController+0x78)!=panel||
           pointer(read,control)!=base+0x8e22d0)return 0;
        return control;
    }();
    if(!box){state.hiddenBox=0;return;}

    const auto owner=box-seventhBox-parameterView-viewOffset;
    const auto page=pointer(read,owner+pageController+0x88);
    const auto size=pointer(read,box+labelString+8);
    std::array<char,5> caption{};
    const bool start=page==1&&size==caption.size()&&
        read(pointer(read,box+labelString),caption.data(),caption.size())&&
        std::string_view(caption.data(),caption.size())=="START";
    uint8_t visible=0;
    if(!read(box+0x48,&visible,1))return;
    if(start&&!state.loaded&&!state.released){
        if(visible){setVisible(box,false);state.hiddenBox=box;}
    }else if(state.hiddenBox==box){
        // A newly bound empty field is left under the native controller's ownership.
        if(!visible&&size&&page<2)setVisible(box,true);
        state.hiddenBox=0;
    }
}
}
