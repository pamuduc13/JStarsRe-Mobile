// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace JStarsTag {
struct TeamSlots { int leader, partner, assist; };
inline constexpr std::array<TeamSlots, 2> Teams{{{0, 1, 4}, {2, 3, 5}}};
inline constexpr int FirstMenuRow(bool training) { return training ? 3 : 2; }
inline constexpr int MenuPlayers(int row, bool training, int tag_rows) {
    const int tag = row - FirstMenuRow(training);
    return tag >= 0 && tag < tag_rows ? tag + 1 : 0;
}
inline bool preview_enabled = false;

inline constexpr int ResolveBattleTarget(int owner, int candidate, int red, int red_reserve,
                                         int blue, int blue_reserve) {
    if (candidate < 0) return -1;
    if (candidate == red_reserve)
        return owner >= 0 && (owner == blue || owner == blue_reserve) ? red : -1;
    if (candidate == blue_reserve)
        return owner >= 0 && (owner == red || owner == red_reserve) ? blue : -1;
    return candidate;
}

inline constexpr int PlayerOption = 1;
inline constexpr int NativeCpuPlayer = 2;

constexpr bool IsTagPartnerSeat(int seat) {
    return seat == Teams[0].partner || seat == Teams[1].partner;
}

constexpr std::optional<int> FixedPlayerRole(int local_players, int seat) {
    if (local_players != 1 && local_players != 2) return {};
    if (seat == Teams[0].leader) return 0;
    if (seat == Teams[1].leader) return local_players == 2 ? 1 : NativeCpuPlayer;
    if (IsTagPartnerSeat(seat)) return NativeCpuPlayer;
    return {};
}

inline bool LockPlayerOption(bool tag_selection, int seat, std::span<const int> options) {
    if (!tag_selection || !FixedPlayerRole(1,seat)) return false;
    for (int option : options)
        if (option == PlayerOption) return true;
    return false;
}

constexpr bool IsTeamCommunicationDraw(uintptr_t return_rva) {
    // Widget 32 creates both contexts from battle_instruct.sfl.
    return return_rva == 0xc068d || return_rva == 0xc06a4;
}

enum class Direction { Up, Down, Left, Right };
enum class Phase { Idle, StartingAssist, Assist, StartingSidesteps, Sidesteps };
enum class Command { None, StartAssistFirst, StartAssistSecond, StartSidesteps, Cancel, SwitchLeader };
enum class AssistProgress { Starting, Playing, Finished, Failed };

constexpr int CpuTagStars(int difficulty){
    // Character Select maps 1 to 5 stars to native levels 0, 2, 7, 12, 16.
    if(difficulty<0)return 0;
    return 1+(difficulty>=2)+(difficulty>=7)+(difficulty>=12)+(difficulty>=16);
}

constexpr std::optional<Direction> CpuTagCommand(int stars,bool normal,bool attack,bool second,
                                                  bool prefer_attack,bool prefer_second){
    if(stars<2)return {};
    if(stars>=3 && (prefer_attack || !normal)){
        if(second && (prefer_second || !attack))return Direction::Down;
        if(attack)return Direction::Up;
    }
    return normal?std::optional{Direction::Left}:std::nullopt;
}

inline constexpr int FirstAssistAction = 109;
inline constexpr int LastAssistAsset = 20;

struct AssistSkill {
    int asset;
    int action;
    friend bool operator==(const AssistSkill&, const AssistSkill&) = default;
};

constexpr std::optional<AssistSkill> ResolveAssistSkill(Direction direction, std::span<const int> registered) {
    if (direction != Direction::Up && direction != Direction::Down) return {};
    const size_t index = direction == Direction::Up ? 0 : 1;
    if (index >= registered.size()) return {};
    const int asset = registered[index];
    // Character Select stores one-based pack IDs in registration order.
    // The support initializer subtracts one before selecting action 109+index.
    if (asset < 1 || asset > LastAssistAsset) return {};
    return AssistSkill{asset, FirstAssistAction + asset - 1};
}

