// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_hooks.hpp"
#include "online_lobby_settings_callbacks.hpp"
#include <optional>
#include <mutex>
#include <set>
#include <string>

namespace JStarsOnlineLobbyText {
enum class Panel { PlayerInformation, LocalSettings };
inline uintptr_t base{};
inline JStarsTraining::EntryHook information_hook,settings_hook;
inline bool (*scope)(){};
inline std::optional<int> (*reserve)(){};
inline bool (*tag_shortcut)(){};
// Friendly's bottom Player Information is the local member, not the selected
// lobby row: 1a6890 copies its names only when 2b7220(row)==2b6de0(local).
// Both native panels therefore share the local reserve callback, including
// when both participants select identical primary/support characters.
using Refresh=void(__attribute__((sysv_abi))*)(void*);
template<class T> inline T Read(const void* p,size_t offset){
    T value;std::memcpy(&value,static_cast<const unsigned char*>(p)+offset,sizeof(value));return value;
}
inline bool Fighter(int id){return (id>=0 && id<=18)||(id>=22 && id<=41);}
inline std::optional<int> NameIndex(int id){
    if(Fighter(id))return id;
    if(id>=200 && id<=213)return id-158;
    if(id>=300 && id<=307)return -1;
    return {};
}
inline const char16_t* NativeName(int id){
    const auto index=NameIndex(id);if(!base || !index)return nullptr;
    using Manager=void*(__attribute__((sysv_abi))*)();
    using Name=const char16_t*(__attribute__((sysv_abi))*)(void*,int);
    auto* manager=JStarsGuest::Cast<Manager>(base+0xdbee0)();
    return manager?JStarsGuest::Cast<Name>(base+0xdc340)(manager,*index):nullptr;
}
inline std::optional<std::u16string> CopyName(const char16_t* text){
    if(!text)return {};
    std::u16string result;
    for(size_t i=0;i<128;++i){if(!text[i])return result.empty()?std::nullopt:std::optional(std::move(result));result+=text[i];}
    return {};
}
inline std::mutex strings_mutex;
// Native 205790 retains its UTF-16 pointer. Nodes are immutable and live until
// process exit, including after another refresh, locale change or lobby exit.
inline std::set<std::u16string,std::less<>> strings;
inline const char16_t* Combined(const char16_t* primary,const char16_t* partner){
    auto first=CopyName(primary),second=CopyName(partner);if(!first || !second)return nullptr;
    auto text=std::move(*first);text+=u" / ";text+=*second;
    std::lock_guard lock(strings_mutex);
    return strings.emplace(std::move(text)).first->c_str();
}
inline void Apply(void* widget,Panel panel){
    if(!widget || !base || !scope || !scope())return;
    const bool settings=panel==Panel::LocalSettings;
    const int primary=Read<int>(widget,settings?0x50:0x16c);
    if(!Fighter(primary) && primary!=307)return;
    const auto partner=reserve?reserve():std::nullopt;
    const bool shortcut=settings && tag_shortcut && tag_shortcut();
    const bool valid_partner=partner && (Fighter(*partner) || *partner==307);
    if(!valid_partner && !shortcut)return;
    const auto* combined=valid_partner?Combined(NativeName(primary),NativeName(*partner)):NativeName(primary);if(!combined)return;
    if(shortcut){
        std::u16string caption(combined);caption+=u"  [Square: Tag Partner]";
        std::lock_guard lock(strings_mutex);combined=strings.emplace(std::move(caption)).first->c_str();
    }
    using Context=void*(__attribute__((sysv_abi))*)(void*);
    using Label=void*(__attribute__((sysv_abi))*)(void*,int);
    using Set=void(__attribute__((sysv_abi))*)(void*,const char16_t*);
    const auto table=Read<uintptr_t>(widget,0);if(!table)return;
    const auto getter=Read<Context>(reinterpret_cast<void*>(table),0xa8);if(!getter)return;
    auto* context=getter(widget);if(!context)return;
    auto* label=JStarsGuest::Cast<Label>(base+0x1fa950)(context,settings?0:10);
    if(label)JStarsGuest::Cast<Set>(base+0x205790)(label,combined);
}
inline void RefreshPanel(void* widget,Panel panel,Refresh original){original(widget);Apply(widget,panel);}
inline void __attribute__((sysv_abi)) Information(void* widget){
    RefreshPanel(widget,Panel::PlayerInformation,JStarsGuest::Cast<Refresh>(information_hook.Original()));
}
inline void __attribute__((sysv_abi)) Settings(void* widget){
    RefreshPanel(widget,Panel::LocalSettings,JStarsGuest::Cast<Refresh>(settings_hook.Original()));
    if(JStarsOnlineLobbySettings::after_labels)JStarsOnlineLobbySettings::after_labels(widget);
}
inline void Prepare(uintptr_t address,size_t size){
    base=address;
    auto information=information_hook.Prepare(base,size,0x1c5b70,JStarsMods::Hex("554889e5415741564154534989fe"),JStarsGuest::Address(&Information));
    auto settings=settings_hook.Prepare(base,size,0x1bcf50,JStarsMods::Hex("554889e5415741564154534889fb"),JStarsGuest::Address(&Settings));
    information.owner=settings.owner="online-2v2:lobby-team-names";
    JStarsMods::plan.patches.push_back(std::move(settings));
    JStarsMods::plan.patches.push_back(std::move(information));
}
}
