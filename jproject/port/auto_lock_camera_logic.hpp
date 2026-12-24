// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>

namespace JStarsAutoLockCamera {
inline constexpr unsigned SelectHeld=1u, OppositeShoulder=2u;
inline unsigned SelectState(unsigned state,bool down) {
    if(down && !(state&SelectHeld))state^=OppositeShoulder;
    return down?state|SelectHeld:state&~SelectHeld;
}

// CUSA01593 follow-camera parameters. Only the local lateral anchor changes;
// the other angles describe pitch/elevation and retain their native values.
struct alignas(16) FollowParameters {
    std::array<std::byte,0x90> bytes{};
    float Get(size_t offset) const {
        float value{};std::memcpy(&value,bytes.data()+offset,sizeof(value));return value;
    }
    void Set(size_t offset,float value) {
        std::memcpy(bytes.data()+offset,&value,sizeof(value));
    }
    bool MirrorShoulder() {
        constexpr std::array offsets{size_t{0},size_t{0x18},size_t{0x1c},
                                     size_t{0x20},size_t{0x88},size_t{0x8c}};
        for(const auto offset:offsets)if(!std::isfinite(Get(offset)))return false;
        Set(0,-Get(0));
        return true;
    }
};

struct FollowPose {
    std::array<float,4> eye{},aim{};
    bool Valid() const {
        for(unsigned i=0;i<3;++i)
            if(!std::isfinite(eye[i])||!std::isfinite(aim[i]))return false;
        return true;
    }
    bool operator==(const FollowPose&) const=default;
};

// Translate the actual world-space camera across its actor's framing plane.
// This changes the perspective rather than mirroring a viewport or any HUD.
// It also works when the authored lateral parameter is zero.
inline bool OppositeFraming(FollowPose& pose,const std::array<float,3>& actor,float& lateral) {
    if(!pose.Valid())return false;
    for(float value:actor)if(!std::isfinite(value))return false;
    const float dx=pose.aim[0]-pose.eye[0],dz=pose.aim[2]-pose.eye[2];
    const float length=std::hypot(dx,dz);
    if(!(length>.001f))return false;
    const float right_x=dz/length,right_z=-dx/length;
    lateral=(actor[0]-pose.eye[0])*right_x+(actor[2]-pose.eye[2])*right_z;
    if(!std::isfinite(lateral))return false;
    // A centered authored shot has no sign to negate. Give that shot a
    // useful opposite shoulder instead of silently leaving it centered.
    const float framing=std::abs(lateral)<.05f?-.75f:lateral;
    const float shift_x=2.f*framing*right_x,shift_z=2.f*framing*right_z;
    for(auto* point:{&pose.eye,&pose.aim}){
        (*point)[0]+=shift_x;(*point)[2]+=shift_z;
    }
    return true;
}
}