inline constexpr int SidestepAction = 16;
inline constexpr int ForwardSidestepClip = 49;
inline constexpr int BackwardSidestepClip = 51;
inline bool ValidEntryHeight(float current, float start) {
    return std::isfinite(current) && std::isfinite(start) && std::abs(current - start) <= 0.75f;
}
inline std::optional<std::array<float,4>> NeutralEntryPosition(
    std::array<float,4> anchor, const std::array<float,4>& facing, Direction direction,
    float behind = 0.f) {
    if (direction != Direction::Left && direction != Direction::Right) return {};
    for (float value : anchor) if (!std::isfinite(value)) return {};
    const float length = std::hypot(facing[0], facing[2]);
    if (!std::isfinite(length) || length < .1f) return {};
    const float side = direction == Direction::Left ? -1.25f : 1.25f;
    anchor[0] += (facing[2] * side - facing[0] * behind) / length;
    anchor[2] += (-facing[0] * side - facing[2] * behind) / length;
    return anchor;
}

inline constexpr size_t ActionGroupSize = 8;
inline constexpr size_t ActionPoseSize = 60;

struct SidestepGroups {
    int forward;
    int backward;
    friend bool operator==(const SidestepGroups&, const SidestepGroups&) = default;
};

inline std::optional<SidestepGroups> ResolveSidestepGroups(std::span<const std::byte> groups,
                                                         std::span<const std::byte> poses) {
    const size_t group_count = groups.size() / ActionGroupSize;
    if (groups.size() % ActionGroupSize || poses.size() % ActionPoseSize || group_count > 255)
        return {};
    SidestepGroups result{-1, -1};
    for (size_t index = 1; index < group_count; ++index) {
        std::array<uint16_t, 2> group{};
        std::memcpy(group.data(), groups.data() + index * ActionGroupSize, sizeof(group));
        if (group[0] != 2) continue;
        if (group[1] >= poses.size() / ActionPoseSize) return {};
        std::array<int16_t, 3> pose{};
        std::memcpy(pose.data(), poses.data() + group[1] * ActionPoseSize, sizeof(pose));
        if (pose[2] != 0) continue;
        // Action 16 has a separate entry for each direction. Additional
        // copies of these clips may drive jump or character-specific variants.
        if (pose[0] == ForwardSidestepClip && result.forward < 0) result.forward = static_cast<int>(index);
        if (pose[0] == BackwardSidestepClip && result.backward < 0) result.backward = static_cast<int>(index);
    }
    if (result.forward < 0 || result.backward < 0) return {};
    return result;
}

constexpr bool IsHitReaction(int action) {
    // The native action banks reserve this contiguous block for dmg_* actions.
    return (action >= 47 && action <= 81) || action == 130 || action == 132 || action == 133;
}

constexpr bool AssistHandoffReady(bool skill_finished,bool grounded,int action,int animation) {
    if(!skill_finished || !grounded || animation<0 || animation>46)return false;
    // Native neutral/guard/locomotion states attest that the attack has
    // actually ended. Landing and skid poses still have recovery in state 0.
    if(animation==34 || animation==40 || animation==43)return false;
    return action==0 || action==1 || action==10 || action==11;
}

struct SidestepRequest {
    int actor;
    int group;
    int clip;
    uintptr_t row;
    friend bool operator==(const SidestepRequest&, const SidestepRequest&) = default;
};

struct NeutralSidesteps {
    std::array<SidestepRequest, 2> steps;
    friend bool operator==(const NeutralSidesteps&, const NeutralSidesteps&) = default;
};

inline std::optional<NeutralSidesteps> PlanNeutralSidesteps(bool grounded, int action,
                                                           SidestepRequest outgoing,
                                                           SidestepRequest incoming) {
    if (!grounded || action < 0 || IsHitReaction(action) || outgoing.actor == incoming.actor ||
        outgoing.clip != BackwardSidestepClip || incoming.clip != ForwardSidestepClip) return {};
    for (const auto& step : {outgoing, incoming})
        if (step.actor < 0 || step.group <= 0 || step.group > 255 || !step.row) return {};
    return NeutralSidesteps{{outgoing, incoming}};
}

