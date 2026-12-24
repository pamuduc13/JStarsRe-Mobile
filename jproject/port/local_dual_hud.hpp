// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "local_dual_view.hpp"
#include "training_hooks.hpp"
#include "local_hud_digest.hpp"
#include "hud_aspect.hpp"
#include <bcrypt.h>

namespace JStarsDualHud {
using Digest = std::array<unsigned char, 32>;
struct Pack {
    std::vector<unsigned char> bytes;
    Digest source_table{};
    uint32_t source_table_size{};
    unsigned char* guest{};
};
inline std::array<Pack, 4> packs;
inline bool ready{};
inline uintptr_t base{};
inline unsigned hidden_widgets{};
inline JStarsTraining::EntryHook load_widgets, team_assist_cutin, voltage_time_draw, player_panel_draw, ko_announcement_draw;
inline JStarsTraining::EntryHook player_panel_damage;
inline JStarsTraining::EntryHook aspect_minimap, aspect_clock, aspect_stocks;
inline JStarsTraining::EntryHook aspect_voltage_gauge, aspect_burst_gauge;
inline JStarsTraining::EntryHook aspect_alert, aspect_warning, aspect_command, aspect_banner, aspect_speech;

template<class T> inline T Field(const void* object, size_t offset) {
    T value{};
    std::memcpy(&value, static_cast<const unsigned char*>(object) + offset, sizeof(value));
    return value;
}

template<JStarsTraining::EntryHook& Hook,JStarsGraphics::HudPlacement Placement>
inline void __attribute__((sysv_abi)) DrawAspectWidget(void* widget) {
    const JStarsGraphics::HudPlacementScope scope(Placement);
    using Draw = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Draw>(Hook.Original())(widget);
}

inline void __attribute__((sysv_abi)) DrawAspectStocks(void* widget) {
    using Draw=void (__attribute__((sysv_abi)) *)(void*);
    const auto draw = JStarsGuest::Cast<Draw>(aspect_stocks.Original());
    if (Field<unsigned>(widget, 0x28) < 2) return;
    // Native constructor cef20 tags both the stock plate and its flame
    // layer with the team. Draw both layers in the same 16:9 viewport.
    const auto team = Field<unsigned>(widget, 0x64);
    const bool fit = JStarsGraphics::hud_fit_aspect;
    const float x = fit && team < 2 ? static_cast<float>(team) : .5f;
    const JStarsGraphics::NativeHudViewport viewport(x, fit ? 0.f : .5f);
    draw(widget);
}

template<JStarsTraining::EntryHook& Hook>
inline void __attribute__((sysv_abi)) DrawAspectVoltage(void* widget) {
    if (Field<unsigned>(widget, 0x28) < 2) return;
    const JStarsGraphics::NativeHudViewport viewport(.5f, JStarsGraphics::hud_fit_aspect ? 0.f : .5f);
    using Draw=void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Draw>(Hook.Original())(widget);
}

inline bool ActivationWindowOpen(int state, int team) {
    // 8f450 opens state 1. 8ec80 clears it and the team on timeout, or
    // advances to state 2 on confirmation. Only state 1 owns the R3 prompt.
    return state == 1 && team >= 0 && team < 2;
}

inline bool DownBannerActive(int latched, float health, unsigned timeline_events = 0) {
    // bf020/bf07f start the two Down timelines. Positive health clears the
    // corresponding latch, but the imported solo clip retains its last child.
    // Native 203eae publishes event bit 2 when a non-looping timeline stops.
    // A KO latch lasts until revival; it is not an animation-playing flag.
    return latched != 0 && health <= 0.f && !(timeline_events & 2);
}
inline bool KoAnnouncementActive(int native_state){return native_state==1;}
inline void __attribute__((sysv_abi)) DrawKoAnnouncement(void* widget){
    // BA900 copies the native KO transition into +e4: 1 enters DOWN,
    // 2 leaves it. BA720 starts fl_out on 2, whose nested glow can outlive
    // revival. End the entire KO-only submission on that first transition.
    // All three BA030 variants consume the same KO state. Variant 2 has its
    // own fl_in/fl_out pair as well; exempting it retained P1's exit glow.
    if(!KoAnnouncementActive(Field<int>(widget,0xe4)))return;
    using Draw=void(__attribute__((sysv_abi))*)(void*);
    JStarsGuest::Cast<Draw>(ko_announcement_draw.Original())(widget);
}

struct DownPlayback {
    const void* widget{};
    const void* context{};
    bool finished{};
    bool Visible(const void* panel,const void* clip,int latched,float health,unsigned events) {
        if(widget!=panel||context!=clip||!latched||health>0.f) {
            *this={panel,clip,false};
        }
        // Stop is a one-update event. Remember it until this KO is over,
        // otherwise clearing native event bits on the next update re-shows it.
        if(latched&&health<=0.f&&(events&2))finished=true;
        return !finished&&DownBannerActive(latched,health,events);
    }
};
inline std::array<DownPlayback,4> down_playback;
inline bool DownTimelineActive(void* widget, size_t context_offset, size_t latch, size_t hp) {
    const auto context = Field<const void*>(widget, context_offset);
    const auto timeline = context ? Field<const void*>(context, 0x20) : nullptr;
    const auto view=Field<unsigned>(widget,0x78);
    if(!timeline||view>=2)return false;
    return down_playback[view*2+(context_offset==0x40)].Visible(widget,context,
        Field<int>(widget,latch),Field<float>(widget,hp),Field<unsigned>(timeline,0x110));
}

inline void __attribute__((sysv_abi)) DrawVoltageTime(void* widget) {
    if (Field<unsigned>(widget, 0x28) < 2) return;
    const auto owner = Field<uintptr_t>(reinterpret_cast<void*>(base), 0x7e5c18);
    std::array<unsigned char, 0x18> voltage{};
    if (!owner || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(owner),
                                     voltage.data(), voltage.size(), nullptr) ||
        Field<uintptr_t>(voltage.data(), 0) != base + 0x7b3570 ||
        !ActivationWindowOpen(Field<int>(voltage.data(), 8), Field<int>(voltage.data(), 0x10))) return;
    DrawAspectVoltage<voltage_time_draw>(widget);
}

