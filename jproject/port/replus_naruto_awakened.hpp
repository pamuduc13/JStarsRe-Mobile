// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_effort_strike.hpp"
#include "replus_naruto_cloak_model.hpp"
#include "replus_tsuna_air.hpp"

namespace JStarsNarutoAwakened {
using JStarsEffortAction::Append;
using JStarsEffortAction::Condition;
using JStarsEffortAction::Edge;
using JStarsEffortAction::Group;
using JStarsEffortAction::LocalEdge;
using JStarsEffortAction::Tables;
using JStarsEffortAction::Widths;

inline constexpr int Character = 4;
inline constexpr int FirstSquare = 23, SecondSquare = 24;
inline constexpr int Combo = 25, TriangleFirst = 35, TriangleSecond = 36, SageFlip = 104;
inline constexpr uint8_t CloakTriangleVariant = 2;
inline constexpr int BackSquareHoldFrames = 6;
inline constexpr int GuardSquare = 29, GuardTriangle = 131, CloakRasengan = 91, SquareTriangle = 28;
inline constexpr uintptr_t ModelRunner = 0x7aeea0;
inline constexpr uintptr_t MoveCloneControl = 0x7b2310, SecondCloneControl = 0x7b2210;
inline constexpr uintptr_t RasenganCloneControl = 0x7b2590;
inline constexpr uintptr_t CloneAppearance = 0x7ad560, FighterAppearance = 0x7ad860;
inline constexpr int FirstKick = 2, FirstRecovery = 3, CloakStartup = 5, CloakSpin = 6;
inline constexpr int CloakRecovery = 7, SecondKick = 8, Recovery = 9;
inline constexpr int CloakOpenerHit = 10, CloakOpenerRecovery = 11;
inline constexpr uint32_t Square = 1u << 4, Triangle = 1u << 5, Circle = 1u << 17;
inline constexpr int WindowFirst = 21, WindowEnd = 50;
inline constexpr int SpinEnd = 33, KickReentry = 26;
inline constexpr int ClosingHitDelay = 16, RasenganFrame = 57;
inline constexpr int LateSpinHitDelay = 14;
inline constexpr int DashLandingStart = 29 - (10 + 16);
inline constexpr int CloakOpenerSeek = 11 - 8;
inline constexpr int GroundBounce = 62;
inline constexpr float JabReach = 0.75f;
inline uintptr_t base{};
inline JStarsTraining::EntryHook describe_hit_hook;
inline JStarsTraining::EntryHook clone_command_hook, clone_dispatch_hook, clone_start_hook, clone_retire_hook;
inline const void* (*previous_resource)(void*, const void*){};
inline const void* (*previous_record)(void*, const void*){};
inline bool (*previous_branch)(void*, const void*){};
inline void (*previous_track)(const void*, const void*){};
inline void (*previous_after_phase)(void*, const void*){};
inline void (*previous_after_start)(void*, const void*, int, int){};
inline float (*previous_clock)(const void*){};

template<class T> inline T Field(const void* object, size_t offset) {
    return object ? JStarsMotionProbe::Field<T>(object, offset) : T{};
}
template<class T> inline void Write(void* destination, size_t offset, const T& value) {
    std::memcpy(static_cast<unsigned char*>(destination) + offset, &value, sizeof(value));
}
template<class Function> inline auto Native(size_t offset) {
    return JStarsGuest::Cast<Function>(base + offset);
}

inline bool Awakened(int id) {
    if (static_cast<unsigned>(id) >= JStarsMotionProbe::battle_entity_slots) return false;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    if (!fighter || Field<int>(fighter, 0x3c) != Character || Field<int>(fighter, 0xac) <= 0) return false;
    // Use the owner and form lookup used by the game's own condition 28.
    using Query = int (__attribute__((sysv_abi)) *)(int);
    using Resolve = int (__attribute__((sysv_abi)) *)(int, int);
    const int owner = Native<Resolve>(0x3b740)(Native<Query>(0x3ccf0)(id), 0);
    return owner == id && Native<Query>(0x3ce50)(owner) == 2;
}

struct Asset {
    int action;
    unsigned groups;
    size_t size;
    uint64_t hash;
};
inline constexpr std::array Assets{
    Asset{FirstSquare, 13, 2056, 0x260737ff24c63424},
    Asset{SecondSquare, 8, 1304, 0xa2865522f396b114},
    Asset{25, 8, 1200, 0x30e78fb993dcc184},
    Asset{45, 5, 884, 0xc8dad43f87829903},
    Asset{8, 14, 3584, 0x9d836c6260203ded},
    Asset{9, 9, 2232, 0x975416950a9d8a7d},
    Asset{TriangleFirst, 13, 1660, 0x914342dc44a7f9b6},
    Asset{TriangleSecond, 4, 776, 0x1ff11485f699f5e1},
    Asset{CloakRasengan, 30, 5136, 0xd2b85e383e49ca09},
};
inline constexpr Asset DashSquare{41, 5, 752, 0xc5e643407f27071c};
inline std::array<std::atomic<const unsigned char*>, Assets.size()> graphs{};
inline std::mutex graph_mutex;

inline void KeepBranch(std::vector<unsigned char>& groups, unsigned index, unsigned choice) {
    auto entry = Field<Group>(groups.data(), index * sizeof(Group));
    entry.first_edge += static_cast<uint16_t>(choice);
    entry.edge_count = 1;
    Write(groups.data(), index * sizeof(Group), entry);
}

inline void AllowSageSquare(const std::vector<unsigned char>& groups,
                            std::vector<unsigned char>& edges, unsigned group) {
    // The exact stock graph is verified before this edit. Its first edge
    // is the Square cancel to action 38, with the Sage form test last.
    const auto first = Field<Group>(groups.data(), group * sizeof(Group));
    const size_t offset = first.first_edge * sizeof(Edge);
    auto square = Field<Edge>(edges.data(), offset);
    --square.condition_count;
    Write(edges.data(), offset, square);
}

inline bool ReadStock(const Asset& asset, std::span<const unsigned char> stock, Tables& tables) {
    return stock.size() >= asset.size &&
        JStarsMotionProbe::SaikiAssetFingerprint(stock.data(), asset.size) == asset.hash &&
        JStarsEffortAction::SplitTables(stock.first(asset.size), tables);
}

inline uint16_t AppendPose(const Tables& donor, const Group& group, std::vector<unsigned char>& poses,
                           std::array<std::vector<unsigned char>, 5>& pose_data) {
    std::array<unsigned char, Widths[5]> pose{};
    std::memcpy(pose.data(), donor[5].data() + group.record * pose.size(), pose.size());
    for (size_t i = 0; i < pose_data.size(); ++i) {
        const size_t width = Widths[6 + i];
        const size_t index = 0x28 + 4 * i;
        const size_t start = Field<uint16_t>(pose.data(), index) * width;
        const size_t count = Field<uint16_t>(pose.data(), index + 2) * width;
        auto& target = pose_data[i];
        Write(pose.data(), index, static_cast<uint16_t>(target.size() / width));
        const auto data = donor[6 + i].subspan(start, count);
        target.insert(target.end(), data.begin(), data.end());
    }
    const auto index = static_cast<uint16_t>(poses.size() / pose.size());
    Append(poses, pose);
    return index;
}

inline void AppendCloakOpener(const Tables& donor, const Edge& idle,
                              std::vector<unsigned char>& groups, std::vector<unsigned char>& edges,
                              std::vector<unsigned char>& conditions, std::vector<unsigned char>& arguments,
                              std::vector<unsigned char>& poses,
                              std::array<std::vector<unsigned char>, 5>& pose_data) {
    for (int i = CloakOpenerHit; i <= CloakOpenerRecovery; ++i) {
        const auto source = Field<Group>(donor[0].data(), (8 + i - CloakOpenerHit) * sizeof(Group));
        const auto first = static_cast<uint16_t>(edges.size() / sizeof(Edge));
        // Keep the original buffered Square check and its hit/recovery timing.
        auto square = Field<Edge>(donor[1].data(), (source.first_edge + 1) * sizeof(Edge));
        const auto condition_start = square.first_condition;
        square = {CloakStartup, 0, LocalEdge, static_cast<uint16_t>(conditions.size() / sizeof(Condition)),
                  square.condition_count};
        for (unsigned j = 0; j < square.condition_count; ++j) {
            auto condition = Field<Condition>(donor[2].data(), (condition_start + j) * sizeof(Condition));
            const auto values = donor[3].subspan(condition.first_argument * sizeof(float),
                                                 condition.argument_count * sizeof(float));
            condition.first_argument = static_cast<uint16_t>(arguments.size() / sizeof(float));
            arguments.insert(arguments.end(), values.begin(), values.end());
            Append(conditions, condition);
        }
        Append(edges, square);
        Append(edges, i == CloakOpenerRecovery ? idle : Edge{CloakOpenerRecovery, 0, LocalEdge,
                                                            idle.first_condition, idle.condition_count});
        Append(groups, Group{source.kind, AppendPose(donor, source, poses, pose_data), first, 2});
    }
}

inline std::vector<unsigned char> BuildGraph(const Asset& asset, std::span<const unsigned char> stock,
                                             std::span<const unsigned char> opener = {},
                                             std::span<const unsigned char> followup = {},
                                             std::span<const unsigned char> dash = {}) {
    Tables original;
    if (stock.size() != asset.size ||
        JStarsMotionProbe::SaikiAssetFingerprint(stock.data(), stock.size()) != asset.hash ||
        !JStarsEffortAction::SplitTables(stock, original) ||
        original[0].size() != asset.groups * sizeof(Group) ||
        Field<int>(original[4].data(), 0) != asset.action) return {};

    std::vector<unsigned char> groups(original[0].begin(), original[0].end());
    std::vector<unsigned char> edges(original[1].begin(), original[1].end());
    std::vector<unsigned char> conditions, arguments, poses;
    std::array<std::vector<unsigned char>, 5> pose_data;
    switch (asset.action) {
    case 8:
    case 9:
        // Drop just the form check on Triangle from both airborne jump states.
        // Keep the native Triangle input check and command destination.
        for (size_t offset = 0; offset < edges.size(); offset += sizeof(Edge)) {
            auto edge = Field<Edge>(edges.data(), offset);
            if (edge.condition_count != 2) continue;
            const auto* condition = original[2].data() +
                edge.first_condition * sizeof(JStarsEffortAction::Condition);
            const auto input = Field<JStarsEffortAction::Condition>(condition, 0);
            const auto form = Field<JStarsEffortAction::Condition>(condition, sizeof(input));
            if (input.kind != 7 || input.argument_count != 1 ||
                Field<float>(original[3].data(), input.first_argument * sizeof(float)) != 15.f ||
                form.kind != 28 || form.argument_count != 2) continue;
            --edge.condition_count;
            Write(edges.data(), offset, edge);
        }
        break;
    case FirstSquare:
        KeepBranch(groups, 5, 1);
        KeepBranch(groups, 10, 1);
        break;
    case SecondSquare:
        KeepBranch(groups, 4, 1);
        break;
    case Combo: {
        Tables opener_tables, followup_tables, dash_tables;
        if (!ReadStock(Assets[0], opener, opener_tables) || !ReadStock(Assets[1], followup, followup_tables) ||
            !ReadStock(DashSquare, dash, dash_tables)) return {};
        KeepBranch(groups, 4, 1);
        KeepBranch(groups, FirstKick, 1);
        KeepBranch(groups, CloakSpin, 1);
        const auto finish = Field<Edge>(edges.data(),
            Field<Group>(groups.data(), FirstKick * sizeof(Group)).first_edge * sizeof(Edge));
        const auto kick = Field<Group>(groups.data(), FirstKick * sizeof(Group));
        const auto recovery = Field<Group>(groups.data(), FirstRecovery * sizeof(Group));
        poses.assign(original[5].begin(), original[5].end());
        auto end = finish;
        end.group = Recovery;
        Append(groups, Group{kick.kind, kick.record, static_cast<uint16_t>(edges.size() / sizeof(Edge)), 1});
        Append(edges, end);
        Append(groups, recovery);
        // Borrow the grounded dash recovery's clip and playback speed only.
        // Keep the kick's recovery commands, including its normal exit.
        const auto dash_landing = Field<Group>(dash_tables[0].data(), 4 * sizeof(Group));
        const auto* landing_pose = dash_tables[5].data() + dash_landing.record * Widths[5];
        std::array<unsigned char, Widths[5]> landing{};
        std::memcpy(landing.data(), poses.data() + recovery.record * landing.size(), landing.size());
        Write(landing.data(), 0, Field<int16_t>(landing_pose, 0));
        Write(landing.data(), 0x14, Field<float>(landing_pose, 0x14));
        auto first_recovery = recovery;
        first_recovery.record = static_cast<uint16_t>(poses.size() / landing.size());
        Append(poses, landing);
        Write(groups.data(), FirstRecovery * sizeof(Group), first_recovery);
        const auto idle = Field<Edge>(edges.data(), recovery.first_edge * sizeof(Edge));
        for (size_t i = 0; i < pose_data.size(); ++i)
            pose_data[i].assign(original[6 + i].begin(), original[6 + i].end());
        conditions.assign(original[2].begin(), original[2].end());
        arguments.assign(original[3].begin(), original[3].end());
        AppendCloakOpener(opener_tables, idle, groups, edges, conditions, arguments, poses, pose_data);
        // Square → Square uses the Cloak's second strike, including its original
        // lead-in and hit. The third strike contains a separate slam.
        for (int i = CloakStartup; i <= CloakRecovery; ++i) {
            const auto source = Field<Group>(followup_tables[0].data(), i * sizeof(Group));
            auto target = Field<Group>(groups.data(), i * sizeof(Group));
            target.record = AppendPose(followup_tables, source, poses, pose_data);
            Write(groups.data(), i * sizeof(Group), target);
        }
        original[2] = conditions;
        original[3] = arguments;
        original[5] = poses;
        for (size_t i = 0; i < pose_data.size(); ++i) original[6 + i] = pose_data[i];
        break;
    }
    case 45: {
        // The base aerial Triangle graph already contains all three poses.
        // Its landing follow-up explicitly excludes form 2.
        const auto landing = Field<Group>(groups.data(), 3 * sizeof(Group));
        auto follow = Field<Edge>(edges.data(), landing.first_edge * sizeof(Edge));
        --follow.condition_count;
        Write(edges.data(), landing.first_edge * sizeof(Edge), follow);
        break;
    }
    case TriangleFirst: {
        // Both usual openings use the Base/Sage attack. A third, explicit
        // entry keeps the native Cloak attack for the third Triangle press.
        KeepBranch(groups, 5, 1);
        KeepBranch(groups, 10, 1);
        AllowSageSquare(groups, edges, 2);
        auto entry = Field<Group>(groups.data(), 0);
        const uint16_t first = entry.first_edge;
        entry.first_edge = static_cast<uint16_t>(edges.size() / sizeof(Edge));
        for (uint16_t i = 0; i < entry.edge_count; ++i)
            Append(edges, Field<Edge>(original[1].data(), (first + i) * sizeof(Edge)));
        Append(edges, Edge{12, 0, LocalEdge, 0, 0});
        ++entry.edge_count;
        Write(groups.data(), 0, entry);
        break;
    }
    case TriangleSecond:
        AllowSageSquare(groups, edges, 2);
        AllowSageSquare(groups, edges, 3);
        break;
    case CloakRasengan: {
        // The stock Cloak combo entry has the right pickup hit records but
        // reuses Base's clips until recovery. Use the parallel Cloak clips
        // while retaining the combo's timings, motion and attack bundles.
        constexpr std::array<unsigned, 5> combo_groups{24, 22, 23, 25, 26};
        poses.assign(original[5].begin(), original[5].end());
        for (size_t i = 0; i < combo_groups.size(); ++i) {
            const auto native_pose = Field<Group>(groups.data(), (i + 1) * sizeof(Group));
            const auto combo_pose = Field<Group>(groups.data(), combo_groups[i] * sizeof(Group));
            const auto clip = Field<int16_t>(poses.data(), native_pose.record * Widths[5]);
            Write(poses.data(), combo_pose.record * Widths[5], clip);
        }
        original[5] = poses;
        break;
    }
    }
    original[0] = groups;
    original[1] = edges;
    std::vector<unsigned char> bytes;
    Append(bytes, JStarsEffortAction::Signature);
    for (size_t i = 0; i < original.size(); ++i) {
        Append(bytes, static_cast<uint32_t>(original[i].size() / Widths[i]));
        bytes.insert(bytes.end(), original[i].begin(), original[i].end());
    }
    return bytes;
}

inline const void* ReplaceResource(void* runner, const void* stock) {
    const auto* inherited = previous_resource ? previous_resource(runner, stock) : stock;
    if (inherited != stock || !stock || !runner ||
        Field<uintptr_t>(runner, 0) != base + ModelRunner ||
        Field<uint32_t>(stock, 0) != JStarsEffortAction::Signature) return inherited;
    const unsigned groups = Field<unsigned>(stock, 4);
    // The parser also loads command and event resources. This callback sees
    // only the model runner selected by the verified load site.
    const auto* model = static_cast<const unsigned char*>(runner) - 0x7c0;
    if (Field<uintptr_t>(model, 0) != base + 0x7b1340) return stock;
    const int action = Field<int>(model, 0x594);
    const auto asset = std::find_if(Assets.begin(), Assets.end(), [=](const Asset& entry) {
        return entry.action == action && entry.groups == groups;
    });
    const int id = Field<int>(Field<const void*>(model, 0x10), 8);
    if (asset == Assets.end() || !Awakened(id)) return stock;
    const void* owned_runner{};
    const auto native = JStarsEffortAction::StockAsset(id, action, &owned_runner);
    if (owned_runner != runner || native.data() != stock || native.size() < asset->size) return stock;
    const auto index = static_cast<size_t>(asset - Assets.begin());
    if (const auto* cached = graphs[index].load(std::memory_order_acquire)) return cached;
    std::scoped_lock lock(graph_mutex);
    auto* cached = graphs[index].load(std::memory_order_relaxed);
    if (!cached) {
        auto data = action == Combo
            ? BuildGraph(*asset, native.first(asset->size), JStarsEffortAction::StockAsset(id, FirstSquare),
                         JStarsEffortAction::StockAsset(id, SecondSquare), JStarsEffortAction::StockAsset(id, DashSquare.action))
            : BuildGraph(*asset, native.first(asset->size));
        if (data.empty()) return stock;
        // The native runner retains pointers into the rebuilt resource.
        static std::array<std::vector<unsigned char>, Assets.size()> storage;
        storage[index] = std::move(data);
        cached = storage[index].data();
        graphs[index].store(cached, std::memory_order_release);
    }
    return cached;
}

inline int GroupIndex(const void* context) {
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* start = Field<const unsigned char*>(resource, 0x10);
    const auto* group = Field<const unsigned char*>(context, 0x38);
    const auto* graph = graphs[2].load(std::memory_order_acquire);
    if (!start || !group || !graph || start != graph + 8) return -1;
    const auto offset = reinterpret_cast<uintptr_t>(group) - reinterpret_cast<uintptr_t>(start);
    return offset % sizeof(Group) == 0 && offset < (CloakOpenerRecovery + 1) * sizeof(Group)
        ? int(offset / sizeof(Group)) : -1;
}

struct ComboState {
    const void* model{};
    int group{-1};
    int frame{-1};
    uint32_t held{};
    int recovery_offset{};
    int spin_offset{};
    bool fifth_pressed{};
    const Edge* finisher{};
    int seek_group{-1};
    const void* outgoing_clip{};
};
inline std::array<ComboState, JStarsMotionProbe::battle_entity_slots> states{};
struct ReboundState {
    std::atomic<int> pending_source{-1};
    std::atomic<const void*> active_context{};
};
inline std::array<ReboundState, JStarsMotionProbe::battle_entity_slots> rebounds{};
inline std::atomic<const void*> rebound_record{};
struct BackSquareState {
    const void* context{};
    const void* group{};
    const void* square_edge{};
    int last_frame{-1};
    int hold_start{-1};
};
inline std::array<BackSquareState, JStarsMotionProbe::battle_entity_slots> back_square{};
inline std::array<const void*, JStarsMotionProbe::battle_entity_slots> cloaked_helpers{};
inline std::mutex state_mutex;

inline void Reset() {
    JStarsNarutoCloakModel::Reset();
    std::scoped_lock lock(state_mutex);
    states.fill({});
    for (auto& rebound : rebounds) {
        rebound.pending_source.store(-1, std::memory_order_relaxed);
        rebound.active_context.store(nullptr, std::memory_order_relaxed);
    }
    back_square.fill({});
    cloaked_helpers.fill(nullptr);
}

inline constexpr int TriangleOpenerClone = 106, TriangleFollowupClone = 105;

inline int TriangleCloneMove(int action, int variant) {
    // The owner's normal Triangle poses use actions 35/36. Their old
    // companion animation banks were keyed to Sage actions 106/105.
    if (action == TriangleFirst && (variant == 0 || variant == 1)) return TriangleOpenerClone;
    if (action == TriangleSecond && variant == 0) return TriangleFollowupClone;
    return -1;
}

inline bool SharedCloneMove(int action) {
    // The native first helper has its own clip graphs for Sage's follow-ups.
    // Pass those commands through without creating a second action for it.
    return (action >= 37 && action <= 40) || action == 45 || action == 88 ||
        action == SageFlip || action == TriangleOpenerClone || action == TriangleFollowupClone;
}

inline int CloneOwner(const void* control) {
    const auto type = Field<uintptr_t>(control, 0);
    if (type != base + MoveCloneControl && type != base + SecondCloneControl &&
        type != base + RasenganCloneControl) return -1;
    using Owner = int (__attribute__((sysv_abi)) *)(const void*);
    return Field<Owner>(reinterpret_cast<const void*>(type), 0x28)(control);
}

inline void __attribute__((sysv_abi)) CloneCommand(void* control, int action, int variant, float time) {
    using Command = void (__attribute__((sysv_abi)) *)(void*, int, int, float);
    const int triangle_clone = TriangleCloneMove(action, variant);
    const int owner = (triangle_clone >= 0 || SharedCloneMove(action)) &&
        Field<uintptr_t>(control, 0) != base + SecondCloneControl ? CloneOwner(control) : -1;
    // This is the native helper command rejected by the Cloak-only early return.
    // Route the restored moves through the same spawn, hit and retirement events.
    if (Awakened(owner)) {
        const auto command = Native<Command>(0x76b20);
        if (triangle_clone >= 0) command(control, triangle_clone, 0, time);
        else command(control, action, variant, time);
        return;
    }
    JStarsGuest::Cast<Command>(clone_command_hook.Original())(control, action, variant, time);
}

inline void* CharacterAppearance(int id) {
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    if (!fighter) return nullptr;
    using Resource = const void* (__attribute__((sysv_abi)) *)(const void*);
    const auto getter = Field<Resource>(reinterpret_cast<const void*>(Field<uintptr_t>(fighter, 0)), 0x28);
    const auto* resource = getter ? getter(fighter) : nullptr;
    return resource ? Field<void*>(resource, 0x28) : nullptr;
}

inline const void* CloakDonor(int owner) {
    const auto* appearance = Awakened(owner) ? CharacterAppearance(owner) : nullptr;
    return JStarsNarutoCloakModel::CloakFighter(appearance) ? appearance : nullptr;
}

inline void RestoreCloneAppearance(int helper, void* appearance) {
    const void* applied{};
    {
        std::scoped_lock lock(state_mutex);
        applied = std::exchange(cloaked_helpers[helper], nullptr);
    }
    JStarsNarutoCloakModel::Detach(appearance);
    // The native helper may have been replaced since the Cloak effect was applied.
    if (appearance && appearance == applied && Field<uintptr_t>(appearance, 0) == base + CloneAppearance &&
        Field<void*>(appearance, 0x70)) {
        using Palette = void (__attribute__((sysv_abi)) *)(void*, int);
        Native<Palette>(0x11520)(appearance, Field<int>(appearance, 0x2d8));
    }
}

inline void __attribute__((sysv_abi)) CloneDispatch(void* control, int action, int variant, float time) {
    const int owner = CloneOwner(control);
    const auto* node = Field<const void*>(control, 0x10);
    const int helper = node ? Field<int>(node, 8) : -1;
    if (owner >= 0 && static_cast<unsigned>(helper) < cloaked_helpers.size() && helper != owner) {
        using Action = const void* (__attribute__((sysv_abi)) *)(int, int);
        // Both native helper controls dispatch here before the first animation.
        if (Native<Action>(0x3e780)(helper, action)) {
            auto* appearance = CharacterAppearance(helper);
            if (const auto* donor = CloakDonor(owner)) {
                const bool applied = JStarsNarutoCloakModel::Attach(appearance, donor);
                if (JStarsMotionProbe::enabled)
                    JStarsLatency::Record("naruto_cloak_clone_model", helper, action, applied);
            } else {
                // Dispatch may reuse a helper without going through active retirement.
                RestoreCloneAppearance(helper, appearance);
            }
        }
    }
    using Dispatch = void (__attribute__((sysv_abi)) *)(void*, int, int, float);
    JStarsGuest::Cast<Dispatch>(clone_dispatch_hook.Original())(control, action, variant, time);
}

inline void __attribute__((sysv_abi)) CloneStart(void* control) {
    const auto start = reinterpret_cast<JStarsMotionProbe::Update>(clone_start_hook.Original());
    const int owner = CloneOwner(control);
    const auto* node = Field<const void*>(control, 0x10);
    const int helper = node ? Field<int>(node, 8) : -1;
    if (owner < 0 || static_cast<unsigned>(helper) >= cloaked_helpers.size() || helper == owner) {
        start(control);
        return;
    }
    auto* appearance = CharacterAppearance(helper);
    const auto* donor = CloakDonor(owner);
    if (!donor) {
        // Also reconcile direct starts and a form exit between dispatch and visibility.
        RestoreCloneAppearance(helper, appearance);
        start(control);
        return;
    }
    // Bind before the native visibility event, including helpers that start directly.
    JStarsNarutoCloakModel::Attach(appearance, donor);
    start(control);
    if (!appearance || Field<uintptr_t>(appearance, 0) != base + CloneAppearance) return;
    const int palette = Field<int>(donor, 0x304);
    // The helper has its own mesh and action bank. Use the owner's authored
    // Cloak material effect through the renderer's normal palette selector.
    if (!Field<void*>(appearance, 0x70) || !JStarsNarutoCloakModel::CloakFighter(donor) || palette != 20)
        return;
    using Palette = void (__attribute__((sysv_abi)) *)(void*, int);
    Native<Palette>(0x11520)(appearance, palette);
    std::scoped_lock lock(state_mutex);
    cloaked_helpers[helper] = appearance;
}

inline void __attribute__((sysv_abi)) CloneRetire(void* control) {
    const int owner = CloneOwner(control);
    if (owner >= 0 && Field<int>(control, 0x34) != 0) {
        const auto* node = Field<const void*>(control, 0x10);
        const int helper = node ? Field<int>(node, 8) : -1;
        if (static_cast<unsigned>(helper) < cloaked_helpers.size() && helper != owner)
            RestoreCloneAppearance(helper, CharacterAppearance(helper));
    }
    reinterpret_cast<JStarsMotionProbe::Update>(clone_retire_hook.Original())(control);
}

inline int AuthoredFrame(const void* context) {
    using Elapsed = float (__attribute__((sysv_abi)) *)(const void*);
    const float elapsed = Native<Elapsed>(0x2f2c50)(static_cast<const unsigned char*>(context) + 0x10);
    return std::isfinite(elapsed) && elapsed >= 0.f && elapsed < 5.f
        ? static_cast<int>(elapsed * 60.f + 0.001f) : 0;
}
inline bool FourthWindow(int frame) { return frame >= WindowFirst && frame < WindowEnd; }

inline int SpinCutoff(int rate) {
    // At 30 FPS use the last model update before the 60 Hz frame 33.
    return SpinEnd - (rate == 30 ? 1 : 0);
}

inline constexpr Edge CloakOpenerEntry{CloakOpenerHit, 0, LocalEdge, 0, 0};
inline constexpr Edge FirstRecoveryEntry{FirstRecovery, 0, LocalEdge, 0, 0};
inline constexpr Edge KickEntry{SecondKick, 0, LocalEdge, 0, 0};
inline constexpr Edge RasenganRequest{0, 0, LocalEdge, 0, 0};
inline constexpr Edge SquareTriangleRequest{0, 0, LocalEdge, 0, 0};
inline constexpr Edge ThirdTriangleRequest{0, 0, LocalEdge, 0, 0};
inline constexpr Edge SageFlipRequest{0, 0, LocalEdge, 0, 0};

inline bool SameCommand(const Edge& edge, uint8_t route) {
    return edge.group == 0 && edge.selector == route && edge.link == route && edge.condition_count > 0;
}

inline bool BackStick(float x, float y) {
    return std::isfinite(x) && std::isfinite(y) && y < -.2f && -y >= std::abs(x);
}

inline const void* SelectTriangleLink(BackSquareState& state, const void* context, const void* group,
                                     int frame, const void* selected, bool back_and_square) {
    if (state.context != context || state.group != group || frame < state.last_frame)
        state = {context, group};
    state.last_frame = frame;
    if (!state.square_edge) {
        const auto edge = Field<Edge>(selected, 0);
        if (SameCommand(edge, 2)) return &ThirdTriangleRequest;
        if (!back_and_square || !SameCommand(edge, 0)) return selected;
        state.square_edge = selected;
        state.hold_start = frame;
    }
    // Native conditions already approved the Square cancel. Delay just that
    // edge to distinguish a tap from holding back and Square for 100 ms.
    if (!back_and_square) return std::exchange(state.square_edge, nullptr);
    if (frame - state.hold_start < BackSquareHoldFrames) return nullptr;
    state.square_edge = nullptr;
    return &SageFlipRequest;
}

inline const void* SelectTriangleBranch(const void* context, const void* selected, int id) {
    const auto* group = Field<const void*>(context, 0x38);
    if (!group) return selected;
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    using MoveStick = const float* (__attribute__((sysv_abi)) *)(const void*);
    const auto* stick = Field<uint32_t>(input, 0x21c) & Square
        ? Native<MoveStick>(0x6c4f0)(input) : nullptr;
    const int frame = AuthoredFrame(context);
    std::scoped_lock lock(state_mutex);
    return SelectTriangleLink(back_square[id], context, group, frame, selected,
                              stick && BackStick(stick[0], stick[1]));
}

inline const void* SelectBranch(const void* context, const void* selected) {
    if (Field<uintptr_t>(context, 0) != base + 0x7aef10) return selected;
    const auto* resource = Field<const void*>(context, 0x30);
    const int action = Field<int>(Field<const void*>(resource, 0x50), 0);
    if (action != Combo && action != TriangleSecond) return selected;
    const int id = Field<int>(context, 8);
    if (!Awakened(id)) return selected;
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    if (!model || Field<const void*>(model, 0x890) != context || Field<int>(model, 0x594) != action)
        return selected;
    if (action == TriangleSecond) return SelectTriangleBranch(context, selected, id);

    const int group = GroupIndex(context);
    if (group < 0) return selected;
    const int frame = AuthoredFrame(context);
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    const uint32_t held = Field<uint32_t>(input, 0x21c);
    std::scoped_lock lock(state_mutex);
    auto& state = states[id];
    if (state.model != model || (group == 1 && (state.group != 1 || frame < state.frame)))
        state = {model, group, frame, held};
    const auto pressed = held & ~state.held;
    // Count across the native poses even when they advance early without
    // the stock slam's hitstop.
    if ((state.group == CloakStartup || state.group == CloakSpin) && group == state.group + 1)
        state.spin_offset += state.frame;
    state.group = group;
    state.frame = frame;
    state.held = held;

    if (group == FirstKick || group == FirstRecovery) {
        const int combo_frame = group == FirstKick ? frame : state.recovery_offset + frame;
        if (FourthWindow(combo_frame) && (pressed & Square))
            return &CloakOpenerEntry;
        // Leave clip 89 at the upward kick's cutoff. Keeping the native
        // clip alive for the whole input window let its remaining flips play.
        if (group == FirstKick && frame >= WindowFirst) {
            state.recovery_offset = frame;
            return &FirstRecoveryEntry;
        }
        if (combo_frame < WindowEnd) return nullptr;
    }
    if (group == CloakOpenerHit || group == CloakOpenerRecovery) {
        state.fifth_pressed |= (pressed & Square) != 0;
        // The fourth Square entered through a local branch. Its input can
        // still be in the native buffer when the opener checks for Square.
        if (!state.fifth_pressed && Field<Edge>(selected, 0).group == CloakStartup) {
            // The hit and its fallback both require the same completed pose.
            // A recovery cancel can be selected before the neutral exit is ready.
            return group == CloakOpenerHit ? static_cast<const Edge*>(selected) + 1 : nullptr;
        }
    }
    if (group >= CloakStartup && group <= CloakRecovery) {
        const int spin_frame = state.spin_offset + frame;
        const int cutoff = SpinCutoff(JStarsRate::mode);
        if (spin_frame >= cutoff) return &KickEntry;
        if (group == CloakRecovery) return nullptr;
    }
    if (group == SecondKick) {
        // The clip starts at 26, but the native phase clock starts at zero.
        // At 30 FPS the first legal sample of reference frame 57 is 58.
        const int release = RasenganFrame - KickReentry + (JStarsRate::mode == 30 ? 1 : 0);
        if (!state.finisher && frame <= release && (pressed & (Square | Circle | Triangle)))
            state.finisher = pressed & Triangle ? &SquareTriangleRequest : &RasenganRequest;
        if (frame < release) return nullptr;
        if (const auto* finisher = std::exchange(state.finisher, nullptr)) return finisher;
    }
    return selected;
}

inline void SeekComboPose(const void* runner, const void* context) {
    const int group = GroupIndex(context);
    if (group != FirstRecovery && group != SecondKick && group != CloakOpenerHit) return;
    const int id = Field<int>(context, 8);
    if (!Awakened(id)) return;
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    if (!model || runner != static_cast<const unsigned char*>(model) + 0x7c0) return;
    const float start = group == SecondKick ? KickReentry :
        (group == FirstRecovery ? DashLandingStart : CloakOpenerSeek);
    // Only touch the expected incoming clip. The previous sample moves too,
    // so the skipped segment cannot play queued animation events.
    auto* slot = JStarsTsunaAir::ActivePlaybackSlot(id);
    const auto* clip = Field<const void*>(slot, 0);
    if (Field<float>(clip, 0x38) != (group == SecondKick ? 62.f : 30.f)) return;
    std::scoped_lock lock(state_mutex);
    auto& state = states[id];
    if (state.model != model || state.seek_group != group || clip == state.outgoing_clip) return;
    if (Field<float>(slot, 8) < start) {
        Write(slot, 8, start);
        Write(slot, 0xc, start);
    }
    state.seek_group = -1;
    state.outgoing_clip = nullptr;
}

inline void Track(const void* runner, const void* context) {
    if (previous_track) previous_track(runner, context);
    SeekComboPose(runner, context);
}

inline void AfterPhase(void* runner, const void* context) {
    if (previous_after_phase) previous_after_phase(runner, context);
    // The runner can enter and publish the new playback slot in this update.
    // Seek before the renderer observes its first untrimmed sample.
    SeekComboPose(runner, context);
}

inline constexpr Edge CloakTriangle{13, CloakTriangleVariant, LocalEdge, 0, 0};
inline constexpr Edge BackwardSageFlip{24, 0, LocalEdge, 0, 0};
inline constexpr Edge ComboRasengan{32, 1, LocalEdge, 0, 0};
inline constexpr Edge ComboSquareTriangle{27, 0, LocalEdge, 0, 0};
using Apply = void (__attribute__((sysv_abi)) *)(void*, const void*);

inline bool CommandEdge(void* runner, const Edge& edge, int action) {
    using Row = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    if (Field<uintptr_t>(runner, 0) != base + 0x7aedd0) return false;
    const auto* resource = static_cast<const unsigned char*>(runner) + 0x10;
    if (Field<int>(Native<Row>(0x89340)(resource, edge.group), 0) != action) return false;
    JStarsGuest::Cast<Apply>(JStarsEffortAction::branch_hook.Original())(runner, &edge);
    return true;
}
inline bool OnBranch(void* runner, const void* edge) {
    if (previous_branch && previous_branch(runner, edge)) return true;
    if (!edge || !runner) return false;
    const auto* context = Field<const void*>(runner, 0xd0);
    if (Field<uintptr_t>(context, 0) != base + 0x7aef10 ||
        (edge != &RasenganRequest && edge != &SquareTriangleRequest && edge != &ThirdTriangleRequest &&
         edge != &SageFlipRequest && edge != &KickEntry && edge != &FirstRecoveryEntry &&
         edge != &CloakOpenerEntry)) return false;
    const int id = Field<int>(context, 8);
    if (!Awakened(id)) return false;
    auto* model = const_cast<unsigned char*>(static_cast<const unsigned char*>(
        JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340)));
    if (!model || runner != model + 0x7c0) return false;
    auto* command = model + 0x6d0;
    if (edge == &RasenganRequest) return CommandEdge(command, ComboRasengan, CloakRasengan);
    if (edge == &SquareTriangleRequest) return CommandEdge(command, ComboSquareTriangle, SquareTriangle);
    if (edge == &ThirdTriangleRequest) return CommandEdge(command, CloakTriangle, TriangleFirst);
    if (edge == &SageFlipRequest) return CommandEdge(command, BackwardSageFlip, SageFlip);
    const auto* clip = Field<const void*>(JStarsTsunaAir::ActivePlaybackSlot(id), 0);
    std::scoped_lock lock(state_mutex);
    states[id].seek_group = Field<Edge>(edge, 0).group;
    states[id].outgoing_clip = clip;
    return false;
}

