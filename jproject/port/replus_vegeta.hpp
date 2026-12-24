// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <mutex>
#include "death_beam_repeat.hpp"
#include "replus_ace_sasuke.hpp"
#include "replus_crumple.hpp"
#include "replus_dash.hpp"
#include "replus_kenshin_cancel.hpp"

namespace JStarsVegeta {
using JStarsMotionProbe::Field;
constexpr int Vegeta = 9;
constexpr int ThirdSquare = 25;
constexpr int Triangle = 35;
constexpr int BigBang = 89;
constexpr float PursuitSpeed = 28.f;
constexpr unsigned Slots = JStarsMotionProbe::battle_entity_slots;

enum class Cast { Base, SuperSaiyan, SquareCancel };
constexpr unsigned HitLimit(Cast cast) {
    return cast == Cast::SuperSaiyan ? 62 : 31;
}
constexpr bool SlowerRepeat(int hz, Cast cast) {
    return hz == 60 && cast != Cast::SuperSaiyan;
}
constexpr bool DashPhase(int action, int clip) {
    return (action == 11 || action == 13) && (clip == 42 || clip == 45);
}

struct Actor {
    const void* model{};
    bool pursuit{};
    bool square_cancel{};
    bool big_bang_active{};
    int buffered_command{};
    unsigned cast_id{};
};
struct Projectile {
    const void* object{};
    const void* clock_record{};
    int effect{-1};
    unsigned cast_id{};
};
struct HitCount {
    unsigned id{};
    Cast cast{};
    std::array<unsigned char, Slots> hits{};
};
struct FighterState {
    Actor actor;
    unsigned last_cast{};
    std::array<HitCount, 4> casts{};
    // Native projectile objects can be reused on the next summon. The
    // effect handle and native start callback delimit each object's lifetime.
    std::array<Projectile, 12> effects{};
    unsigned next_effect{};
};

inline uintptr_t base{};
inline std::mutex state_mutex;
inline std::array<FighterState, Slots> fighters{};
inline void (*previous_motion)(void*){};

template<class Fn> inline auto Native(uintptr_t rva) {
    return JStarsGuest::Cast<Fn>(base + rva);
}
using IntQuery = int (__attribute__((sysv_abi)) *)(int);
using PtrQuery = const void* (__attribute__((sysv_abi)) *)(int);
using SetEffectClock = void (__attribute__((sysv_abi)) *)(int,float);

inline bool IsVegeta(int id) {
    return static_cast<unsigned>(id) < Slots && Native<IntQuery>(0x3cd40)(id) == Vegeta;
}
inline bool SuperSaiyan(int id) {
    // Native branch condition 28 uses the form query. Its implementation
    // assumes an initialized form component, so check the owner first.
    return Native<PtrQuery>(0x3cd90)(id) && Native<IntQuery>(0x3ce50)(id) > 0;
}
inline const void* Model(int id) {
    return JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
}
inline const void* ActionContext(const void* model, int id) {
    if (!model) return nullptr;
    const auto* context = Field<const void*>(model, 0x890);
    return context && Field<uintptr_t>(context, 0) == base + 0x7aef10 &&
        Field<int>(context, 8) == id ? context : nullptr;
}
inline int RecordIndex(const void* context, const void* record) {
    if (!record) return -1;
    const auto* resource = Field<const void*>(context, 0x30);
    if (!resource) return -1;
    const auto start = Field<uintptr_t>(resource, 0x60);
    const auto end = Field<uint32_t>(resource, 0x68) / 2;
    const auto current = reinterpret_cast<uintptr_t>(record);
    return start && current >= start && (current - start) % 60 == 0 &&
        (current - start) / 60 < end ? static_cast<int>((current - start) / 60) : -1;
}
constexpr bool StrongStringRecord(int index) {
    // The second Triangle is record 25. The 139–141 and 328–329
    // follow-up branches are unique to the continuing heavy string.
    return (index >= 24 && index <= 28) || (index >= 31 && index <= 37);
}

inline void Reset() {
    std::scoped_lock lock(state_mutex);
    fighters = {};
}
inline Actor& CurrentActor(int id, const void* model) {
    auto& actor = fighters[id].actor;
    if (actor.model != model) actor = {model};
    return actor;
}
inline void BeginCast(int id, Actor& actor, bool ssj) {
    auto& state = fighters[id];
    const auto sequence = ++state.last_cast;
    actor.cast_id = sequence;
    actor.big_bang_active = true;
    auto& count = state.casts[sequence % state.casts.size()];
    count = {sequence, actor.square_cancel ? Cast::SquareCancel :
        ssj ? Cast::SuperSaiyan : Cast::Base, {}};
}
inline HitCount* FindCast(int id, unsigned sequence) {
    auto& state = fighters[id];
    auto& cast = state.casts[sequence % state.casts.size()];
    return sequence && sequence == cast.id ? &cast : nullptr;
}
inline Projectile* FindProjectile(int source, const void* object, int effect) {
    for (auto& entry : fighters[source].effects)
        if (entry.object == object && entry.effect == effect) return &entry;
    return nullptr;
}

inline void TickActor(void* actor) {
    if (previous_motion) previous_motion(actor);
    const int action = Field<int>(actor, 0xb4);
    const int id = Field<int>(actor, 8);
    if (!IsVegeta(id)) return;
    auto* model = const_cast<void*>(Model(id));
    const auto* context = ActionContext(model,id);
    if (!context) return;
    const auto* record = Field<const void*>(context, 0x50);
    const int clip = record ? Field<int16_t>(record, 0) : -1;
    const int model_action = Field<int>(model, 0x594);
    if (model_action != action) return;
    const int index = action == Triangle ? RecordIndex(context, record) : -1;
    const bool ssj = (action == Triangle || action == BigBang) && SuperSaiyan(id);
    {
        std::scoped_lock lock(state_mutex);
        auto& state = CurrentActor(id,model);
        if (action == Triangle) state.pursuit = ssj && StrongStringRecord(index);
        else if (action != 11 && action != 13) state.pursuit = false;
        if (action == BigBang) {
            if (!state.big_bang_active) BeginCast(id,state,ssj);
        } else {
            state.big_bang_active = false;
            if (action != ThirdSquare) state.square_cancel = false;
        }
        if (action != ThirdSquare) state.buffered_command = 0;
    }
    if (action != ThirdSquare || clip < 89 || clip > 90) return;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    const float step = Field<float>(actor, 0xbe4);
    if (!(step > 0.f && step <= .1f) || !fighter || Field<int>(fighter, 0xac) <= 0 ||
        Field<int>(fighter, 0xb8) <= 0 || JStarsMotionProbe::StaminaBroken(id) ||
        (JStarsEffortCounter::enabled && JStarsEffortCounter::InParryExchange(id))) return;
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    if (!input) return;
    using Command = int (__attribute__((sysv_abi)) *)(const void*, int);
    const auto command = Field<Command>(Field<const void*>(input, 0), 0x60);
    // The standing OCM routes commands 19, 18 and 17 to Ki Explosion,
    // Big Bang and Rush Shot. Reuse those clean entry variants from Square 3.
    struct Route { int command, action; };
    constexpr Route routes[]{{19,90}, {18,89}, {17,88}};
    int pressed{};
    for (const auto& route : routes)
        if (command(input, route.command)) { pressed = route.command; break; }
    int selected{};
    {
        std::scoped_lock lock(state_mutex);
        auto& state = CurrentActor(id,model);
        if (pressed) state.buffered_command = pressed;
        if (clip == 90) selected = std::exchange(state.buffered_command,0);
    }
    for (const auto& route : routes) {
        if (route.command != selected) continue;
        if (route.action == BigBang) {
            std::scoped_lock lock(state_mutex);
            CurrentActor(id,model).square_cancel = true;
        }
        if (!JStarsKenshinCancel::StartSpecial(model, id, ThirdSquare, route.action,
                                               "vegeta_third_square_cancel")) {
            std::scoped_lock lock(state_mutex);
            CurrentActor(id,model).square_cancel = false;
        }
        return;
    }
}

inline const void* AdjustMovement(int id, int index, const void* record) {
    if (index != 71 || !IsVegeta(id)) return record;
    const auto* model = Model(id);
    if (!model || Field<int>(model,0x594) != Triangle) return record;
    const auto* context = ActionContext(model,id);
    if (!context) return record;
    const int phase = RecordIndex(context,Field<const void*>(context,0x50));
    if ((phase != 26 && phase != 28) || !SuperSaiyan(id)) return record;
    // Preserve the heavy string's own vertical curve, expiry and direction.
    // Only copy the horizontal speed from the Square–Triangle pursuit row.
    static constexpr std::array<uint32_t,7> authored{0x3f800000,6,0,0,0x40400000,0,1};
    static constexpr auto faster = [] {
        auto row = authored;
        row[5] = std::bit_cast<uint32_t>(PursuitSpeed);
        return row;
    }();
    if (std::memcmp(record,authored.data(),sizeof(authored)) != 0) return record;
    JStarsLatency::Record("vegeta_heavy_pursuit_row",id,phase,28);
    return faster.data();
}

inline bool AdjustDash(const void* actor,std::array<float,4>& proposed) {
    if (!DashPhase(Field<int>(actor,0xb4),Field<int>(actor,0x158))) return false;
    const int id = Field<int>(actor,8);
    if (!IsVegeta(id)) return false;
    const auto* model = Model(id);
    const float step = Field<float>(actor,0xbe4);
    const float x = Field<float>(actor,0xa70), z = Field<float>(actor,0xa78);
    const float speed = std::hypot(x,z);
    if (!(step > 0.f && step <= .1f && std::isfinite(speed) && speed > .05f)) return false;
    {
        std::scoped_lock lock(state_mutex);
        if (!model || !CurrentActor(id,model).pursuit) return false;
    }
    if (!SuperSaiyan(id)) return false;
    const float correction = (PursuitSpeed / speed - 1.f) * step;
    proposed[0] += x * correction;
    proposed[2] += z * correction;
    JStarsLatency::Record("vegeta_heavy_dash",id,Field<int>(actor,0x158),28);
    return true;
}

inline void StartProjectile(const void* object,const void*) {
    const int id = Field<int>(object,8);
    if (!IsVegeta(id)) return;
    const auto* model = Model(id);
    const bool big_bang = model && Field<int>(model,0x594) == BigBang;
    const bool ssj = big_bang && SuperSaiyan(id);
    const int effect = Field<int>(object,0x14);
    std::scoped_lock lock(state_mutex);
    auto& state = fighters[id];
    for (auto& entry : state.effects)
        if (entry.object == object) entry = {};
    if (!big_bang || effect < 0) return;
    auto& actor = CurrentActor(id,model);
    if (!actor.big_bang_active) BeginCast(id,actor,ssj);
    state.effects[state.next_effect++ % state.effects.size()] = {object,nullptr,effect,actor.cast_id};
    JStarsLatency::Record("vegeta_big_bang_spawn",id,effect,HitLimit(FindCast(id,actor.cast_id)->cast));
}

inline bool RepeatClock(const void* object) {
    if (JStarsRate::mode != 60 || Field<int>(object,0x270) != BigBang) return false;
    const int id = Field<int>(object,8);
    if (!IsVegeta(id)) return false;
    std::scoped_lock lock(state_mutex);
    const auto* track = FindProjectile(id,object,Field<int>(object,0x14));
    const auto* cast = track ? FindCast(id,track->cast_id) : nullptr;
    return cast && SlowerRepeat(60,cast->cast);
}
inline void TickProjectile(void* object,const void* record) {
    if (JStarsRate::mode != 30 || Field<int>(object,0x270) != BigBang ||
        Field<int16_t>(record,0x94) != 0) return;
    const int id = Field<int>(object,8), effect = Field<int>(object,0x14);
    if (effect < 0 || !IsVegeta(id)) return;
    {
        std::scoped_lock lock(state_mutex);
        auto* track = FindProjectile(id,object,effect);
        const auto* cast = track ? FindCast(id,track->cast_id) : nullptr;
        if (!cast || cast->cast != Cast::SuperSaiyan || track->clock_record == record) return;
        track->clock_record = record;
    }
    // Keep native contact spacing at 30 Hz and make room for the additional
    // Super Saiyan pulses by extending the repeating effect's active phase.
    const float rate = Field<float>(record,0x84);
    if (rate > 0.f && std::isfinite(rate)) Native<SetEffectClock>(0x2450a0)(effect,rate * .5f);
}

struct FinalContact {
    const void* collision{};
    const void* hit{};
    int source{-1};
    int target{-1};
    bool active{};
};
inline thread_local FinalContact final_contact{};

inline int ProduceContact(void* collision,void* hit,const void* point,const void* body,
                          const void* bank,JStarsCrumple::Produce original) {
    const auto* object = body ? Field<const void*>(body,0x28) : nullptr;
    if (!object || Field<int>(object,0x270) != BigBang)
        return original(collision,hit,point,body,bank);
    const auto* owner = Field<const void*>(collision,0x10);
    const int id = Field<int>(object,8), effect = Field<int>(object,0x14);
    const int target = owner ? Field<int>(owner,8) : -1;
    if (effect < 0 || !IsVegeta(id) || static_cast<unsigned>(target) >= Slots)
        return original(collision,hit,point,body,bank);
    Cast cast{};
    unsigned cast_id{};
    int hits = -1;
    {
        std::scoped_lock lock(state_mutex);
        const auto* track = FindProjectile(id,object,effect);
        const auto* count = track ? FindCast(id,track->cast_id) : nullptr;
        if (count) {
            cast_id = count->id;
            hits = count->hits[target];
            cast = count->cast;
        }
    }
    if (hits < 0) return original(collision,hit,point,body,bank);
    const int limit = HitLimit(cast);
    if (hits >= limit) return 0;
    struct Restore {
        FinalContact previous = final_contact;
        ~Restore() { final_contact = previous; }
    } restore;
    final_contact = {collision,hit,id,target,cast == Cast::SquareCancel && hits + 1 == limit};
    const int accepted = original(collision,hit,point,body,bank);
    if (accepted && (Field<int>(hit,0x14) == 1 || Field<int>(hit,0x14) == 2) &&
        Field<int>(hit,0x64) > 0) {
        std::scoped_lock lock(state_mutex);
        if (auto* count_state = FindCast(id,cast_id)) {
            const auto count = ++count_state->hits[target];
            JStarsLatency::Record("vegeta_big_bang_hit",id,target,count);
        }
    }
    return accepted;
}

inline bool FinishCrumple(void* collision,void* hit,int source,int defense,int,
                          int rear,int flags,JStarsMotionProbe::ReactionBuilder original) {
    const auto& finish = final_contact;
    if (!finish.active || finish.collision != collision || finish.hit != hit || finish.source != source ||
        defense != 0 || (Field<int>(hit,0x14) != 1 && Field<int>(hit,0x14) != 2)) return false;
    const auto* victim = JStarsMotionProbe::FindFighterComponent(finish.target);
    const auto* model = Model(finish.target);
    if (!model || !victim || Field<int>(victim,0xac) <= 0) return false;
    const int action = Field<int>(model,0x594);
    if (action >= 60 && action <= 65) return false;
    const auto* standing = Native<PtrQuery>(0x3e440)(0);
    if (!standing) return false;
    alignas(16) std::array<unsigned char,0xd0> candidate{};
    std::memcpy(candidate.data(),hit,candidate.size());
    original(collision,candidate.data(),source,3,0,0,rear,standing,flags);
    const int reaction = Field<int>(candidate.data(),0x10);
    if ((reaction != 53 && reaction != 130) || Field<int>(candidate.data(),0x14) != 1) return false;
    std::memcpy(hit,candidate.data(),candidate.size());
    JStarsLatency::Record("vegeta_big_bang_crumple",source,finish.target,reaction);
    return true;
}

inline void Prepare(uintptr_t address) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    base = address;
    JStarsAceSasuke::reset_extra_character_state = &Reset;
    previous_motion = JStarsMotionProbe::after_motion;
    JStarsMotionProbe::after_motion = &TickActor;
    JStarsMotionProbe::replace_movement_record = &AdjustMovement;
    JStarsMotionProbe::observe_projectile_start = &StartProjectile;
    JStarsReplus::adjust_pursuit_speed = &AdjustDash;
    JStarsDeathBeam::extra_repeat_clock = &RepeatClock;
    JStarsAceSasuke::before_projectile_tick = &TickProjectile;
    JStarsCrumple::adjust_effect_contact = &ProduceContact;
    JStarsCrumple::adjust_effect_reaction = &FinishCrumple;
}
}
