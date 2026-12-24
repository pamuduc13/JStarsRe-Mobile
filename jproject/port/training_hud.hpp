// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <string>

namespace JStarsTraining {
// These are native render-object groups, not gameplay switches. In particular,
// no stock, KO, clock, animation, or character state belongs in this structure.
enum class HudPart : uint8_t {
    Stocks, PlayerKO, OtherKO, PlayerPanel, TeamAlerts, OpponentPanels,
    Minimap, Targets, TeamPanels, Voltage, Clock, TimeWarnings,
    MatchBanners, Alerts, Other, Subtitles, Count
};
enum class HudPreset : uint8_t { Hidden, Visible, Essentials, Custom };
inline constexpr size_t HudPartCount=static_cast<size_t>(HudPart::Count);
inline constexpr std::array<const char16_t*,HudPartCount> HudNames={
    u"Team stocks",u"Player KO announcement",u"Other KO announcements",
    u"Player health / stamina panel",u"Team down announcements",u"Opponent panels",
    u"Minimap",u"Target indicators",u"Team / support panels",u"Voltage / Burst UI",
    u"Match timer",u"Time warnings",u"Start / finish banners",u"Battle alerts",u"Other battle UI",
    u"Spoken subtitles"
};
struct HudSettings {
    std::array<bool,HudPartCount> visible{};
    HudPreset preset=HudPreset::Essentials;
    HudSettings(){Apply(HudPreset::Essentials);}
    bool Shows(HudPart part)const {return part==HudPart::Count || visible[static_cast<size_t>(part)];}
    void Apply(HudPreset selected) {
        if(selected==HudPreset::Custom)return;
        visible.fill(selected==HudPreset::Visible);preset=selected;
        if(selected==HudPreset::Essentials)
            for(auto p:{HudPart::PlayerPanel,HudPart::OpponentPanels,HudPart::Minimap,
                        HudPart::Targets,HudPart::TeamPanels,HudPart::Voltage,HudPart::Clock,
                        HudPart::Subtitles})
                visible[static_cast<size_t>(p)]=true;
    }
    void Toggle(size_t part){if(part<HudPartCount){visible[part]=!visible[part];preset=HudPreset::Custom;}}
    void NextPreset(){Apply(preset==HudPreset::Hidden?HudPreset::Visible:
                           preset==HudPreset::Visible?HudPreset::Essentials:HudPreset::Hidden);}
};
// b2730 factory order. Vtables and draw slots are independently checked against
// original ELF RELATIVE relocations by check_training.py. Slot 33 is NOT a UI
// submission: c5740 forwards character component flags. It must always execute.
struct HudWidgetSpec { uint32_t vtable,draw;HudPart part; };
inline constexpr std::array<HudWidgetSpec,48> HudWidgets={{
    {0x7bb260,0x262e90,HudPart::Count},
    {0x7ba6a0,0xbb830,HudPart::OpponentPanels},{0x7ba6a0,0xbb830,HudPart::OpponentPanels},
    {0x7ba6a0,0xbb830,HudPart::OpponentPanels},{0x7ba6a0,0xbb830,HudPart::OpponentPanels},
    {0x7ba6a0,0xbb830,HudPart::OpponentPanels},{0x7ba6a0,0xbb830,HudPart::OpponentPanels},
    {0x7ba420,0xb8450,HudPart::Alerts},{0x7ba3a0,0xb7d60,HudPart::Voltage},
    {0x7bb160,0xcfbe0,HudPart::Stocks},{0x7bb160,0xcfbe0,HudPart::Stocks},
    {0x7ba620,0xba880,HudPart::PlayerKO},{0x7ba620,0xba880,HudPart::OtherKO},
    {0x7ba620,0xba880,HudPart::OtherKO},{0x7ba620,0xba880,HudPart::OtherKO},
    {0x7ba620,0xba880,HudPart::OtherKO},{0x7ba620,0xba880,HudPart::OtherKO},
    {0x7baaa0,0xc4a30,HudPart::Minimap},{0x7ba8a0,0xbf170,HudPart::PlayerPanel},
    {0x7baa20,0xc2a90,HudPart::Targets},{0x7ba4a0,0xb8e50,HudPart::Voltage},
    {0x7bb060,0xce640,HudPart::Voltage},{0x7baf60,0xcc2c0,HudPart::Voltage},
    {0x7bae60,0xcac40,HudPart::Clock},{0x7ba5a0,0xb9e30,HudPart::Alerts},
    {0x7bad60,0xc9f10,HudPart::Alerts},
    {0x7bac20,0xc6160,HudPart::TeamPanels},{0x7bac20,0xc6160,HudPart::TeamPanels},
    {0x7bac20,0xc6160,HudPart::TeamPanels},{0x7bac20,0xc6160,HudPart::TeamPanels},
    {0x7bac20,0xc6160,HudPart::TeamPanels},{0x7bac20,0xc6160,HudPart::TeamPanels},
    {0x7ba920,0xc0640,HudPart::Alerts},{0x7baba0,0xc5740,HudPart::Count},
    {0x7ba9a0,0xc1370,HudPart::Voltage},{0x7bafe0,0xcd760,HudPart::Voltage},
    {0x7bb0e0,0xcec40,HudPart::Voltage},{0x7baee0,0xcb190,HudPart::TimeWarnings},
    {0x7ba520,0xb9660,HudPart::Alerts},{0x7bade0,0xca3e0,HudPart::Subtitles},
    {0x7bace0,0xc7fb0,HudPart::MatchBanners},
    {0x7bab20,0xc54c0,HudPart::MatchBanners},{0x7bab20,0xc54c0,HudPart::MatchBanners},
    {0x7bab20,0xc54c0,HudPart::MatchBanners},{0x7ba070,0xb4c90,HudPart::Other},
    {0x7b9ff0,0xb46c0,HudPart::Other},{0x7ba320,0xb6c80,HudPart::Other},
    {0x7ba2a0,0xb6620,HudPart::Other}
}};
// These original draw entries only test state, resolve the renderer context,
// and submit it. Keep projection callbacks and character flag forwarding in
// the original draw order even when their visible submissions are filtered.
constexpr bool HudSubmissionOnly(uint32_t draw) {
    switch(draw){
    case 0xb46c0: case 0xb4c90: case 0xb6620: case 0xb6c80:
    case 0xb7d60: case 0xb8e50: case 0xb9e30: case 0xba880:
    case 0xbf170: case 0xc4a30: case 0xc54c0: case 0xc6160:
    case 0xc7fb0: case 0xc9f10: case 0xca3e0: case 0xcac40:
    case 0xcc2c0: case 0xce640: case 0xcfbe0:
        return true;
    default:return false;
    }
}
inline constexpr uint16_t HudAllVisibleMask=(1u<<HudPartCount)-1;
constexpr uint16_t HudVisibilityBit(HudPart part) {
    return uint16_t{1}<<static_cast<size_t>(part);
}
inline uint16_t HudVisibilityMask(const HudSettings& settings) {
    uint16_t mask=0;
    for(size_t part=0;part<settings.visible.size();++part)
        if(settings.visible[part])mask|=uint16_t{1}<<part;
    return mask;
}
constexpr uint64_t NativeHudSlots(int mode) {
    return mode==6?0x2082fc000000ull:(uint64_t{1}<<HudWidgets.size())-1;
}
constexpr bool NativeHudSlotEnabled(size_t index,int mode) {
    return index<HudWidgets.size() && (NativeHudSlots(mode)&(uint64_t{1}<<index));
}
inline constexpr auto HudSubmissionSlots=[] {
    std::array<uint64_t,HudPartCount> slots{};
    for(size_t index=0;index<HudWidgets.size();++index){
        const auto& widget=HudWidgets[index];
        if(widget.part!=HudPart::Count && HudSubmissionOnly(widget.draw))
            slots[static_cast<size_t>(widget.part)]|=uint64_t{1}<<index;
    }
    return slots;
}();
constexpr uint64_t HudDispatchSlots(uint16_t visible,int mode) {
    uint64_t hidden_slots=0;
    for(unsigned hidden=HudAllVisibleMask&~visible;hidden;hidden&=hidden-1)
        hidden_slots|=HudSubmissionSlots[std::countr_zero(hidden)];
    // The player panel callback also submits the two independent team alerts.
    if(visible&HudVisibilityBit(HudPart::TeamAlerts))hidden_slots&=~(uint64_t{1}<<18);
    return NativeHudSlots(mode)&~hidden_slots;
}
}
