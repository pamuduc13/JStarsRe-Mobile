// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace JStarsTraining {
enum class TrainingSpeed { Normal, ThreeQuarter, Half, Quarter, FrameStep };
inline constexpr std::array SpeedLabels{
    u"Speed: 1x", u"Speed: 0.75x", u"Speed: 0.50x", u"Speed: 0.25x",
    u"Speed: Frame by frame (D-Pad Right)"};

struct TrainingTools {
    TrainingSpeed speed=TrainingSpeed::Normal;
    bool action_states=false, hitboxes=false;
    void NextSpeed() {
        speed=static_cast<TrainingSpeed>((static_cast<size_t>(speed)+1)%SpeedLabels.size());
    }
};

// Admit full native battle ticks. Never change the game's authored time step.
// Track the physical edge even while paused so menu input cannot queue a tick.
struct TrainingCadence {
    TrainingSpeed speed=TrainingSpeed::Normal;
    unsigned phase=0;
    bool right_down=false;

    bool Allow(TrainingSpeed selected,bool right,bool battle_can_tick) {
        const bool pressed=right && !right_down;
        right_down=right;
        if(selected!=speed){speed=selected;phase=0;}
        if(!battle_can_tick){phase=0;return false;}
        if(speed==TrainingSpeed::FrameStep)return pressed;
        const unsigned numerator=4-static_cast<unsigned>(speed);
        phase+=numerator;
        if(phase<4)return false;
        phase-=4;
        return true;
    }
};

enum class FighterState { Unknown, Ready, Movement, Attack, Recovery };
inline FighterState ClassifyFighterState(int action,int animation) {
    // The movement and landing traces identify these shared actions and clips.
    // Unknown actions retain their ID in the display.
    if((action==0 || action==8 || action==9 || action==22) && animation==34)
        return FighterState::Recovery;
    if(action==0 && animation==43)return FighterState::Recovery;
    if(action==0 || action==1)return FighterState::Ready;
    if(action==8 || action==9 || action==10 || action==11 || action==22)
        return FighterState::Movement;
    if((action>=23 && action<=25) || action==35 || action==44 || action==45)
        return FighterState::Attack;
    return FighterState::Unknown;
}

enum class AttackShapeKind { Segment, Capsule, Box };
struct AttackShape {
    AttackShapeKind kind{};
    bool fighter_body=false;
    std::array<float,20> values{};
};
inline bool ValidAttackShape(const AttackShape& shape) {
    const size_t count=shape.kind==AttackShapeKind::Segment?8:
                       shape.kind==AttackShapeKind::Capsule?9:20;
    for(size_t i=0;i<count;++i)
        if(!std::isfinite(shape.values[i]) || std::abs(shape.values[i])>10000.f)return false;
    if(shape.kind==AttackShapeKind::Box)
        return shape.values[0]>0 && shape.values[1]>0 && shape.values[2]>0;
    return shape.kind==AttackShapeKind::Segment || shape.values[8]>0;
}
struct FighterSample { int action=-1, animation=-1; };
struct TrainingToolFrame {
    TrainingTools settings;
    std::array<FighterSample,2> fighters{};
    std::array<AttackShape,64> attacks{};
    size_t attack_count=0;
};
}