inline void __attribute__((sysv_abi)) DrawPlayerPanel(void* widget) {
    if (Field<unsigned>(widget, 0x28) < 2) return;
    // Preserve bf170's canvas setup and its three separate native draws. The
    // general timeline renderer still applies Training HUD visibility filters.
    using Canvas = void* (__attribute__((sysv_abi)) *)();
    using Setup = void (__attribute__((sysv_abi)) *)(void*);
    using Render = void (__attribute__((sysv_abi)) *)(void*, void*, float);
    JStarsGuest::Cast<Setup>(base + 0xd3a70)(JStarsGuest::Cast<Canvas>(base + 0xd3790)());
    const auto renderer = Field<uintptr_t>(reinterpret_cast<void*>(base), 0x81a8f8);
    auto batch = Field<void*>(reinterpret_cast<void*>(renderer), 0xa0);
    const auto render = JStarsGuest::Cast<Render>(base + 0x1fbbc0);
    {
        const JStarsGraphics::HudPlacementScope scope(JStarsGraphics::HudPlacement::BottomLeft);
        render(Field<void*>(widget, 0x30), batch, 0.f);
    }
    if (DownTimelineActive(widget, 0x38, 0x208, 0x14c))
        render(Field<void*>(widget, 0x38), batch, 0.f);
    if (DownTimelineActive(widget, 0x40, 0x20c, 0x150))
        render(Field<void*>(widget, 0x40), batch, 0.f);
}

inline bool IsLocalSplitMatch() {
    // 0x17220 returns this title-owned config pointer. The live local layout
    // can change even when the HUD manager and its imported assets are reused.
    const unsigned char* config{};
    std::memcpy(&config, reinterpret_cast<const void*>(base + 0x7e4fe8), sizeof(config));
    int local{};
    int mode{-1};
    if (config) {
        std::memcpy(&mode, config + 4, sizeof(mode));
        std::memcpy(&local, config + 0x18, sizeof(local));
    }
    return mode == 0 && local == 1;
}

