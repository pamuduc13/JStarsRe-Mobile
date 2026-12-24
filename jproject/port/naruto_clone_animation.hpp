// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsNarutoCloneAnimation {
// The helper's OAM graph and its skeletal clip catalog are distinct resources.
// Borrow immutable clip/FEI/FEFF/FSND data without sharing playback state or
// replacing the helper's resource owner (and therefore its native combo).
inline uintptr_t guest_base{};
inline const void* (*owner_resource_for)(const void*){};
inline JStarsTraining::EntryHook san_hook,fei_hook,feff_hook,fsnd_hook;
inline thread_local const void* starting_helper{};
inline thread_local const void* starting_owner{};
struct StartScope {
    const void* previous_helper=starting_helper;
    const void* previous_owner=starting_owner;
    StartScope(const void* helper,const void* owner) {starting_helper=helper;starting_owner=owner;}
    ~StartScope(){starting_helper=previous_helper;starting_owner=previous_owner;}
    StartScope(const StartScope&)=delete;
    StartScope& operator=(const StartScope&)=delete;
};
inline const void* Resource(const void* helper,int clip){
    if(!helper || clip<0 || clip>=367 ||
       JStarsMotionProbe::Field<uintptr_t>(helper,0)!=guest_base+0x7ad560)return helper;
    const auto* owner=helper==starting_helper?starting_owner:
        owner_resource_for?owner_resource_for(helper):nullptr;
    if(!owner || owner==helper ||
       JStarsMotionProbe::Field<uintptr_t>(owner,0)!=guest_base+0x7ad560 ||
       JStarsMotionProbe::Field<int>(owner,0x2c8)!=4 ||
       JStarsMotionProbe::Field<int>(owner,0x2d0)!=0)return helper;
    return owner;
}
using Getter=const void*(__attribute__((sysv_abi))*)(const void*,int);

inline const void* __attribute__((sysv_abi)) San(const void* resource,int clip){
    return JStarsGuest::Cast<Getter>(san_hook.Original())(Resource(resource,clip),clip);
}
inline const void* __attribute__((sysv_abi)) Fei(const void* resource,int clip){
    return JStarsGuest::Cast<Getter>(fei_hook.Original())(Resource(resource,clip),clip);
}
inline const void* __attribute__((sysv_abi)) Feff(const void* resource,int clip){
    return JStarsGuest::Cast<Getter>(feff_hook.Original())(Resource(resource,clip),clip);
}
inline const void* __attribute__((sysv_abi)) Fsnd(const void* resource,int clip){
    return JStarsGuest::Cast<Getter>(fsnd_hook.Original())(Resource(resource,clip),clip);
}
template<class Add>inline void Prepare(uintptr_t base,Add&& add){
    guest_base=base;
    // All four verified entry points have complete, relocation-free prefixes.
    constexpr const char* prefix="554889e54156534189f64889fb4181fe6f010000";
    add(san_hook,0xfcb0,prefix,JStarsGuest::Address(&San));
    add(fei_hook,0xfda0,prefix,JStarsGuest::Address(&Fei));
    add(feff_hook,0xfe10,prefix,JStarsGuest::Address(&Feff));
    add(fsnd_hook,0xfe80,prefix,JStarsGuest::Address(&Fsnd));
}
}