class NeutralHandoffTimer {
    unsigned frames_ = 0;

public:
    static constexpr unsigned HandoffFrame = 10;

    bool Advance() {
        return frames_ < HandoffFrame && ++frames_ == HandoffFrame;
    }
    unsigned Frames() const { return frames_; }
};

struct BattleTeam {
    std::array<int, 2> fighters{-1, -1};
    int assist = -1;
};

struct Health {
    int current;
    int recoverable;
    int maximum;
    friend bool operator==(const Health&, const Health&) = default;
};

struct Stamina {
    int current;
    int capacity;
    bool broken;
    friend bool operator==(const Stamina&, const Stamina&) = default;
};
inline constexpr int LevelOneStamina=100000;
inline Stamina RecoverReserveStamina(Stamina value,int gain,int capacity_gain,int break_gain,int break_limit,unsigned hz){
    if((hz!=30 && hz!=60) || value.current<0 || value.current>value.capacity || value.capacity>200000 ||
       value.capacity<=0 || value.current>=LevelOneStamina)return value;
    const auto step=[hz](int rate){return rate>0 && rate<=200000?(hz==60?(rate+1)/2:rate):0;};
    if(!value.broken)value.capacity=std::max(value.capacity,std::min(LevelOneStamina,value.capacity+step(capacity_gain)));
    value.current=std::min(std::min(LevelOneStamina,value.capacity),value.current+step(value.broken?break_gain:gain));
    if(value.broken && break_limit>0 && value.current>=int(int64_t(break_limit)*4/10))value.broken=false;
    return value;
}

struct MeterHandoff {
    Health team_health;
    Stamina bench_stamina;
    Stamina incoming_stamina;
};

struct FighterMeters {
    Health health;
    Stamina stamina;
    friend bool operator==(const FighterMeters&, const FighterMeters&) = default;
};

// Component 6 owns both bars. The stamina-break flag shares a byte with
// other native state, so a restore must preserve every other bit.
inline constexpr size_t MeterComponentBytes = 0xc0;
inline constexpr size_t HealthOffset = 0xac;
inline constexpr size_t StatusOffset = 0x80;
inline constexpr std::byte StaminaBreak{0x40};

inline std::optional<FighterMeters> ReadFighterMeters(std::span<const std::byte> component) {
    if (component.size() < MeterComponentBytes) return {};
    std::array<int, 5> units{};
    std::memcpy(units.data(), component.data() + HealthOffset, sizeof(units));
    return FighterMeters{{units[0], units[1], units[2]},
                         {units[3], units[4], (component[StatusOffset] & StaminaBreak) != std::byte{}}};
}

inline std::optional<MeterHandoff> PlanMeterHandoff(Health leader_health, Stamina leader_stamina,
                                                   Stamina reserve_stamina) {
    const auto valid = [](Stamina stamina) {
        return stamina.current >= 0 && stamina.capacity > 0 && stamina.current <= stamina.capacity;
    };
    if (leader_health.current <= 0 || leader_health.current > leader_health.recoverable ||
        leader_health.recoverable > leader_health.maximum || !valid(leader_stamina) ||
        !valid(reserve_stamina)) return {};
    return MeterHandoff{leader_health, leader_stamina, reserve_stamina};
}

// Called at the handoff boundary after ownership and actor identity have been
// validated. The two snapshots let a canceled or stale plan leave both actors
// untouched if a hit or native meter update ran between prepare and commit.
inline bool CommitMeterHandoff(std::span<const std::byte> outgoing, std::span<std::byte> incoming,
                               const FighterMeters& from, const FighterMeters& to,
                               Stamina saved_incoming) {
    const auto first = reinterpret_cast<uintptr_t>(outgoing.data());
    const auto second = reinterpret_cast<uintptr_t>(incoming.data());
    const auto separation = first < second ? second - first : first - second;
    if (separation < MeterComponentBytes || ReadFighterMeters(outgoing) != from ||
        ReadFighterMeters(incoming) != to || to.health.current <= 0) return false;
    const auto plan = PlanMeterHandoff(from.health, from.stamina, saved_incoming);
    if (!plan) return false;
    const auto& health = plan->team_health;
    const auto& stamina = plan->incoming_stamina;
    const std::array units{health.current, health.recoverable, health.maximum,
                           stamina.current, stamina.capacity};
    std::memcpy(incoming.data() + HealthOffset, units.data(), sizeof(units));
    auto& status = incoming[StatusOffset];
    status = (status & ~StaminaBreak) | (stamina.broken ? StaminaBreak : std::byte{});
    return true;
}

