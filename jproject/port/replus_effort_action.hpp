// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include <deque>
#include "replus_effort_moves.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsEffortAction {
using JStarsEffortCounter::CounterMove;
using JStarsMotionProbe::Field;
// A throw's victim-dependent actor state is not a valid standalone counter.
// Play its copied animation graph through the fighter's real normal-attack
// action instead of overwriting a throw handler with an incompatible handler.
constexpr int RuntimeAction(CounterMove move) { return move.action == 131 ? 23 : move.action; }

inline constexpr int Guard = 1;
inline constexpr int GuardBreak = 3;
inline constexpr uint32_t Signature = 0x4f41464c;
inline constexpr uint16_t LocalEdge = 0xffff;
inline constexpr std::array<size_t, 11> Widths{8, 8, 8, 4, 8, 60, 12, 4, 32, 12, 16};
using Tables = std::array<std::span<const unsigned char>, Widths.size()>;

struct Group {
    uint16_t kind{}, record{}, first_edge{}, edge_count{};
};
struct Edge {
    uint8_t group{}, selector{};
    uint16_t link{}, first_condition{}, condition_count{};
};
struct Condition {
    uint32_t kind{};
    uint16_t first_argument{}, argument_count{};
};
static_assert(sizeof(Group) == 8 && sizeof(Edge) == 8 && sizeof(Condition) == 8);

struct Graph {
    std::vector<unsigned char> bytes;
    size_t terminal{};
    bool ordinary_strike{};
};

template<class T>
inline void Append(std::vector<unsigned char>& output, const T& value) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
    output.insert(output.end(), bytes, bytes + sizeof(value));
}

inline bool SplitTables(std::span<const unsigned char> source, Tables& tables) {
    if (source.size() < 4 || Field<uint32_t>(source.data(), 0) != Signature) return false;
    source = source.subspan(4);
    for (size_t i = 0; i < Widths.size(); ++i) {
        if (source.size() < 4) return false;
        const auto count = Field<uint32_t>(source.data(), 0);
        source = source.subspan(4);
        if (count > 4096 || count > source.size() / Widths[i]) return false;
        tables[i] = source.first(count * Widths[i]);
        source = source.subspan(tables[i].size());
    }
    return true;
}