inline uint64_t RecordHash(const void* record) {
    return JStarsMotionProbe::SaikiAssetFingerprint(static_cast<const unsigned char*>(record),
                                                   JStarsEffortStrike::RecordSize);
}
inline constexpr uint64_t OpeningKick = 0xf7b0445efc39a521, ClosingKick = 0xa65af6569d16071a;
inline constexpr uint64_t CloakOpenerImpact = 0x51850ca5abf6e807, CloakOpenerFollowup = 0xf880352a6e295f73;
inline constexpr uint64_t LateSpinHit = 0xe0f94bd650926541;
inline constexpr uint64_t GuardSquareImpact = 0x49a4218c2d2c0d71, KnockbackDonor = 0xc6c92c0a43f98e49;
inline constexpr uint64_t PullImpact = 0xb058c93356c0b05f;

using HitRecord = std::array<unsigned char, JStarsEffortStrike::RecordSize>;
inline HitRecord CopyRecord(const void* source) {
    HitRecord bytes;
    std::memcpy(bytes.data(), source, bytes.size());
    return bytes;
}

inline HitRecord InactiveRecord(const void* native) {
    auto bytes = CopyRecord(native);
    // Delay omitted hits past the native action's lifetime. A pose transition
    // within the same action can leave its predecessor's timers alive.
    Write(bytes.data(), 2, int16_t{900});
    return bytes;
}