// The native battle input producer reads the device from +0x08 on the
// local-human route and the CPU input index from +0x10 on the CPU route.
// Actor identity (+0x0c) belongs to the destination and never moves.
struct InputBinding {
    int device = -1;
    int source = -1;
    int route = 0;
    friend bool operator==(const InputBinding&, const InputBinding&) = default;
};

inline std::optional<std::array<InputBinding, 2>> PlanLocalInputHandoff(
    int outgoing_actor, InputBinding outgoing, int incoming_actor, InputBinding incoming) {
    if (outgoing_actor < 0 || incoming_actor < 0 || outgoing_actor == incoming_actor)
        return {};
    constexpr int local_human = 1;
    constexpr int local_cpu = 3;
    if (outgoing.route == local_cpu && incoming.route == local_cpu &&
        outgoing.source >= 0 && incoming.source >= 0 && outgoing.source != incoming.source)
        return std::array{outgoing, incoming}; // Each CPU keeps its own AI command source.
    if (outgoing.route != local_human || outgoing.device < 0 || outgoing.source < 0 ||
        incoming.route != local_cpu || incoming.source < 0 || outgoing.source == incoming.source)
        return {};
    // The source is the actor's roster index. The native input route uses
    // that index for CPU commands and to look up the local player slot.
    return std::array{InputBinding{incoming.device, outgoing.source, incoming.route},
                      InputBinding{outgoing.device, incoming.source, outgoing.route}};
}

struct LocalActorControl {
    int actor;
    InputBinding input;
    int replay_slot;
    int roster_slot=-1;
    friend bool operator==(const LocalActorControl&, const LocalActorControl&) = default;
};

struct LocalOwnership {
    std::array<LocalActorControl, 2> actors;
    int player_roster_slot;
    uintptr_t camera;
    int camera_actor;
    bool camera_active;
    friend bool operator==(const LocalOwnership&, const LocalOwnership&) = default;
};

struct OwnershipHandoff {
    LocalOwnership before;
    LocalOwnership after;
};
constexpr bool MoveViewport(bool network,int local_player){return !network || local_player>=0;}

inline std::optional<OwnershipHandoff> PlanLocalOwnershipHandoff(const LocalOwnership& current,bool network=false,
                                                                  bool replay_without_view=false) {
    const auto& [outgoing, incoming] = current.actors;
    if(network){
        if(outgoing.actor<0 || incoming.actor<0 || outgoing.actor==incoming.actor ||
           outgoing.input.route!=2 || incoming.input.route!=3 || outgoing.input.source<0 ||
           outgoing.input.source>=4 || incoming.input.source<0 || incoming.input.source>=4 ||
           outgoing.roster_slot<0 || incoming.roster_slot<0 ||
           outgoing.roster_slot>=4 || incoming.roster_slot>=4 || outgoing.roster_slot==incoming.roster_slot ||
           incoming.input.source!=incoming.roster_slot || current.player_roster_slot!=outgoing.roster_slot ||
           (current.camera && current.camera_actor!=outgoing.actor))return {};
        auto next=current;
        // The synchronized participant/source index travels with the human.
        // Replacing it with the incoming CPU's roster index reads the wrong
        // network participant (or an absent participant) on the next tick.
        std::swap(next.actors[0].input,next.actors[1].input);
        // Route 3 indexes the actor's AI record by roster slot (84e20 ->
        // 85430 -> f390 -> c570), rather than the human's packet source.
        // Keeping the reserve's former source would read another actor's AI.
        // Equal numeric sources are valid across the route-2/route-3 domains.
        next.actors[0].input.source=outgoing.roster_slot;
        next.player_roster_slot=incoming.roster_slot;
        next.camera_actor=incoming.actor;
        return OwnershipHandoff{current,next};
    }
    const auto bindings = PlanLocalInputHandoff(outgoing.actor, outgoing.input,
                                                incoming.actor, incoming.input);
    const bool owns_camera=current.camera && current.camera_active && current.camera_actor==outgoing.actor;
    if (!bindings || outgoing.input.route != 1 || (!owns_camera && !(replay_without_view && !current.camera)) ||
        current.player_roster_slot != outgoing.input.source ||
        outgoing.input.source < 0 || outgoing.input.source >= 4 || incoming.input.source >= 4 ||
        outgoing.input.source == incoming.input.source) return {};
    auto next = current;
    next.actors[0].input = (*bindings)[0];
    next.actors[1].input = (*bindings)[1];
    next.player_roster_slot = incoming.input.source;
    next.camera_actor = incoming.actor;
    return OwnershipHandoff{current, next};
}