inline void __attribute__((sysv_abi)) DrawAspectClock(void* widget) {
    const float anchor = JStarsGraphics::hud_fit_aspect ? 1.f : .5f;
    const JStarsGraphics::HudPlacementScope placement(JStarsGraphics::HudPlacement::BottomRight);
    const JStarsGraphics::NativeHudViewport viewport(anchor, anchor);
    using Draw = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Draw>(aspect_clock.Original())(widget);
}

inline constexpr float OpponentCardOffsetScale(JStarsGraphics::WindowSize target) noexcept {
    return target.width && target.height
        ? std::min(1.f, 1280.f * JStarsGraphics::HudPixelScale(target) / target.width)
        : 1.f;
}

inline void __attribute__((sysv_abi)) PlaceOpponentCard(void* widget, float x, float y) noexcept {
    // BB94D already converts the fighter's normalized X to 1280 design units.
    // BB955 then adds a HUD offset from the opponent packet. Express that
    // offset in the projected coordinate space so viewport expansion moves
    // the fighter anchor and keeps the card's stock pixel separation.
    const float offset = Field<float>(widget, 0x454);
    const float scale = IsLocalSplitMatch() ? 1.f
        : OpponentCardOffsetScale(JStarsGraphics::HudAspectDetail::TargetSize());
    const std::array<float, 2> root{x + offset * scale, y * 720.f};
    auto* context = Field<std::byte*>(widget, 0x30);
    std::memcpy(context + 0x38, root.data(), sizeof(root));
}

inline JStarsMods::Patch OpponentCardProjectionPatch() {
    auto before = JStarsMods::Hex(
        "c5fa588354040000c5f2590d9bb34a00488b7b30c5fa114738c5fa114f3c");
    // XMM0 and XMM1 carry the original x/y inputs. Pass the stock RBX
    // widget, then reload the original context for the following name call.
    auto after = JStarsMods::Hex("4889df48b80000000000000000ffd0488b7b30");
    const auto place = JStarsGuest::Address(&PlaceOpponentCard);
    std::memcpy(after.data() + 5, &place, sizeof(place));
    after.resize(before.size(), 0x90);
    return {"graphics:aspect-opponent-card-offset", 0xbb955, std::move(before), std::move(after)};
}

inline void __attribute__((sysv_abi)) DrawProjectedHud(void* context) {
    using Render = void (__attribute__((sysv_abi)) *)(void*, void*, float);
    const auto draw = JStarsGuest::Cast<Render>(base + 0x1fbbc0);
    const auto* renderer = Field<const void*>(reinterpret_cast<const void*>(base), 0x81a8f8);
    auto* batch = Field<void*>(renderer, 0xa0);
    const JStarsGraphics::HudPlacementScope placement(JStarsGraphics::HudPlacement::Projected);
    // The native projection has already placed the root in 1280x720
    // coordinates. Translating a stock viewport by root's normalized
    // position keeps this anchor fixed while the card and glyphs draw
    // together at their original proportions.
    if (IsLocalSplitMatch()) return draw(context, batch, 0.f);
    const auto point = Field<std::array<float, 2>>(context, 0x38);
    if (!std::isfinite(point[0]) || !std::isfinite(point[1])) return draw(context, batch, 0.f);
    const JStarsGraphics::NativeHudViewport viewport(std::clamp(point[0] / 1280.f, 0.f, 1.f),
                                                    std::clamp(point[1] / 720.f, 0.f, 1.f));
    draw(context, batch, 0.f);
}

inline void __attribute__((sysv_abi)) AnimatePlayerPanelDamage(void* widget,float strength) {
    using Animate=void(__attribute__((sysv_abi))*)(void*,float);
    const auto original=JStarsGuest::Cast<Animate>(player_panel_damage.Original());
    if(!JStarsDualView::native_hud_active || Field<unsigned>(widget,0x78)!=1 || !IsLocalSplitMatch())
        return original(widget,strength);
    // bf3f0's hit feedback rewrites all three context origins. Its P2 branch
    // starts at native split X=590, while the imported half-canvas starts at
    // X=640. The first hit therefore shifted the whole panel into P1's half.
    // Keep native damage flashes and smoothing/counter state, but pin the P2
    // root origins. Gauge depletion is a separate child-transform path.
    struct Origin {void* context{};std::array<unsigned char,8> xy{};};
    std::array<Origin,3> origins;
    for(size_t i=0;i<origins.size();++i){
        auto& origin=origins[i];origin.context=Field<void*>(widget,0x30+i*8);
        if(origin.context)std::memcpy(origin.xy.data(),static_cast<unsigned char*>(origin.context)+0x38,8);
    }
    original(widget,strength);
    for(const auto& origin:origins)
        if(origin.context)std::memcpy(static_cast<unsigned char*>(origin.context)+0x38,origin.xy.data(),8);
}