inline HitRecord ResumedKickRecord(const void* native) {
    auto bytes = CopyRecord(native);
    Write(bytes.data(), 2, int16_t{ClosingHitDelay - KickReentry / 2});
    // Tsuna's action 46, bundle 23, first hit. Use its rebound and
    // knockback fields while keeping Naruto's damage and hitbox.
    Write(bytes.data(), 0x39, uint8_t{9});
    Write(bytes.data(), 0x44, 15.f);
    Write(bytes.data(), 0x48, 0.f);
    Write(bytes.data(), 0x4c, int32_t{0});
    Write(bytes.data(), 0x50, -60.f);
    Write(bytes.data(), 0x54, 10.f);
    Write(bytes.data(), 0x58, uint16_t{0});
    return bytes;
}

inline HitRecord TrimOpenerImpact(const void* native) {
    auto bytes = CopyRecord(native);
    Write(bytes.data(), 2, static_cast<int16_t>(Field<int16_t>(native, 2) - CloakOpenerSeek / 2));
    return bytes;
}

inline const void* ReplaceRecord(void* component, const void* record) {
    const auto* inherited = previous_record ? previous_record(component, record) : record;
    if (inherited != record || !record) return inherited;
    const int delay = Field<int16_t>(record, 2);
    if (delay != 2 && delay != 4 && delay != 6 && delay != 12 &&
        delay != LateSpinHitDelay && delay != ClosingHitDelay) return record;
    using Query = int (__attribute__((sysv_abi)) *)(const void*);
    const int id = Native<Query>(0x8a3a0)(component);
    if (!Awakened(id)) return record;
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    switch (Field<int>(model, 0x594)) {
    case Combo: {
        const int group = GroupIndex(Field<const void*>(model, 0x890));
        if (group == CloakOpenerHit) {
            if (delay == 6 && RecordHash(record) == CloakOpenerImpact) {
                static const auto hit = TrimOpenerImpact(record);
                return hit.data();
            }
            if (delay == 12 && RecordHash(record) == CloakOpenerFollowup) {
                static const auto hit = TrimOpenerImpact(record);
                return hit.data();
            }
        }
        if (group == FirstKick && delay == ClosingHitDelay && RecordHash(record) == ClosingKick) {
            static const auto inactive = InactiveRecord(record);
            return inactive.data();
        }
        if (group == CloakSpin && delay == LateSpinHitDelay && RecordHash(record) == LateSpinHit) {
            // Bundle 63's third hit belongs to the part of clip 377 cut from
            // this combo. Its delayed contact would replace the kick's bounce.
            static const auto inactive = InactiveRecord(record);
            return inactive.data();
        }
        if (group == SecondKick) {
            if (delay == 4 && RecordHash(record) == OpeningKick) {
                static const auto inactive = InactiveRecord(record);
                return inactive.data();
            }
            if (delay == ClosingHitDelay && RecordHash(record) == ClosingKick) {
                static const auto resumed = ResumedKickRecord(record);
                rebound_record.store(resumed.data(), std::memory_order_release);
                return resumed.data();
            }
        }
        break;
    }
    case GuardSquare: {
        if (delay != 2 || RecordHash(record) != GuardSquareImpact) break;
        using Bank = const void* (__attribute__((sysv_abi)) *)(int);
        const auto* donor = JStarsEffortStrike::Bundle(Native<Bank>(0x3f0e0)(id), 66);
        if (!donor || RecordHash(donor) != KnockbackDonor) break;
        static const auto knockback = [](const void* native, const void* original) {
            auto bytes = CopyRecord(native);
            const auto* source = static_cast<const unsigned char*>(original);
            bytes[0x39] = source[0x39];
            std::memcpy(bytes.data() + 0x40, source + 0x40, 0x1a);
            return bytes;
        }(record, donor);
        return knockback.data();
    }
    }
    return record;
}