template<class SetSlot, class SetInput, class SetCamera>
bool ApplyLocalOwnershipHandoff(const OwnershipHandoff& plan, const LocalOwnership& live,
                               SetSlot set_slot, SetInput set_input, SetCamera set_camera,bool network=false,
                               bool replay_without_view=false) {
    if (live != plan.before) return false;
    const auto checked = PlanLocalOwnershipHandoff(live,network,replay_without_view);
    if (!checked || checked->after != plan.after) return false;
    // The roster slot is consumed during native controller initialization.
    set_slot(plan.after.player_roster_slot);
    for (size_t i = 0; i < plan.after.actors.size(); ++i) set_input(i, plan.after.actors[i]);
    if(plan.after.camera)set_camera(plan.after.camera, plan.after.camera_actor);
    return true;
}

// Input is ordered by the native team descriptor. Actor IDs are resolved at
// battle start rather than carried over from Character Select.
inline std::optional<std::array<BattleTeam, 2>> ResolveRoster(
    const std::array<std::array<int, 4>, 2>& native, bool require_red_reserve = true) {
    std::array<int, 6> actors{
        native[0][0], native[0][1], native[1][0], native[1][1],
        native[0][2], native[1][2],
    };
    if (native[0][3] != -1 || native[1][3] != -1) return {};
    for (size_t i = 0; i < actors.size(); ++i) {
        if (actors[i] < 0) {
            if (i == 0 || i == 2 || (i == 1 && require_red_reserve) || actors[i] != -1) return {};
            continue;
        }
        for (size_t j = 0; j < i; ++j)
            if (actors[i] == actors[j]) return {};
    }
    return std::array<BattleTeam, 2>{{
        {{actors[0], actors[1]}, actors[4]}, {{actors[2], actors[3]}, actors[5]},
    }};
}

class DirectionEdge {
    uint32_t previous_ = 0;

public:
    static constexpr uint32_t Dpad = 0xf0;

    std::optional<Direction> Read(uint32_t buttons) {
        const auto fresh = (buttons & Dpad) & ~previous_;
        previous_ = buttons & Dpad;
        switch (fresh) {
        case 0x10: return Direction::Up;
        case 0x20: return Direction::Right;
        case 0x40: return Direction::Down;
        case 0x80: return Direction::Left;
        default: return {};
        }
    }

    static constexpr uint32_t ButtonsForGame(uint32_t buttons, bool tag_owns_dpad) {
        return tag_owns_dpad ? buttons & ~Dpad : buttons;
    }
};