inline void __attribute__((noinline,sysv_abi)) PositionHudWidget(void* widget,float x,float y) {
    if (JStarsDualView::native_hud_active) {
        const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base;
        // Native setup and update write depletion offsets in canvas units.
        // The imported timeline has half-size artwork in that canvas.
        switch (caller) {
        case 0xbe77e: case 0xbe7c4: case 0xbe8a0: case 0xbe8f5:
        case 0xbe930: case 0xbe947: case 0xbe971: case 0xbf3c0:
            if (IsLocalSplitMatch()) {
                x *= .5f;
                y *= .5f;
            }
            break;
        }
    }
    auto* bytes=static_cast<unsigned char*>(widget);
    bytes[0x20] |= 2;
    std::memcpy(bytes+0x30,&x,sizeof(x));
    std::memcpy(bytes+0x34,&y,sizeof(y));
}


inline void __attribute__((sysv_abi)) DrawTeamAssistCutin(void* widget) {
    using Draw = void (__attribute__((sysv_abi)) *)(void*);
    const auto native = JStarsGuest::Cast<Draw>(team_assist_cutin.Original());
    const auto mode = Field<int>(widget, 0xb0);
    // 8c340 publishes availability as mode 1. The confirmed spike/volley
    // cut-ins use modes 3/5/7 and exit through 4/6/8. Preserve the existing
    // suppression of a stale portrait during the availability timeline.
    if (mode == 1 || mode == 2) return;
    const auto* config = Field<const void*>(reinterpret_cast<const void*>(base), 0x7e4fe8);
    if (mode < 3 || mode > 8 || Field<unsigned>(widget, 0x28) < 2 ||
        !config || Field<int>(config, 0x18) || JStarsDualView::SessionActive()) {
        native(widget);
        return;
    }
    const JStarsGraphics::NativeHudViewport viewport;
    native(widget);
}

inline Digest Sha256(const unsigned char* bytes, size_t size) {
    Digest result{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<unsigned char*>(bytes),
                   static_cast<ULONG>(size), result.data(), static_cast<ULONG>(result.size())) < 0)
        return {};
    return result;
}

inline void Load(std::filesystem::path path = {}) {
    if (path.empty()) {
        std::wstring executable(32768, 0);
        const auto length = GetModuleFileNameW(nullptr, executable.data(),
                                               static_cast<DWORD>(executable.size()));
        if (!length || length == executable.size()) return;
        executable.resize(length);
        path = std::filesystem::path(executable).parent_path() / "local-solo-hud.bin";
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return;
    const auto size = file.tellg();
    const auto reject = [] {
        std::fprintf(stderr, "JSTARS_DUAL_HUD invalid local HUD import; using the split HUD\n");
    };
    if (size < 8 || size > 32 * 1024 * 1024) return reject();
    std::vector<unsigned char> bundle(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bundle.data()), bundle.size()) ||
        std::memcmp(bundle.data(), "JSHUD01", 8) != 0 ||
        Sha256(bundle.data(), bundle.size()) != imported_bundle_digest) return reject();
    size_t offset = 8;
    for (auto& pack : packs) {
        uint32_t count{};
        if (bundle.size() - offset < 40) return reject();
        std::memcpy(&count, bundle.data() + offset, 4);
        std::memcpy(&pack.source_table_size, bundle.data() + offset + 4, 4);
        std::memcpy(pack.source_table.data(), bundle.data() + offset + 8, 32);
        offset += 40;
        if (count < 16 || count > bundle.size() - offset ||
            pack.source_table_size < 16 || pack.source_table_size > 16384) return reject();
        pack.bytes.assign(bundle.data() + offset, bundle.data() + offset + count);
        offset += count;
    }
    ready = offset == bundle.size();
    if (ready) std::fprintf(stderr, "JSTARS_DUAL_HUD original layouts staged\n");
}

