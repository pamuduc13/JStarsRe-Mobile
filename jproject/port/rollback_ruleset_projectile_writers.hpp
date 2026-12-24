// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_world_writers.hpp"
#include "replus_ace_sasuke.hpp"
#include "replus_toriko.hpp"

namespace JStarsRollback::WorldWriters {
// The Re:+ handlers own these title entries when active. Extend their
// existing detours so a native call still has one owner in every ruleset.
inline void PrepareRulesetProjectiles(uintptr_t base,size_t size){
    const bool ace_tick=JStarsAceSasuke::projectile_update.Size()!=0;
    if(ace_tick){
        JStarsMods::Require(!JStarsAceSasuke::observe_projectile_tick,"live frame capture shares an occupied projectile hook");
        using Tick=JStarsAceSasuke::NativeProjectileTick;
        JStarsAceSasuke::observe_projectile_tick=[](void* projectile,int advance,Tick tick){
            ActivityGate::NativeCall writer(world_access);
            tick(projectile,advance);
        };
    }
    const bool toriko_launch=JStarsToriko::launch_hook.Size()!=0;
    if(toriko_launch){
        JStarsMods::Require(!JStarsToriko::around_projectile_launch,"live frame capture shares an occupied projectile launch hook");
        using Launch=JStarsToriko::NativeLaunch;
        JStarsToriko::around_projectile_launch=[](void* owner,const void* row,const void* parent,Launch launch){
            ActivityGate::NativeCall writer(world_access);
            launch(owner,row,parent);
        };
    }
    PrepareProjectile(base,size,!toriko_launch);
    PrepareProjectileFlight(base,size,!ace_tick);
}
}