inline std::span<const unsigned char> StockAsset(int id, int action, const void** runner = nullptr) {
    using Lookup = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using Asset = const unsigned char* (__attribute__((sysv_abi)) *)(const void*, int);
    const auto base = JStarsMotionProbe::guest_base;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    if (!fighter) return {};
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(base + 0x7e5bb8), 0);
    const auto* model = JStarsGuest::Cast<Lookup>(base + 0x8b0e0)(manager, id, 3);
    if (!model || Field<uintptr_t>(model, 0) != base + 0x7b1340) return {};
    const auto* data = Field<Asset>(Field<const void*>(model, 0), 0x50)(model, action);
    MEMORY_BASIC_INFORMATION info{};
    if (!data || !VirtualQuery(data, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return {};
    const size_t remaining = info.RegionSize -
        (reinterpret_cast<uintptr_t>(data) - reinterpret_cast<uintptr_t>(info.BaseAddress));
    if (runner) *runner = static_cast<const unsigned char*>(model) + 0x7c0;
    return {data, std::min<size_t>(remaining, 65536)};
}

inline int16_t AttackRecord(const Tables& tables, size_t record) {
    const auto* phase = tables[5].data() + record * Widths[5];
    const auto first = Field<uint16_t>(phase, 0x28);
    if (!Field<uint16_t>(phase, 0x2a) || first >= tables[6].size() / Widths[6]) return -1;
    return Field<int16_t>(tables[6].data(), first * Widths[6]);
}

inline int16_t SquareAttack(int id) {
    Tables tables;
    if (!SplitTables(StockAsset(id, 23), tables)) return -1;
    // The second rush pose is the native ordinary grounded Square strike.
    const auto group_count = tables[0].size() / sizeof(Group);
    for (size_t group = 1; group < group_count; ++group) {
        const auto phase = Field<Group>(tables[0].data(), group * sizeof(Group));
        if (phase.kind != 2 || phase.record >= tables[5].size() / Widths[5]) continue;
        if (Field<int16_t>(tables[5].data(), phase.record * Widths[5]) == 83) {
            const auto hit = AttackRecord(tables, phase.record);
            if (hit >= 0) return hit;
        }
    }
    return -1;
}

inline Graph Isolate(std::span<const unsigned char> source, CounterMove move, int16_t fallback,
                     bool presentation_only = false) {
    Tables original;
    if (!SplitTables(source, original) || original[4].size() != 8 ||
        Field<int>(original[4].data(), 0) != move.action ||
        move.group <= 0 || move.group >= 255 ||
        static_cast<size_t>(move.group) >= original[0].size() / sizeof(Group))
        return {};

    const auto entry = Field<Group>(original[0].data(), 0);
    const auto selected = Field<Group>(original[0].data(), move.group * sizeof(Group));
    const size_t record_count = original[5].size() / Widths[5];
    if (entry.kind != 1 || selected.kind != 2 || selected.record >= record_count ||
        Field<int16_t>(original[5].data(), selected.record * Widths[5]) != move.animation)
        return {};

    std::vector<Group> groups(original[0].size() / sizeof(Group));
    groups[0] = {1, entry.record, 0, 1};
    std::vector<Edge> edges{{static_cast<uint8_t>(move.group), 0, LocalEdge, 0, 0}};
    std::vector<Condition> conditions;
    std::array<bool, 256> visited{};
    const bool guard_pose = move.action == Guard;
    const bool goku_teleport = move.action == 90 && move.animation == 342;
    const bool replace_strike = move.action == 131 || goku_teleport ||
                                (move.action == 88 && move.animation == 302) ||
                                (move.action == 90 && move.animation == 326) ||
                                (move.action == 26 && move.animation == 334);
    std::vector<uint16_t> borrowed_records;
    uint16_t impact_record = selected.record;
    bool has_impact_pose = !goku_teleport;
    int current = guard_pose ? 0 : move.group;
    bool has_attack = false;
    // The real guard pose normally releases as soon as R1 is no longer
    // held. The parry owns that pose until retaliation begins.
    if (guard_pose) groups[move.group] = {2, selected.record, 0, 0};

    // Preserve the donor's input-free continuation through any strike and
    // recovery poses. Gameplay branches that inspect command input, a grab
    // victim, or a prior hit do not belong to the borrowed move.
    while (current > 0 && current < 255 && !visited[current] && edges.size() < 16) {
        if (static_cast<size_t>(current) >= groups.size()) return {};
        visited[current] = true;
        auto group = Field<Group>(original[0].data(), current * sizeof(Group));
        if (group.kind != 2 || group.record >= record_count ||
            group.first_edge + static_cast<size_t>(group.edge_count) > original[1].size() / sizeof(Edge))
            return {};
        borrowed_records.push_back(group.record);
        if (!goku_teleport && AttackRecord(original, impact_record) < 0 &&
            AttackRecord(original, group.record) >= 0)
            impact_record = group.record;
        if (goku_teleport && Field<int16_t>(original[5].data(), group.record * Widths[5]) == 343) {
            impact_record = group.record;
            has_impact_pose = true;
        }
        has_attack |= AttackRecord(original, group.record) >= 0;

        Edge continuation{};
        bool found = false;
        for (size_t i = 0; i < group.edge_count; ++i) {
            const auto edge = Field<Edge>(original[1].data(), (group.first_edge + i) * sizeof(Edge));
            if (edge.first_condition + static_cast<size_t>(edge.condition_count) >
                original[2].size() / sizeof(Condition)) return {};
            bool input_free = edge.condition_count != 0;
            for (size_t j = 0; j < edge.condition_count; ++j) {
                const auto condition = Field<Condition>(
                    original[2].data(), (edge.first_condition + j) * sizeof(Condition));
                input_free &= condition.kind == 1 || condition.kind == 6;
            }
            if (input_free) {
                continuation = edge;
                found = true;
            }
        }

        const auto first_condition = static_cast<uint16_t>(conditions.size());
        // Gintoki's throw continues from the kick into a victim-dependent
        // recovery and a four-second idle wait. Only the kick belongs to this
        // standalone counter; its native animation-end condition releases us.
        const bool finish_kick = move.action == 131 && move.animation == 335 &&
            Field<int16_t>(original[5].data(), group.record * Widths[5]) == 335;
        if (!finish_kick && found && continuation.group > 0) {
            if (continuation.selector || continuation.link != LocalEdge) return {};
            for (size_t j = 0; j < continuation.condition_count; ++j) {
                const auto condition = Field<Condition>(
                    original[2].data(), (continuation.first_condition + j) * sizeof(Condition));
                if (condition.first_argument + static_cast<size_t>(condition.argument_count) >
                    original[3].size() / Widths[3]) return {};
                conditions.push_back(condition);
            }
        } else {
            // Handled by ApplyBranch. Stock exits use a selector in the
            // other (OCM) runner, whose active command belongs to the move
            // interrupted by this parry.
            continuation = {0, 0, LocalEdge, 0, 1};
            conditions.push_back({1, 0, 0});
        }
        continuation.first_condition = first_condition;
        group.first_edge = static_cast<uint16_t>(edges.size());
        group.edge_count = 1;
        groups[current] = group;
        edges.push_back(continuation);
        current = continuation.group;
    }
    const bool use_square = !guard_pose && !presentation_only && (replace_strike || !has_attack);
    if (current || !has_impact_pose || (!guard_pose && edges.size() < 2) ||
        (use_square && fallback < 0)) return {};

    Graph result;
    result.ordinary_strike = !guard_pose && !presentation_only && (use_square || move.action > 46);
    Append(result.bytes, Signature);
    Append(result.bytes, static_cast<uint32_t>(groups.size()));
    for (const auto& group : groups) Append(result.bytes, group);
    Append(result.bytes, static_cast<uint32_t>(edges.size()));
    for (const auto& edge : edges) {
        if (!edge.group) result.terminal = result.bytes.size();
        Append(result.bytes, edge);
    }
    Append(result.bytes, static_cast<uint32_t>(conditions.size()));
    for (const auto& condition : conditions) Append(result.bytes, condition);

    for (size_t i = 3; i < original.size(); ++i) {
        const bool add_attack = i == 6 && use_square;
        const auto count = static_cast<uint32_t>(original[i].size() / Widths[i]);
        Append(result.bytes, count + static_cast<uint32_t>(add_attack));
        const auto offset = result.bytes.size();
        result.bytes.insert(result.bytes.end(), original[i].begin(), original[i].end());
        if (i == 5 && (presentation_only || (move.action == 131 && move.animation == 351))) {
            // Naruto's native throw movement travels behind its captured victim.
            // This counter retains its pose, without that victim-relative travel.
            const int16_t stationary = -1;
            for (const auto record : borrowed_records) {
                auto* pose = result.bytes.data() + offset + record * Widths[5];
                std::memcpy(pose + 10, &stationary, sizeof(stationary));
                if (presentation_only) std::memset(pose + 40, 0, 20);
            }
        }
        if (i == 5 && use_square) {
            // Remove the grab/counter detector, but retain the successful
            // strike's own bones, geometry and authored activation time.
            // A Square window on a throw pose expires before the limb hits.
            const uint32_t empty = 0;
            for (const auto record : borrowed_records)
                std::memcpy(result.bytes.data() + offset + record * Widths[5] + 0x28,
                            &empty, sizeof(empty));
            const auto index = static_cast<uint16_t>(original[6].size() / Widths[6]);
            const uint16_t span = 1;
            auto* record = result.bytes.data() + offset + impact_record * Widths[5];
            std::memcpy(record + 0x28, &index, sizeof(index));
            std::memcpy(record + 0x2a, &span, sizeof(span));
        }
        if (add_attack) {
            const auto native = AttackRecord(original, impact_record);
            Append(result.bytes, std::array<int16_t, 6>{native >= 0 ? native : fallback,
                                                       -1, 0, 0, 0, -1});
        }
    }
    return result;
}

inline bool BindCarrier(Graph& graph, std::span<const unsigned char> carrier, int action) {
    Tables output, native;
    if (!SplitTables(graph.bytes, output) || !SplitTables(carrier, native) ||
        output[4].size() != 8 || native[4].size() != 8 || Field<int>(native[4].data(), 0) != action)
        return false;
    const size_t offset = output[4].data() - graph.bytes.data();
    std::memcpy(graph.bytes.data() + offset, native[4].data(), 8);
    return true;
}

struct Slot {
    const void* fighter{};
    const void* runner{};
    const void* stock{};
    const Graph* graph{};
    CounterMove move{};
    uint32_t queued_frame{};
    bool pending{};
    bool stationary{};
    alignas(16) std::array<float, 4> origin{};
    bool hold_facing{};
    alignas(16) std::array<float, 4> facing{};
};

inline JStarsTraining::EntryHook branch_hook;
inline thread_local std::deque<Graph> graphs;
inline thread_local std::array<Slot, JStarsMotionProbe::battle_entity_slots> slots{};

struct Handler {
    void* actor{};
    int action{};
    std::array<uintptr_t, 2> original{}, normal{};
    bool installed{};
    bool entered{};
    uint32_t queued_frame{};
};
inline thread_local std::array<Handler, JStarsMotionProbe::battle_entity_slots> handlers{};
inline void __attribute__((sysv_abi, aligned(16))) RetaliationState(void*, int);
inline void RestoreHandler(Handler& handler) {
    if (!handler.installed || !handler.actor) return;
    auto* location = static_cast<unsigned char*>(handler.actor) + 0x1f8 + handler.action * 16;
    if (Field<std::array<uintptr_t, 2>>(location, 0) ==
        std::array<uintptr_t, 2>{JStarsGuest::Address(&RetaliationState), 0})
        std::memcpy(location, handler.original.data(), 16);
    handler.installed = false;
}
inline void __attribute__((sysv_abi, aligned(16))) RetaliationState(void* actor, int event) {
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (id >= handlers.size()) return;
    auto& handler = handlers[id];
    if (!handler.installed || handler.actor != actor) return;
    auto target = handler.normal[0];
    auto* self = static_cast<unsigned char*>(actor) + handler.normal[1];
    if (target & 1) target = Field<uintptr_t>(Field<const void*>(self, 0), target - 1);
    using State = void (__attribute__((sysv_abi)) *)(void*, int);
    JStarsGuest::Cast<State>(target)(self, event);
    if (Field<int>(actor, 0xb4) == handler.action) handler.entered = true;
    else if (handler.entered) RestoreHandler(handler);
}
inline void RetireHandler(int id) {
    auto& handler = handlers[id];
    if (!handler.installed) return;
    const auto* controller = JStarsMotionProbe::LandingComponent(id, 4, 0x7b13c0);
    if (!controller || Field<void*>(controller, 0x28) != handler.actor) {
        handler = {}; return; // Actor identity retired; do not touch freed storage.
    }
    if (Field<int>(handler.actor, 0xb4) == handler.action) handler.entered = true;
    else if (handler.entered ||
             Field<uint32_t>(reinterpret_cast<const void*>(JStarsMotionProbe::guest_base + 0x81f370), 0)
                 - handler.queued_frame > 3)
        RestoreHandler(handler);
}
inline bool InstallHandler(int id, int action) {
    if (action <= 46) return true;
    const auto* controller = JStarsMotionProbe::LandingComponent(id, 4, 0x7b13c0);
    auto* actor = controller ? Field<void*>(controller, 0x28) : nullptr;
    if (!actor || Field<int>(actor, 8) != id) return false;
    auto& handler = handlers[id];
    if (handler.actor == actor) RestoreHandler(handler);
    const auto original = Field<std::array<uintptr_t, 2>>(actor, 0x1f8 + action * 16);
    const auto normal = Field<std::array<uintptr_t, 2>>(actor, 0x1f8 + 23 * 16);
    const std::array<uintptr_t, 2> replacement{JStarsGuest::Address(&RetaliationState), 0};
    if (!original[0] || !normal[0] || (replacement[0] & 1)) return false;
    handler = {actor, action, original, normal, true};
    handler.queued_frame = Field<uint32_t>(
        reinterpret_cast<const void*>(JStarsMotionProbe::guest_base + 0x81f370), 0);
    // Successful grab/counter states expect a previously captured victim or
    // incoming-hit context. Borrow the ordinary attack state, as Tag Attack
    // Assists do, while retaining this move's ID, animation and native hitbox.
    std::memcpy(static_cast<unsigned char*>(actor) + 0x1f8 + action * 16,
                replacement.data(), 16);
    return true;
}

inline uint32_t Frame() {
    return Field<uint32_t>(reinterpret_cast<const void*>(JStarsMotionProbe::guest_base + 0x81f370), 0);
}

inline bool Loaded(const Slot& slot) {
    return slot.runner && slot.graph &&
        Field<const void*>(slot.runner, 0x20) == slot.graph->bytes.data() + 8;
}

inline bool Available(int id, CounterMove move) {
    if (static_cast<unsigned>(id) >= slots.size() || move.action <= 0 || move.animation < 0 ||
        !JStarsMotionProbe::NativeActionRow(id, move.action))
        return false;
    const auto source = StockAsset(id, move.action);
    Tables tables;
    if (move.action == GuardBreak)
        return SplitTables(source, tables) && tables[5].size() >= Widths[5] &&
            Field<int16_t>(tables[5].data(), 0) == move.animation;
    auto graph = Isolate(source, move, move.action == Guard ? -1 : SquareAttack(id));
    return !graph.bytes.empty() && (RuntimeAction(move) == move.action ||
        BindCarrier(graph, StockAsset(id, RuntimeAction(move)), RuntimeAction(move)));
}

inline bool Start(int id, CounterMove move) {
    if (static_cast<unsigned>(id) >= slots.size() || move.action <= 0 || move.animation < 0) return false;
    const auto* row = JStarsMotionProbe::NativeActionRow(id, RuntimeAction(move));
    if (!row) return false;
    if (move.action == GuardBreak) {
        if (!Available(id, move)) return false;
        JStarsMotionProbe::DispatchActorAction(id, 0, row);
        return true;
    }
    const void* runner = nullptr;
    const auto source = StockAsset(id, move.action, &runner);
    auto graph = Isolate(source, move, move.action == Guard ? -1 : SquareAttack(id));
    if (graph.bytes.empty()) return false;
    const auto carrier = RuntimeAction(move) == move.action ? source : StockAsset(id, RuntimeAction(move));
    if (RuntimeAction(move) != move.action && !BindCarrier(graph, carrier, RuntimeAction(move))) return false;
    alignas(16) JStarsMotionProbe::CloneTransform position{};
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    const bool stationary = fighter && Field<int>(fighter, 0x3c) == 4 && move.action == 131;
    if (stationary && !JStarsMotionProbe::ReadCloneTransform(id, position)) return false;

    // Parsed tables and branch pointers stay live in the native component.
    // Retain each unique immutable graph for the lifetime of the game thread.
    const auto existing = std::find_if(graphs.begin(), graphs.end(), [&graph](const Graph& other) {
        return graph.bytes == other.bytes;
    });
    const Graph* resident;
    if (existing == graphs.end()) {
        graphs.push_back(std::move(graph));
        resident = &graphs.back();
    } else resident = &*existing;

    if (!InstallHandler(id, RuntimeAction(move))) return false;
    slots[id] = {fighter, runner, carrier.data(),
                 resident, move, Frame(), true};
    slots[id].stationary = stationary;
    slots[id].origin = {position[12], position[13], position[14], 1.f};
    JStarsMotionProbe::DispatchActorAction(id, 0, row);
    return true;
}

inline const void* ReplaceResource(void* runner, const void* stock) {
    if (!stock) return stock;
    for (size_t i = 0; i < slots.size(); ++i) {
        auto& slot = slots[i];
        if (!slot.pending || slot.runner != runner || slot.stock != stock) continue;
        slot.pending = false;
        if (Frame() - slot.queued_frame <= 3 &&
            JStarsMotionProbe::FindFighterComponent(static_cast<int>(i)) == slot.fighter)
            return slot.graph->bytes.data();
    }
    return stock;
}

inline bool IsActive(int id, int action, int starting_clip) {
    if (static_cast<unsigned>(id) >= slots.size()) return false;
    const auto& slot = slots[id];
    return RuntimeAction(slot.move) == action && slot.move.animation == starting_clip &&
           slot.fighter == JStarsMotionProbe::FindFighterComponent(id) && Loaded(slot);
}

inline bool OwnsRetaliation(int id) {
    if (static_cast<unsigned>(id) >= slots.size()) return false;
    const auto& slot = slots[id];
    return slot.move.action > GuardBreak && IsActive(id, RuntimeAction(slot.move), slot.move.animation);
}

inline void ReleaseGuard(int id) {
    if (static_cast<unsigned>(id) >= slots.size()) return;
    auto& slot = slots[id];
    if (slot.move.action != Guard) return;
    const bool current = slot.fighter == JStarsMotionProbe::FindFighterComponent(id) && Loaded(slot);
    slot = {};
    if (current) {
        const auto* neutral = JStarsMotionProbe::NativeActionRow(id, 0);
        if (neutral) JStarsMotionProbe::DispatchActorAction(id, 0, neutral);
    }
}

inline bool (*additional_branch)(void*, const void*){};
inline void __attribute__((sysv_abi)) ApplyBranch(void* runner, const void* edge) {
    if (additional_branch && additional_branch(runner, edge)) return;
    using Function = void (__attribute__((sysv_abi)) *)(void*, const void*);
    const auto* context = edge ? Field<const void*>(runner, 0xd0) : nullptr;
    if (context && Field<uintptr_t>(context, 0) == JStarsMotionProbe::guest_base + 0x7aef10) {
        const int id = Field<int>(context, 8);
        if (static_cast<unsigned>(id) < slots.size()) {
            auto& slot = slots[id];
            if (slot.runner != runner || !Loaded(slot) || !slot.graph->terminal ||
                edge != slot.graph->bytes.data() + slot.graph->terminal) {
                JStarsGuest::Cast<Function>(branch_hook.Original())(runner, edge);
                return;
            }
            const bool current = slot.fighter == JStarsMotionProbe::FindFighterComponent(id);
            slot = {};
            if (current) {
                const auto* neutral = JStarsMotionProbe::NativeActionRow(id, 0);
                if (neutral) JStarsMotionProbe::DispatchActorAction(id, 0, neutral);
            }
            return;
        }
    }
    JStarsGuest::Cast<Function>(branch_hook.Original())(runner, edge);
}

inline void Prepare(uintptr_t base, size_t size) {
    if (branch_hook.Size()) return;
    JStarsMotionProbe::replace_action_resource = &ReplaceResource;
    auto patch = branch_hook.Prepare(base, size, 0x89ac0,
        JStarsMods::Hex("554889e5415741564154534883ec20"),
        JStarsGuest::Address(&ApplyBranch));
    patch.owner = "replus:effort-counter-action-exit";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