inline void ArmRebound(int victim, const void* descriptor, const void* hit) {
    if (static_cast<unsigned>(victim) >= rebounds.size() || !hit ||
        Field<int>(descriptor, 4) != GroundBounce || Field<int>(descriptor, 0x10) != 1) return;
    const auto* record = Field<const void*>(hit, 0xa0);
    const bool closing_kick = record && record == rebound_record.load(std::memory_order_acquire) &&
        Field<int>(hit, 0x14) == 1 && Field<int>(descriptor, 0x6c) == Combo;
    rebounds[victim].pending_source.store(closing_kick ? Field<int>(descriptor, 0x20) : -1,
                                          std::memory_order_release);
}

inline void AfterStart(void* model, const void* descriptor, int started, int token) {
    if (previous_after_start) previous_after_start(model, descriptor, started, token);
    const int action = Field<int>(descriptor, 4);
    if (!descriptor || Field<uintptr_t>(model, 0) != base + 0x7b1340 ||
        Field<int>(model, 0x594) != action) return;
    const auto* owner = Field<const void*>(model, 0x10);
    const int id = owner ? Field<int>(owner, 8) : -1;
    if (static_cast<unsigned>(id) >= rebounds.size()) return;
    auto& rebound = rebounds[id];
    const int source = rebound.pending_source.exchange(-1, std::memory_order_acquire);
    const auto* context = Field<const void*>(model, 0x890);
    const bool started_rebound = action == GroundBounce && source >= 0 &&
        Field<int>(descriptor, 0x10) == 1 && Field<int>(descriptor, 0x20) == source &&
        Field<int>(descriptor, 0x6c) == Combo && Field<uintptr_t>(context, 0) == base + 0x7aef10 &&
        Field<int>(context, 8) == id;
    rebound.active_context.store(started_rebound ? context : nullptr, std::memory_order_release);
}

