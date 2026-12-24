// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
namespace JStarsNetworkInput {
inline std::atomic<bool> enabled{};
inline bool connection_online{};
inline std::atomic<bool> tag_enabled{};
inline std::array<std::atomic<bool>,2> lock_requests{};
// Registered before guest threads start. Reset actor-owned online histories at
// each native battle construction, including rematches that reuse addresses.
inline std::vector<void(*)()> battle_reset_hooks;
inline bool RegisterBattleReset(void(*reset)()){
    if(!reset)return false;
    for(auto callback:battle_reset_hooks)if(callback==reset)return true;
    battle_reset_hooks.push_back(reset);
    return true;
}
inline void SelectBattleMode(int mode){
    // A Tag command can defer a relock until the next packet. Reused native
    // actor/seat addresses on rematch must not carry that pending request.
    for(auto& request:lock_requests)request.store(false,std::memory_order_relaxed);
    enabled=connection_online && mode==2;
    for(auto reset:battle_reset_hooks)reset();
}
// Native 85300 produces command bits 0..28. The unchanged native eight-byte
// input record carries all 32 bits through the synchronized route (84e20/2).
// Consume these extension bits before native command history sees the record.
inline constexpr uint32_t ExtensionMask=0xe0000000u;
inline constexpr unsigned LockRequest=5;
constexpr unsigned TagCode(uint32_t buttons){
    // 34f62f maps ScePad D-pad 10/40/80/20 to native pad 1/2/4/8.
    // 85300 receives that native pad object, not the original ScePad mask.
    const auto dpad=buttons&0xf;
    return dpad==1?1:dpad==2?2:dpad==4?3:dpad==8?4:0;
}
constexpr uint32_t Encode(uint32_t commands,unsigned code){
    return (commands&~ExtensionMask)|((code<=5?code:0)<<29);
}
constexpr unsigned Code(uint32_t commands){return commands>>29;}
constexpr uint32_t Strip(uint32_t commands){return commands&~ExtensionMask;}
constexpr bool Human(int route){return route==1 || route==2;}
inline void RequestLock(int player){if(unsigned(player)<2)lock_requests[player].store(true,std::memory_order_relaxed);}
inline uint32_t EncodeLocal(uint32_t commands,uint32_t buttons,int player){
    unsigned code=tag_enabled?TagCode(buttons):0;
    if(!code && unsigned(player)<2 && lock_requests[player].exchange(false,std::memory_order_relaxed))code=LockRequest;
    return Encode(commands,code);
}
}