// The native battle adapter supplies events from the current simulation tick.
// SwitchLeader is emitted when the caller reaches the requested handoff frame.
// The adapter must commit the handoff before it acknowledges that command.
class TagCooldown {
    // Exact 1/60-second game-time quanta: 180 units refill half in three
    // simulation seconds, at either supported update rate. No wall clock.
    unsigned units_=360;
public:
    static constexpr unsigned Full=360,Half=180;
    unsigned Units()const{return units_;}
    float Fraction()const{return float(units_)/Full;}
    static constexpr unsigned Cost(Direction direction,bool friendship=false){
        const unsigned stock=direction==Direction::Up || direction==Direction::Down?Full:Half;
        return friendship?stock/2:stock;
    }
    bool Ready(Direction direction,bool friendship=false)const{return units_>=Cost(direction,friendship);}
    bool Spend(Direction direction,bool friendship){
        if(!Ready(direction,friendship))return false;
        units_-=Cost(direction,friendship);
        return true;
    }
    void Advance(unsigned hz){
        if(hz!=30 && hz!=60)return;
        units_=std::min(Full,units_+60/hz);
    }
};

class TagState {
    Phase phase_ = Phase::Idle;
    int leader_ = 0;
    TagCooldown cooldown_;
    bool switch_ready_ = false;
    bool friendship_ = false;

public:
    int Leader() const { return leader_; }
    int Reserve() const { return 1 - leader_; }
    bool AdoptLeader(int leader) {
        if (phase_ != Phase::Idle || leader < 0 || leader > 1) return false;
        leader_ = leader;
        return true;
    }

    Phase CurrentPhase() const { return phase_; }
    float CooldownFraction()const{return cooldown_.Fraction();}
    bool CooldownReady(Direction direction,bool friendship=false)const{return cooldown_.Ready(direction,friendship);}
    void AdvanceCooldown(unsigned hz){cooldown_.Advance(hz);}
    void ResetCooldown(){cooldown_=TagCooldown{};}

    Command Request(Direction direction, bool grounded, bool hitstun,
                    bool reserve_available, unsigned assist_count, bool friendship=false) {
        if (phase_ != Phase::Idle || !cooldown_.Ready(direction,friendship) || hitstun || !reserve_available)
            return Command::None;
        switch (direction) {
        case Direction::Up:
        case Direction::Down: {
            const unsigned index = direction == Direction::Up ? 0 : 1;
            if (index >= assist_count) return Command::None;
            friendship_ = friendship;
            phase_ = Phase::StartingAssist;
            return index == 0 ? Command::StartAssistFirst : Command::StartAssistSecond;
        }
        case Direction::Left:
        case Direction::Right:
            if (!grounded) return Command::None;
            friendship_ = friendship;
            phase_ = Phase::StartingSidesteps;
            return Command::StartSidesteps;
        }
        return Command::None;
    }

    void Started(bool accepted) {
        if (phase_ == Phase::StartingAssist){
            if(accepted)cooldown_.Spend(Direction::Up,friendship_);
            phase_ = accepted ? Phase::Assist : Phase::Idle;
        }else if (phase_ == Phase::StartingSidesteps)
            phase_ = accepted ? Phase::Sidesteps : Phase::Idle;
    }

    Command Tick(bool hitstun, bool reserve_available, bool skill_ended, bool handoff_due) {
        if (phase_ == Phase::Idle) return Command::None;
        if (hitstun || !reserve_available) {
            phase_ = Phase::Idle;
            switch_ready_ = false;
            return Command::Cancel;
        }
        if (phase_ == Phase::Assist && skill_ended) {
            phase_ = Phase::StartingSidesteps;
            return Command::StartSidesteps;
        }
        if (phase_ == Phase::Sidesteps && handoff_due && !switch_ready_) {
            switch_ready_ = true;
            return Command::SwitchLeader;
        }
        return Command::None;
    }

    bool FinishSwitch(bool committed) {
        if (phase_ != Phase::Sidesteps || !switch_ready_) return false;
        phase_ = Phase::Idle;
        switch_ready_ = false;
        if (committed) {
            leader_ = Reserve();
            cooldown_.Spend(Direction::Left,friendship_);
        }
        return committed;
    }

    bool FinishAssistSwitch(bool committed) {
        if(phase_!=Phase::Assist)return false;
        phase_=Phase::Idle;
        switch_ready_=false;
        if(committed)leader_=Reserve();
        return committed;
    }
};
}
