// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string_view>
namespace JStarsReleasePolicy {
inline constexpr unsigned Version=1;
inline constexpr std::string_view Marker="JSTARS_RELEASE_POLICY version=1 online_rulesets=original,replus,relite unfinished=0";
constexpr bool Replus(std::string_view rules){return rules=="replus";}
constexpr bool Finished(bool clone,bool detached_clone,bool flight,bool extra_jump,bool rollback,bool momo){
    return !(clone||detached_clone||flight||extra_jump||rollback||momo);
}
constexpr unsigned GameplayFeatures(bool tag,bool effort,bool stage){
    return unsigned(tag)|(unsigned(effort)<<1)|(unsigned(stage)<<2);
}
}