inline float ReboundClock(const void* context) {
    const float inherited = previous_clock ? previous_clock(context) : 1.f;
    if (Field<uintptr_t>(context, 0) != base + 0x7aef10) return inherited;
    const auto* action = Field<const void*>(Field<const void*>(context, 0x30), 0x50);
    const int id = Field<int>(context, 8);
    if (Field<int>(action, 0) != GroundBounce || static_cast<unsigned>(id) >= rebounds.size()) return inherited;
    // Both native rebound phases exit on elapsed-time gates. Slow just these
    // clocks so the confirmed hit's control lockout lasts twice as long.
    return rebounds[id].active_context.load(std::memory_order_acquire) == context ? inherited * .5f : inherited;
}

inline float PullSpeed(float distance) {
    // Use the jab's native 0.75-unit radius as a conservative target.
    // Two 30 Hz hold ticks followed by damping 15 give about 0.133 s of travel per unit of speed.
    return std::clamp((distance - JabReach) * 7.5f, 0.f, 50.f);
}

inline void __attribute__((sysv_abi)) DescribeHit(void* descriptor, int victim, int entry, const void* row,
                                                   const void* hit, float scale, float blend) {
    using Describe = void (__attribute__((sysv_abi)) *)(void*, int, int, const void*, const void*, float, float);
    JStarsGuest::Cast<Describe>(describe_hit_hook.Original())(descriptor, victim, entry, row, hit, scale, blend);
    if (hit && JStarsMotionProbe::adjust_hit_motion) JStarsMotionProbe::adjust_hit_motion(descriptor,hit);
    ArmRebound(victim, descriptor, hit);
    if (!hit || Field<int>(hit, 0x84) != GuardTriangle || Field<int>(hit, 0x14) != 1) return;
    const int source = Field<int>(hit, 4);
    const auto* record = Field<const void*>(hit, 0xa0);
    if (!record || Field<int16_t>(record, 2) != 10 || !Awakened(source) || RecordHash(record) != PullImpact)
        return;
    const auto* physics = JStarsMotionProbe::LandingComponent(victim, 9, 0x7b1780);
    using Grounded = int (__attribute__((sysv_abi)) *)(const void*, int);
    if (!physics || Native<Grounded>(0x608d0)(physics, 2) != 1) return;
    using Position = int (__attribute__((sysv_abi)) *)(float*, int);
    alignas(16) std::array<float, 4> origin{}, target{};
    if (!Native<Position>(0x3d1d0)(origin.data(), source) ||
        !Native<Position>(0x3d1d0)(target.data(), victim)) return;
    const float distance = std::hypot(target[0] - origin[0], target[2] - origin[2]);
    if (!std::isfinite(distance)) return;
    Write(descriptor, 0x24, PullSpeed(distance));
    Write(descriptor, 0x28, 15.f);
    Write(descriptor, 0x2c, 2);
    Write(descriptor, 0x30, 180.f);
    Write(descriptor, 0x34, 0.f);
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    base = address;
    JStarsNarutoCloakModel::Prepare(address, size);
    JStarsEffortAction::Prepare(address, size);
    previous_resource = JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource = &ReplaceResource;
    previous_record = JStarsMotionProbe::replace_attack_record;
    JStarsMotionProbe::replace_attack_record = &ReplaceRecord;
    previous_branch = JStarsEffortAction::additional_branch;
    JStarsEffortAction::additional_branch = &OnBranch;
    previous_track = JStarsMotionProbe::track_extra_animation;
    JStarsMotionProbe::track_extra_animation = &Track;
    previous_after_phase = JStarsMotionProbe::after_action_phase;
    JStarsMotionProbe::after_action_phase = &AfterPhase;
    previous_after_start = JStarsMotionProbe::after_model_start;
    JStarsMotionProbe::after_model_start = &AfterStart;
    previous_clock = JStarsMotionProbe::action_clock_scale;
    JStarsMotionProbe::action_clock_scale = &ReboundClock;
    JStarsMotionProbe::select_character_branch = &SelectBranch;
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&Reset), "Naruto combo battle reset");
    auto patch = describe_hit_hook.Prepare(address, size, 0x34be0,
        JStarsMods::Hex("554889e54157415653504d89c64989cf"), JStarsGuest::Address(&DescribeHit));
    patch.owner = "replus:naruto-awakened-pull";
    JStarsMods::plan.patches.push_back(std::move(patch));
    const auto add = [=](JStarsTraining::EntryHook& hook, size_t rva, const char* prefix, uintptr_t callback) {
        auto clone = hook.Prepare(address, size, rva, JStarsMods::Hex(prefix), callback);
        clone.owner = "replus:naruto-awakened-move-helper";
        JStarsMods::plan.patches.push_back(std::move(clone));
    };
    add(clone_command_hook, 0x77590, "554889e5415741565350c5fa1145e4", uintptr_t(&CloneCommand));
    add(clone_dispatch_hook, 0x76b20, "554889e54157415641554154534881ecb8000000", uintptr_t(&CloneDispatch));
    add(clone_start_hook, 0x76a60, "554889e541574156534883ec584889fb", uintptr_t(&CloneStart));
    add(clone_retire_hook, 0x769f0, "554889e54156534889fb837b3400", uintptr_t(&CloneRetire));
    // At the secondary Rasengan helper, the stock position solver is already
    // correct. Admit form 2 alongside Base, leaving Sage's route separate.
    JStarsMods::plan.patches.push_back({"replus:naruto-awakened-rasengan-helper", 0x7878e,
        JStarsMods::Hex("85c00f855a010000"), JStarsMods::Hex("ffc80f845a010000")});
}
}