inline bool Matches(const unsigned char* source, const Pack& pack) {
    // Validate the source directory without assuming the requested locale.
    std::array<unsigned char, 16384> table{};
    if (!source || !ReadProcessMemory(GetCurrentProcess(), source, table.data(),
                                     pack.source_table_size, nullptr)) return false;
    return Sha256(table.data(), pack.source_table_size) == pack.source_table;
}

inline void __attribute__((sysv_abi)) LoadWidgets(void* manager, unsigned char** assets) {
    using LoadFn = void (__attribute__((sysv_abi)) *)(void*, unsigned char**);
    auto native = JStarsGuest::Cast<LoadFn>(load_widgets.Original());
    uintptr_t vtable{};
    std::memcpy(&vtable, manager, sizeof(vtable));
    if (vtable != base + 0x7b9e10) return native(manager, assets);
    JStarsDualView::native_hud_active = false;
    if (!assets || !IsLocalSplitMatch()) return native(manager, assets);

    // Slots 2–5 are the shared and localized HUD metadata and video packs.
    // Keep their native order and retain the guest-backed copies for the entire title.
    for (size_t i = 0; i < packs.size(); ++i)
        if (!Matches(assets[2 + i], packs[i])) {
            std::fprintf(stderr, "JSTARS_DUAL_HUD source pack %zu differed; using the split HUD\n", i);
            return native(manager, assets);
        }
    using Alloc = void* (__attribute__((sysv_abi)) *)(size_t);
    auto allocate = JStarsGuest::Cast<Alloc>(base + 0x3e8fb0);
    for (auto& pack : packs) {
        if (!pack.guest) {
            constexpr size_t alignment = 4096;
            const auto raw = reinterpret_cast<uintptr_t>(allocate(pack.bytes.size() + alignment - 1));
            if (!raw) return native(manager, assets);
            pack.guest = reinterpret_cast<unsigned char*>((raw + alignment - 1) & ~(alignment - 1));
        }
        // The native loader fixes up the decoded timeline data in place.
        // Each new battle's widget manager needs an unmodified source image.
        std::memcpy(pack.guest, pack.bytes.data(), pack.bytes.size());
    }
    struct Restore {
        unsigned char** slots;
        std::array<unsigned char*, 4> prior;
        ~Restore() { std::copy(prior.begin(), prior.end(), slots); }
    } restore{assets + 2, {}};
    std::copy_n(restore.slots, packs.size(), restore.prior.begin());
    for (size_t i = 0; i < packs.size(); ++i) restore.slots[i] = packs[i].guest;
    JStarsDualView::native_hud_active = true;
    native(manager, assets);
    std::fprintf(stderr, "JSTARS_DUAL_HUD bound original HUD packs to local fighter widgets\n");
}

template<JStarsTraining::EntryHook& Hook, bool LeftEdge>
inline void __attribute__((sysv_abi)) DrawBattleOverlay(void* widget) {
    using Draw = void (__attribute__((sysv_abi)) *)(void*);
    const auto draw = JStarsGuest::Cast<Draw>(Hook.Original());
    if (IsLocalSplitMatch() || Field<unsigned>(widget, 0x28) < 2) return draw(widget);
    const bool fit = JStarsGraphics::hud_fit_aspect;
    const JStarsGraphics::NativeHudViewport viewport(LeftEdge && fit ? 0.f : .5f,
                                                    LeftEdge && fit ? 1.f : .5f);
    draw(widget);
}

inline void __attribute__((sysv_abi)) DrawSpeech(void* overlay, int seat) {
    using Draw = void (__attribute__((sysv_abi)) *)(void*, int);
    const auto draw = JStarsGuest::Cast<Draw>(aspect_speech.Original());
    // 99db0 allocates the forty speech labels only for Gintoki (fighter 28).
    // 9a720 submits the complete bubble, icon and localized text texture.
    if (IsLocalSplitMatch() || Field<unsigned>(overlay, 0x80) != 81 ||
        !Field<int>(overlay, 0x58) || Field<int>(overlay, 0x60) != seat)
        return draw(overlay, seat);
    const JStarsGraphics::NativeHudViewport viewport(JStarsGraphics::hud_fit_aspect ? 0.f : .5f, .5f);
    draw(overlay, seat);
}

