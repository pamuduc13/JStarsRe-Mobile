// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_action_state.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace JStarsRollback {

// Linked native runners under a pinned allocation and authored resource lifetime.
// Restoring a selected group rebuilds its local resource links without sending
// native activation notifications or invoking a condition callback.
class ActionTransitionDomain final : public StateDomain {
public:
    struct Resource {
        std::span<const uint8_t> authored;
        uint32_t entry{};
    };
    struct Binding {
        std::span<uint8_t> runner, context, engine;
        std::span<const uint8_t> authored;
        uint32_t group{};
        std::span<const Resource> other_banks;
    };

private:
    static constexpr uint32_t NoEdge = UINT32_MAX;
    static constexpr uint32_t NoGroup = 255;
    static constexpr size_t ClockOffset = 0x18;
    static constexpr size_t ClockSize = 16;
    static constexpr size_t LinksSize = 40;
    static constexpr size_t RunnerSize = LinksSize + 2 * ClockSize + 40;
    struct Bank {
        std::span<const uint8_t> authored;
        ActionAsset asset;
        std::vector<std::span<const uint8_t>> selected;
        std::vector<std::array<const uint8_t*, 6>> resources;
        uint64_t asset_identity{};
        uint32_t initial{};
    };
    struct Runner {
        Binding binding;
        std::vector<Bank> banks;
        size_t max_edges{};
        ActionConditionCache conditions;
    };

    uint32_t id_, actor_, canonical_actor_;
    uintptr_t base_;
    std::function<bool()> live_;
    Runner animation_, command_;

