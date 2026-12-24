// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_motion_probe.hpp"

namespace JStarsEffortBuckle {
using JStarsMotionProbe::Field;

inline constexpr int Action = 53;
inline constexpr float DurationScale = 1.5f;

struct Buckle {
    const void* record{};
    const float* exit_arguments{};
    int animation{-1};

    std::array<float, 2> ExtendedArguments() const {
        return {exit_arguments[0] * DurationScale, exit_arguments[1]};
    }
};

// Read the live receiver's own action bank. Clip IDs are local to that bank.
inline Buckle Find(const void* resource, int action = Action, bool allow_variants = false) {
    // The rear-facing crumple uses the same graph shape in action 130.
    // Effort Counter continues to request only its original front action 53.
    if (!resource || (action != Action && action != 130)) return {};
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* edges = Field<const unsigned char*>(resource, 0x20);
    const auto* conditions = Field<const unsigned char*>(resource, 0x30);
    const auto* arguments = Field<const float*>(resource, 0x40);
    const auto* row = Field<const void*>(resource, 0x50);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    if (!groups || !edges || !conditions || !arguments || !row || !records ||
        Field<uint32_t>(resource, 0x58) / 2 != 1 || Field<int>(row, 0) != action ||
        (!allow_variants && Field<int>(row, 4) != 0))
        return {};

    const auto group_count = Field<uint32_t>(resource, 0x18) / 2;
    const auto edge_count = Field<uint32_t>(resource, 0x28) / 2;
    const auto condition_count = Field<uint32_t>(resource, 0x38) / 2;
    const auto argument_count = Field<uint32_t>(resource, 0x48) / 2;
    const auto record_count = Field<uint32_t>(resource, 0x68) / 2;
    const auto entry_count = Field<uint16_t>(groups, 6);
    const auto entry_start = Field<uint16_t>(groups, 4);
    if (group_count < 3 || Field<uint16_t>(groups, 0) != 1 ||
        (allow_variants ? entry_count < 1 : entry_count != 1) || entry_start >= edge_count ||
        entry_count > edge_count - entry_start)
        return {};

    const auto* entry = edges + Field<uint16_t>(groups, 4) * 8;
    const auto buckle_group = Field<uint8_t>(entry, 0);
    if (!buckle_group || buckle_group >= group_count || Field<uint8_t>(entry, 1) ||
        Field<uint16_t>(entry, 6))
        return {};

    const auto* buckle = groups + buckle_group * 8;
    const auto record_id = Field<uint16_t>(buckle, 2);
    const auto exit_id = Field<uint16_t>(buckle, 4);
    if (Field<uint16_t>(buckle, 0) != 2 || Field<uint16_t>(buckle, 6) != 1 ||
        exit_id >= edge_count || record_id >= record_count)
        return {};

    const auto* exit = edges + exit_id * 8;
    const auto fall_group = Field<uint8_t>(exit, 0);
    const auto condition_id = Field<uint16_t>(exit, 4);
    if (!fall_group || fall_group == buckle_group || fall_group >= group_count ||
        Field<uint16_t>(groups + fall_group * 8, 0) != 2 || Field<uint8_t>(exit, 1) ||
        Field<uint16_t>(exit, 6) != 1 || condition_id >= condition_count)
        return {};

    const auto* condition = conditions + condition_id * 8;
    const auto first_argument = Field<uint16_t>(condition, 4);
    if (Field<uint32_t>(condition, 0) != 6 || Field<uint16_t>(condition, 6) != 2 ||
        first_argument + 2u > argument_count)
        return {};

    const auto* parameters = arguments + first_argument;
    const auto* record = records + record_id * 60;
    const int animation = Field<int16_t>(record, 0);
    return animation >= 0 && std::isfinite(parameters[0]) && parameters[0] > 0.f &&
                   parameters[0] <= 120.f && parameters[1] == 2.f
               ? Buckle{record, parameters, animation}
               : Buckle{};
}

inline uintptr_t base{};
inline JStarsTraining::EntryHook exit_condition_hook;
inline uint32_t battle_frame{};

struct Receiver {
    const void* fighter{};
    const void* animation_state{};
    const void* context{};
    uint32_t frame{};
    int source{-1};
};
inline thread_local std::array<Receiver, JStarsMotionProbe::battle_entity_slots> receivers;

inline void Arm(int id, int source, const void* fighter, uint32_t frame) {
    if (static_cast<unsigned>(id) < receivers.size())
        receivers[id] = {fighter, nullptr, nullptr, frame, source};
}

inline void Reset() { receivers = {}; }

inline Buckle ActiveBuckle(const void* context) {
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10) return {};
    const auto buckle = Find(Field<const void*>(context, 0x30));
    return Field<const void*>(context, 0x50) == buckle.record ? buckle : Buckle{};
}