inline void Prepare(uintptr_t address, size_t size) {
    auto& patches = JStarsMods::plan.patches;
    const auto hide=[&](size_t rva,const char* prefix){
        auto before=JStarsMods::Hex(prefix);
        auto after=before;
        after.front()=0xc3;
        patches.push_back({"graphics:optional-battle-hud",rva,std::move(before),std::move(after)});
    };
    if(hidden_widgets&1) hide(0xc4a30,"554889e553504889fb837b28027307");
    if(hidden_widgets&2) hide(0xc2a90,"554889e54157415641554154534883ec38");
    if(hidden_widgets&4){
        hide(0xcac40,"554889e553504889fb837b5c007406");
        hide(0xcb190,"554889e54156534883ec104889fb");
    }
    base = address;
    if (JStarsGraphics::aspect_ratio) {
        using JStarsGraphics::HudPlacement;
        const auto anchor=[&](auto& hook,size_t site,const char* expected,auto callback){
            auto patch=hook.Prepare(base,size,site,JStarsMods::Hex(expected),reinterpret_cast<uintptr_t>(callback));
            patch.owner="graphics:aspect-hud-placement";
            patches.push_back(std::move(patch));
        };
        if (!(hidden_widgets&1)) anchor(aspect_minimap,0xc4a30,"554889e553504889fb837b28027307",
            &DrawAspectWidget<aspect_minimap,HudPlacement::BottomRight>);
        if (!(hidden_widgets&4)) anchor(aspect_clock,0xcac40,"554889e553504889fb837b5c007406837b280273074883c4085b5dc3",
            &DrawAspectClock);
        // The native calculations and offscreen checks run before these draws.
        // Keep each projected origin while drawing its art and label proportionally.
        auto projected_draw = JStarsMods::Hex("48b80000000000000000ffd090909090");
        const auto callback = JStarsGuest::Address(&DrawProjectedHud);
        std::memcpy(projected_draw.data() + 2, &callback, sizeof(callback));
        const auto patch_projected = [&](size_t site, const char* native) {
            patches.push_back({"graphics:aspect-projected-hud", site,
                JStarsMods::Hex(native), projected_draw});
        };
        if (*JStarsGraphics::aspect_ratio != JStarsGraphics::AspectRatio::Ratio16x9)
            patches.push_back(OpponentCardProjectionPatch());
        patch_projected(0xbb9f7, "488bb0a0000000c5f857c0e8b9011400");
        if (!(hidden_widgets & 2)) {
            patch_projected(0xc2c09, "488bb0a0000000c5f857c0e8a78f1300");
            patch_projected(0xc2c21, "488bb0a0000000c5f857c0e88f8f1300");
            patch_projected(0xc2c39, "488bb0a0000000c5f857c0e8778f1300");
            patch_projected(0xc2c5a, "488bb0a0000000c5f857c0e8568f1300");
            patch_projected(0xc2c7b, "488bb0a0000000c5f857c0e8358f1300");
            patch_projected(0xc2c9c, "488bb0a0000000c5f857c0e8148f1300");
            patch_projected(0xc2cbd, "488bb0a0000000c5f857c0e8f38e1300");
        }
        anchor(aspect_stocks,0xcfbe0,"554889e54156534889fb837b280273055b415e5dc3",&DrawAspectStocks);
        anchor(aspect_voltage_gauge,0xcc2c0,"554889e553504889fb837b28027307",
               &DrawAspectVoltage<aspect_voltage_gauge>);
        anchor(aspect_burst_gauge,0xb8e50,"554889e553504889fb837b28027307",
               &DrawAspectVoltage<aspect_burst_gauge>);
        anchor(aspect_alert,0xb7d60,"554889e553504889fb837b28027307",
               &DrawBattleOverlay<aspect_alert,false>);
        anchor(aspect_warning,0xcec40,"554889e54156534883ec104889fb",
               &DrawBattleOverlay<aspect_warning,false>);
        anchor(aspect_command,0xc0640,"554889e54156534889fb837b280273055b415e5dc3",
               &DrawBattleOverlay<aspect_command,true>);
        anchor(aspect_banner,0xc54c0,"554889e553504889fb837b28027307",
               &DrawBattleOverlay<aspect_banner,false>);
        anchor(aspect_speech,0x9a720,"554889e54157415641554154534883ec28",&DrawSpeech);
    }
    auto expiry = voltage_time_draw.Prepare(base, size, 0xce640,
        JStarsMods::Hex("554889e553504889fb837b28027307"),
        JStarsGuest::Address(&DrawVoltageTime));
    expiry.owner = "graphics:voltage-activation-window";
    patches.push_back(std::move(expiry));
    auto down = player_panel_draw.Prepare(base, size, 0xbf170,
        JStarsMods::Hex("554889e54156534889fb837b2802"),
        JStarsGuest::Address(&DrawPlayerPanel));
    down.owner = "graphics:down-banner-lifecycle";
    patches.push_back(std::move(down));
    auto announcement=ko_announcement_draw.Prepare(base,size,0xba880,
        JStarsMods::Hex("554889e553504889fb837b28027307"),JStarsGuest::Address(&DrawKoAnnouncement));
    announcement.owner="graphics:ko-announcement-revival";
    patches.push_back(std::move(announcement));
    auto cutin = team_assist_cutin.Prepare(base, size, 0xc1370,
        JStarsMods::Hex("554889e54156534883ec104889fb"),
        JStarsGuest::Address(&DrawTeamAssistCutin));
    cutin.owner = "graphics:team-assist-confirmed-cutin";
    patches.push_back(std::move(cutin));
    if (!ready) return;
    auto damage=player_panel_damage.Prepare(base,size,0xbf3f0,
        JStarsMods::Hex("554889e54156534883ec10c5fa1145ec"),JStarsGuest::Address(&AnimatePlayerPanelDamage));
    damage.owner="graphics:dual-hud-p2-damage-origin";
    patches.push_back(std::move(damage));
    auto before=JStarsMods::Hex("804f2002c5fa114730c5fa114f34c390");
    std::vector<unsigned char> after(before.size(),0x90);
    const unsigned char jump[]{0xff,0x25,0,0,0,0};
    const auto target=JStarsGuest::Address(&PositionHudWidget);
    std::memcpy(after.data(),jump,sizeof(jump));
    std::memcpy(after.data()+sizeof(jump),&target,sizeof(target));
    patches.push_back({"graphics:dual-hud-project-gauge-offset",0x2006a0,std::move(before),std::move(after)});
    patches.push_back(load_widgets.Prepare(base, size, 0x263460,
        JStarsMods::Hex("554889e54156534989f6488b5f38"), JStarsGuest::Address(&LoadWidgets)));
    // Split-native Player 2 adds 590 UI units to leave room for its side art.
    // The imported asset occupies exactly one half of the native 1280-wide canvas.
    for (size_t rva : {0xb4b87, 0xb7247, 0xb8a17, 0xb9c27, 0xba3ce, 0xba7a7,
                       0xbdcba, 0xbdd0e, 0xbdd62, 0xbf0cf, 0xbf0e5, 0xbff83,
                       0xc0579, 0xc058a, 0xc3aea, 0xc9ab7, 0xca867, 0xcb0ae,
                       0xcb714, 0xcdef7, 0xceb87, 0xcf301, 0xcf355}) {
        patches.push_back({"graphics:dual-hud-seat", rva,
            JStarsMods::Hex("00801344"), JStarsMods::Hex("00002044")});
    }
    // The imported solo pack uses the solo depletion widths. Match its
    // authored geometry while leaving the native meter snapshots intact.
    patches.push_back({"graphics:dual-hud-gauges", 0xbe603,
        JStarsMods::Hex("8b4018"), JStarsMods::Hex("31c090")});
    patches.push_back({"graphics:dual-hud-radar", 0xc47ff,
        JStarsMods::Hex("740a"), JStarsMods::Hex("eb0a")});
}
}