    template<class T> static T Read(std::span<const uint8_t> bytes, size_t at) noexcept {
        T value;
        std::memcpy(&value, bytes.data() + at, sizeof(value));
        return value;
    }
    template<class T> static void Write(std::span<uint8_t> bytes, size_t at, T value) noexcept {
        std::memcpy(bytes.data() + at, &value, sizeof(value));
    }
    static const uint8_t* Subtable(const ActionAsset& asset, std::span<const uint8_t> animation,
                                  ActionAsset::Table table, size_t offset) {
        const auto first = Read<uint16_t>(animation, offset);
        const auto length = Read<uint16_t>(animation, offset + 2);
        if (!length) return nullptr;
        const auto total = asset.Count(table);
        if (first > total || length > total - first)
            throw std::invalid_argument("native transition resource extent");
        return asset.Record(table, first).data();
    }
    static Bank BindBank(std::span<const uint8_t> asset, uint32_t initial, bool animation, size_t& max_edges) {
        if (asset.size() > 65536) throw std::invalid_argument("native transition bank extent");
        Bank bank{asset, ActionAsset(asset), {}, {}, Checksum(asset), initial};
        const auto count = bank.asset.Count(ActionAsset::Groups);
        if (initial >= count || count > NoGroup)
            throw std::invalid_argument("native transition group extent");
        bank.selected.resize(count);
        bank.resources.resize(count);
        const auto edges = bank.asset.Data(ActionAsset::Edges);
        for (size_t group = 0; group < count; ++group) {
            const auto record = bank.asset.Record(ActionAsset::Groups, group);
            if (Read<uint16_t>(record, 0) != (animation ? 2 : 1)) continue;
            const size_t first = Read<uint16_t>(record, 4), length = Read<uint16_t>(record, 6);
            if (first > edges.size() / 8 || length > edges.size() / 8 - first)
                throw std::invalid_argument("native transition edge extent");
            bank.selected[group] = edges.subspan(first * 8, length * 8);
            max_edges = std::max(max_edges, length);
            auto& links = bank.resources[group];
            const auto ordinal = Read<uint16_t>(record, 2);
            if (!animation) {
                links[0] = bank.asset.Record(ActionAsset::Commands, ordinal).data();
                continue;
            }
            const auto header = bank.asset.Record(ActionAsset::Animations, ordinal);
            if (header.empty()) continue;
            links = {header.data(), Subtable(bank.asset, header, ActionAsset::Events, 0x28),
                Subtable(bank.asset, header, ActionAsset::EventKeys, 0x2c),
                Subtable(bank.asset, header, ActionAsset::Parameters, 0x30),
                Subtable(bank.asset, header, ActionAsset::Conditions, 0x34),
                Subtable(bank.asset, header, ActionAsset::ConditionKeys, 0x38)};
        }
        if (!ValidGroup(bank, initial, animation))
            throw std::invalid_argument("native transition initial group type");
        return bank;
    }
    static Runner Bind(Binding binding, bool animation, uintptr_t base) {
        if (binding.runner.size() != 0xf0 || binding.context.size() != (animation ? 0x80 : 0x58) ||
            binding.other_banks.size() > 255)
            throw std::invalid_argument("native transition binding layout");
        Runner bound{binding, {}, 0, ActionConditionCache(binding.engine, base)};
        bound.binding.other_banks = {};
        bound.banks.reserve(1 + binding.other_banks.size());
        bound.banks.push_back(BindBank(binding.authored, binding.group, animation, bound.max_edges));
        for (const auto& resource : binding.other_banks) {
            auto bank = BindBank(resource.authored, resource.entry, animation, bound.max_edges);
            if (std::any_of(bound.banks.begin(), bound.banks.end(), [&](const auto& prior) {
                    const bool same_identity=prior.asset_identity==bank.asset_identity;
                    const bool same_address=prior.authored.data()==bank.authored.data();
                    return same_identity!=same_address||(same_identity&&prior.initial==bank.initial);
                })) throw std::invalid_argument("duplicate native action bank");
            bound.banks.push_back(std::move(bank));
        }
        return bound;
    }
    static const Bank* BankAtAddress(const Runner& runner) noexcept {
        const auto source = Read<const void*>(runner.binding.runner, 0x18);
        const auto entry = Read<uint32_t>(runner.binding.runner,0xd8);
        for (const auto& bank : runner.banks)
            if (bank.authored.data()==source&&bank.initial==entry) return &bank;
        return nullptr;
    }
    static const Bank* BankWithIdentity(const Runner& runner,uint64_t identity,uint32_t entry) noexcept {
        for (const auto& bank : runner.banks)
            if(bank.asset_identity==identity&&bank.initial==entry)return &bank;
        return nullptr;
    }
    static bool ValidGroup(const Bank& bank, uint32_t group, bool animation) noexcept {
        const auto record = bank.asset.Record(ActionAsset::Groups, group);
        return !record.empty() && Read<uint16_t>(record, 0) == (animation ? 2 : 1);
    }
    static uint32_t Index(std::span<const uint8_t> records, uintptr_t address) {
        if (!address) return NoEdge;
        const auto begin = uintptr_t(records.data());
        if (address < begin || address - begin >= records.size() || (address - begin) % 8)
            throw std::runtime_error("foreign native transition record");
        return static_cast<uint32_t>((address - begin) / 8);
    }
    static uint32_t ContextGroup(const Runner& bound, const Bank& bank) {
        return Index(bank.asset.Data(ActionAsset::Groups), Read<uintptr_t>(bound.binding.context, 0x38));
    }
    static bool ActiveGroup(const Bank& bank, uint32_t group, uint32_t active, bool animation) noexcept {
        return ValidGroup(bank, group, animation) && (active == NoGroup || active == group);
    }
    bool Matches(const Runner& bound, const Bank& bank, bool animation) const {
        const auto& binding=bound.binding;
        const auto runner=binding.runner,context=binding.context;
        const auto view = runner.subspan(0x10);
        if (Read<uintptr_t>(runner, 0) != base_ + (animation ? 0x7aeea0 : 0x7aedd0) ||
            Read<const void*>(runner, 0xd0) != context.data() ||
            Read<uintptr_t>(context, 0) != base_ + (animation ? 0x7aef10 : 0x7aee40) ||
            Read<uintptr_t>(context, 0x10) != base_ + 0x7d46f0 ||
            Read<uint32_t>(context, 8) != actor_ || Read<const void*>(context, 0x30) != view.data() ||
            Read<const void*>(context, 0x40) != binding.engine.data() || !bound.conditions.Stable() || !bank.asset.Matches(view))
            return false;
        const auto group = ContextGroup(bound, bank);
        if (Read<uint32_t>(runner, 0xd8) != bank.initial ||
            !ActiveGroup(bank, group, Read<uint32_t>(runner, 0xe0), animation) ||
            (!animation && Read<uintptr_t>(runner, 0xe8))) return false;
        for (size_t link = 0; link < (animation ? 6 : 1); ++link)
            if (Read<const uint8_t*>(context, 0x50 + link * 8) != bank.resources[group][link]) return false;
        return true;
    }
    static void RestoreGroup(const Runner& bound, const Bank& bank, uint32_t group, size_t links) noexcept {
        if (Read<const void*>(bound.binding.runner, 0x18) != bank.authored.data()) {
            Write(bound.binding.runner, 0x18, bank.authored.data());
            bank.asset.RestoreView(bound.binding.runner.subspan(0x10));
        }
        Write(bound.binding.context, 0x38, bank.asset.Record(ActionAsset::Groups, group).data());
        Write(bound.binding.runner, 0xd8, bank.initial);
        for (size_t link = 0; link < links; ++link)
            Write(bound.binding.context, 0x50 + link * 8, bank.resources[group][link]);
    }
    static const uint8_t* Edge(std::span<const uint8_t> edges, uint32_t index) noexcept {
        return index == NoEdge ? nullptr : edges.data() + index * 8;
    }
    static bool ValidQueue(const Bank& bank, uint32_t index) noexcept {
        if (index == NoEdge) return true;
        const auto edge = bank.asset.Record(ActionAsset::Edges, index);
        return !edge.empty() && edge[0] == bank.initial;
    }
    static bool ValidEdge(std::span<const uint8_t> edges, uint32_t index) noexcept {
        return index == NoEdge || index < edges.size() / 8;
    }
    static bool ValidClock(std::span<const uint8_t> payload) noexcept {
        if (Get32(payload) > 2) return false;
        for (size_t at = 4; at < ClockSize; at += 4)
            if (!std::isfinite(std::bit_cast<float>(Get32(payload.subspan(at))))) return false;
        return true;
    }
    static void EncodeClock(Bytes& payload, const Runner& group) {
        for (size_t at = 0; at < ClockSize; at += 4)
            Put32(payload, Read<uint32_t>(group.binding.context, ClockOffset + at));
    }
    static void RestoreClock(const Runner& group, std::span<const uint8_t> payload) noexcept {
        for (size_t at = 0; at < ClockSize; at += 4)
            Write(group.binding.context, ClockOffset + at, Get32(payload.subspan(at)));
    }

public:
    ActionTransitionDomain(uint32_t id, uint32_t actor, uintptr_t base, Binding animation, Binding command,
                           std::function<bool()> live, int network_slot=-1)
        : id_(id), actor_(actor), canonical_actor_(network_slot < 0 ? actor : uint32_t(network_slot)),
          base_(base), live_(std::move(live)) {
        if (!id_ || actor_ >= 24 || !base_ || !live_ || !live_() || network_slot < -1 || network_slot > 1)
            throw std::invalid_argument("native transition lifetime");
        const std::array<std::span<const uint8_t>, 6> regions{animation.runner, animation.context, animation.engine,
            command.runner, command.context, command.engine};
        for (size_t index = 0; index < regions.size(); ++index) {
            const auto& region = regions[index];
            const auto start = uintptr_t(region.data());
            if (!start || !region.size() || region.size() > UINTPTR_MAX - start || (start & 7))
                throw std::invalid_argument("native transition address extent");
            for (size_t prior = 0; prior < index; ++prior) {
                const auto other = uintptr_t(regions[prior].data());
                if (start < other + regions[prior].size() && other < start + region.size())
                    throw std::invalid_argument("overlapping native transition bindings");
            }
        }
        const auto check_asset = [&](std::span<const uint8_t> asset) {
            const auto start = uintptr_t(asset.data());
            if (!start || asset.empty() || asset.size() > UINTPTR_MAX - start)
                throw std::invalid_argument("native transition resource range");
            for (auto region : regions) {
                const auto other = uintptr_t(region.data());
                if (start < other + region.size() && other < start + asset.size())
                    throw std::invalid_argument("native transition resource alias");
            }
        };
        for (const auto& binding : {animation, command}) {
            check_asset(binding.authored);
            for (const auto& asset : binding.other_banks) check_asset(asset.authored);
        }
        animation_ = Bind(animation, true, base_);
        command_ = Bind(command, false, base_);
        if (!Stable()) throw std::invalid_argument("native transition objects do not match selected groups");
    }

    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return 6; }
    size_t Size() const noexcept override { return RunnerSize + 2 * ActionConditionCache::Size; }
    bool Stable() const noexcept override {
        try {
            if (!live_()) return false;
            const auto* a=BankAtAddress(animation_);
            const auto* c=BankAtAddress(command_);
            if (!a || !c || !Matches(animation_, *a, true) || !Matches(command_, *c, false)) return false;
            (void)Index(c->selected[ContextGroup(command_, *c)], Read<uintptr_t>(command_.binding.context, 0x48));
            (void)Index(a->selected[ContextGroup(animation_, *a)], Read<uintptr_t>(animation_.binding.context, 0x48));
            return ValidQueue(*a, Index(a->asset.Data(ActionAsset::Edges), Read<uintptr_t>(animation_.binding.runner, 0xe8)));
        }
        catch (...) { return false; }
    }
    Bytes Capture() const override {
        Bytes payload;
        payload.reserve(Size());
        AppendCapture(payload);
        return payload;
    }
    void AppendCapture(Bytes& payload) const override {
        const auto runner = animation_.binding.runner;
        const auto command = command_.binding.context;
        const auto* a=BankAtAddress(animation_);
        const auto* c=BankAtAddress(command_);
        if (!a||!c) throw std::runtime_error("missing native action bank");
        const auto group = ContextGroup(animation_, *a);
        const auto command_group = ContextGroup(command_, *c);
        if (!ValidGroup(*a,group,true) || !ValidGroup(*c,command_group,false))
            throw std::runtime_error("missing native action group");
        for (auto word : {canonical_actor_, a->initial, c->initial, uint32_t(Read<uint8_t>(runner, 8) & 1)})
            Put32(payload, word);
        Put64(payload, a->asset_identity);
        Put64(payload, c->asset_identity);
        Put32(payload, Index(a->asset.Data(ActionAsset::Edges), Read<uintptr_t>(runner, 0xe8)));
        Put32(payload, Index(c->selected[command_group], Read<uintptr_t>(command, 0x48)));
        EncodeClock(payload, animation_);
        EncodeClock(payload, command_);
        const auto context = animation_.binding.context;
        Put32(payload, Index(a->selected[group], Read<uintptr_t>(context, 0x48)));
        Put32(payload, group);
        Put32(payload, Read<uint32_t>(runner, 0xe0));
        for (const auto& bound : {&animation_, &command_}) {
            Put32(payload, Read<uint32_t>(bound->binding.context, 0xc));
            Put32(payload, Read<uint32_t>(bound->binding.context, 0x28));
        }
        Put32(payload, command_group);
        Put32(payload, Read<uint32_t>(command_.binding.runner, 0xe0));
        Put32(payload, Read<uint8_t>(command_.binding.runner, 8) & 1);
        animation_.conditions.Append(payload);
        command_.conditions.Append(payload);
    }
    bool Validate(std::span<const uint8_t> payload) const noexcept override {
        if (payload.size() != Size() || Get32(payload) != canonical_actor_ || Get32(payload.subspan(12)) > 1) return false;
        const auto* a=BankWithIdentity(animation_,Get64(payload.subspan(16)),Get32(payload.subspan(4)));
        const auto* c=BankWithIdentity(command_,Get64(payload.subspan(24)),Get32(payload.subspan(8)));
        if(!a||!c)return false;
        const auto pending = Get32(payload.subspan(32));
        const auto command = Get32(payload.subspan(36));
        const auto runtime = payload.subspan(LinksSize + 2 * ClockSize);
        const auto group = Get32(runtime.subspan(4));
        const auto command_group = Get32(runtime.subspan(28));
        return ActiveGroup(*a, group, Get32(runtime.subspan(8)), true) &&
               ActiveGroup(*c, command_group, Get32(runtime.subspan(32)), false) &&
               Get32(runtime.subspan(12)) <= 1 && Get32(runtime.subspan(20)) <= 1 && Get32(runtime.subspan(36)) <= 1 &&
               ValidEdge(c->selected[command_group], command) && ValidQueue(*a, pending) &&
               ValidClock(payload.subspan(LinksSize, ClockSize)) &&
               ValidClock(payload.subspan(LinksSize + ClockSize, ClockSize)) &&
               ValidEdge(a->selected[group], Get32(runtime)) &&
               // A group switch can retain the prior group's predicate result until
               // the next evaluation. Both indices are relative to an authored group.
               animation_.conditions.Validate(payload.subspan(RunnerSize, ActionConditionCache::Size), animation_.max_edges) &&
               command_.conditions.Validate(payload.last(ActionConditionCache::Size), command_.max_edges);
    }
    void Apply(std::span<const uint8_t> payload) noexcept override {
        const auto& a=*BankWithIdentity(animation_,Get64(payload.subspan(16)),Get32(payload.subspan(4)));
        const auto& c=*BankWithIdentity(command_,Get64(payload.subspan(24)),Get32(payload.subspan(8)));
        const auto runner = animation_.binding.runner;
        const auto flags = Read<uint8_t>(runner, 8);
        Write(runner, 8, static_cast<uint8_t>((flags & 0xfe) | Get32(payload.subspan(12))));
        Write(runner, 0xe8, Edge(a.asset.Data(ActionAsset::Edges), Get32(payload.subspan(32))));
        RestoreClock(animation_, payload.subspan(LinksSize, ClockSize));
        RestoreClock(command_, payload.subspan(LinksSize + ClockSize, ClockSize));
        const auto runtime = payload.subspan(LinksSize + 2 * ClockSize);
        const auto group = Get32(runtime.subspan(4));
        RestoreGroup(animation_, a, group, 6);
        Write(runner, 0xe0, Get32(runtime.subspan(8)));
        Write(animation_.binding.context, 0x48, Edge(a.selected[group], Get32(runtime)));
        Write(animation_.binding.context, 0xc, Get32(runtime.subspan(12)));
        Write(animation_.binding.context, 0x28, Get32(runtime.subspan(16)));
        Write(command_.binding.context, 0xc, Get32(runtime.subspan(20)));
        Write(command_.binding.context, 0x28, Get32(runtime.subspan(24)));
        const auto command_group = Get32(runtime.subspan(28));
        RestoreGroup(command_, c, command_group, 1);
        Write(command_.binding.runner, 0xe0, Get32(runtime.subspan(32)));
        const auto command_flags=Read<uint8_t>(command_.binding.runner, 8);
        Write(command_.binding.runner, 8, static_cast<uint8_t>((command_flags & 0xfe) | Get32(runtime.subspan(36))));
        Write(command_.binding.context, 0x48, Edge(c.selected[command_group], Get32(payload.subspan(36))));
        animation_.conditions.Apply(payload.subspan(RunnerSize, ActionConditionCache::Size));
        command_.conditions.Apply(payload.last(ActionConditionCache::Size));
    }
};

}