inline Receiver* ArmedReceiver(const void* context) {
    if (!context) return nullptr;
    const auto id = static_cast<unsigned>(Field<int>(context, 8));
    if (id >= receivers.size()) return nullptr;
    auto& state = receivers[id];
    if (!state.fighter || battle_frame - state.frame > 120 ||
        JStarsMotionProbe::FindFighterComponent(id) != state.fighter)
        return nullptr;
    return &state;
}

inline int __attribute__((sysv_abi)) ExitCondition(void* evaluator, void* context, int branch,
                                                   const void* arguments) {
    using Evaluate = int (__attribute__((sysv_abi)) *)(void*, void*, int, const void*);
    const auto original = JStarsGuest::Cast<Evaluate>(exit_condition_hook.Original());
    if (const auto* state = ArmedReceiver(context);
        state && arguments && (state->context == context || battle_frame - state->frame <= 8)) {
        const auto buckle = ActiveBuckle(context);
        if (buckle.record && Field<const float*>(arguments, 0) == buckle.exit_arguments) {
            const auto extended = buckle.ExtendedArguments();
            const float* values = extended.data();
            std::array<unsigned char, 16> view{};
            std::memcpy(view.data(), arguments, view.size());
            std::memcpy(view.data(), &values, sizeof(values));
            return original(evaluator, context, branch, view.data());
        }
    }
    return original(evaluator, context, branch, arguments);
}

inline void Track(const void* runner, const void* context) {
    auto* state = ArmedReceiver(context);
    if (!state) return;
    const int id = Field<int>(context, 8);
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    if (!model || static_cast<const unsigned char*>(model) + 0x7c0 != runner) return;
    const auto buckle = ActiveBuckle(context);
    if (!buckle.record || Field<int>(model, 0x594) != Action) {
        if (state->context || battle_frame - state->frame > 8) *state = {};
        return;
    }
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
    using State = const void* (__attribute__((sysv_abi)) *)(const void*);
    const auto* presentation = JStarsGuest::Cast<Lookup>(base + 0x3cec0)(id);
    state->context = context;
    state->animation_state = presentation
        ? JStarsGuest::Cast<State>(base + 0x321ef0)(presentation) : nullptr;
}

inline float Scale(const void* state) {
    for (size_t id = 0; id < receivers.size(); ++id) {
        const auto& receiver = receivers[id];
        if (receiver.animation_state == state && receiver.context &&
            battle_frame - receiver.frame <= 120 &&
            JStarsMotionProbe::FindFighterComponent(static_cast<int>(id)) == receiver.fighter) {
            const auto* model = JStarsMotionProbe::LandingComponent(static_cast<int>(id), 3, 0x7b1340);
            if (model && Field<const void*>(model, 0x890) == receiver.context &&
                ActiveBuckle(receiver.context).record)
                return 1.f / DurationScale;
        }
    }
    return 1.f;
}

inline bool PrepareReaction(const void* model, void* descriptor) {
    const auto* context = Field<const void*>(model, 0x890);
    const auto* receiver = ArmedReceiver(context);
    if (!receiver) return false;
    const int action = Field<int>(descriptor, 4);
    if (action == Action && Field<int>(descriptor, 0x20) == receiver->source &&
        battle_frame - receiver->frame <= 8) {
        constexpr int hold = 45;
        constexpr float zero = 0.f;
        auto* fields = static_cast<unsigned char*>(descriptor);
        std::memcpy(fields + 0x24, &zero, sizeof(zero));
        std::memcpy(fields + 0x30, &zero, sizeof(zero));
        std::memcpy(fields + 0x2c, &hold, sizeof(hold));
        std::memcpy(fields + 0x38, &hold, sizeof(hold));
    }
    if (action != 22 || Field<int>(model, 0x594) != Action) return false;
    const auto buckle = ActiveBuckle(context);
    if (!buckle.record) return false;
    using Elapsed = float (__attribute__((sysv_abi)) *)(const void*);
    const float elapsed = JStarsGuest::Cast<Elapsed>(base + 0x2f2c50)(
        static_cast<const unsigned char*>(context) + 0x10);
    return elapsed >= 0.f && elapsed < buckle.ExtendedArguments()[0] / 30.f;
}

inline void Prepare(uintptr_t address, size_t size) {
    base = address;
    JStarsMotionProbe::track_extra_animation = &Track;
    JStarsMotionProbe::extra_animation_scale = &Scale;
    JStarsMotionProbe::intercept_selected_action = &PrepareReaction;
    auto patch = exit_condition_hook.Prepare(address, size, 0x26450,
        JStarsMods::Hex("554889e54156534883ec10488b01"),
        JStarsGuest::Address(&ExitCondition));
    patch.owner = "replus:effort-counter-buckle";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
