// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include "friendly_match_format.hpp"

namespace JStarsOnline {
inline bool trace_enabled=false;
inline bool roster_trace_enabled=false;
inline std::atomic<bool> local_duel{false};
inline std::atomic<bool> native_lobby{true};
inline std::atomic<bool> native_room_confirmed{true};
// Lobby-owned selection tickets must expire across leave/rejoin, even when
// native allocators reuse a controller address or participant ID.
inline std::atomic<uint64_t> lobby_room_id{},lobby_room_epoch{};
inline std::atomic<uint64_t> solo_duel_room{};
inline std::atomic<uint64_t> solo_duel_epoch{};
inline void ResetLobbyIdentity(){
    solo_duel_room.store(0);
    lobby_room_id.store(0,std::memory_order_release);
    lobby_room_epoch.fetch_add(1,std::memory_order_acq_rel);
}
inline void ConfirmLobbyIdentity(uint64_t room){
    if(lobby_room_id.exchange(room,std::memory_order_acq_rel)!=room)
        lobby_room_epoch.fetch_add(1,std::memory_order_acq_rel);
}
inline FriendlyFormat RequestedFormat(){
    return local_duel.load()?FriendlyFormat::Duel:native_lobby.load()?FriendlyFormat::Default:FriendlyFormat::Teams;
}
inline void SelectFormat(FriendlyFormat value){
    native_lobby=value==FriendlyFormat::Default;
    local_duel=value==FriendlyFormat::Duel;
}
inline std::atomic<unsigned> channel_display{0};
inline std::atomic<uint64_t> channel_seen_ms{0};
inline bool friendly_formats=false;
inline std::atomic<bool> duel_room_confirmed{false};
inline bool ConfirmedDuelRoom(){
    return lobby_room_id.load() && duel_room_confirmed.load() && !native_room_confirmed.load();
}
inline void ConfirmSoloDuelStart(){
    solo_duel_epoch.store(lobby_room_epoch.load());
    solo_duel_room.store(lobby_room_id.load());
}
inline bool ConsumeSoloDuelStart(){
    const auto room=solo_duel_room.exchange(0);
    return room && room==lobby_room_id.load() && solo_duel_epoch.load()==lobby_room_epoch.load();
}
inline bool public_service=false;
// Set before the emulator starts any networking threads.
inline bool control_plane_only=false;
inline std::atomic<uintptr_t> image_base{};
inline size_t image_size=0;
inline void LoadImage(uintptr_t base,size_t size) {
    image_size=size;
    image_base.store(base,std::memory_order_release);
}
inline void Trace(const char* name,void* return_address,std::atomic<unsigned>& samples) {
    if(!trace_enabled)return;
    const auto base=image_base.load(std::memory_order_acquire);
    const auto address=reinterpret_cast<uintptr_t>(return_address);
    if(!base || address<base || address-base>=image_size)return;
    if(samples.load(std::memory_order_relaxed)>=12 ||
       samples.fetch_add(1,std::memory_order_relaxed)>=12)return;
    std::fprintf(stderr,"JSTARS_ONLINE_TRACE api=%s return_rva=0x%llx\n",name,
                 static_cast<unsigned long long>(address-base));
}
}

#define JSTARS_ONLINE_TRACE_CALL() do { \
    static std::atomic<unsigned> samples{}; \
    JStarsOnline::Trace(__func__,__builtin_return_address(0),samples); \
} while(false)
