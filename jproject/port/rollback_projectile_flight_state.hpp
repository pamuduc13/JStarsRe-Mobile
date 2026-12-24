// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include "rollback_sort_access.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>

namespace JStarsRollback {

struct ProjectileEffectEpisode {
    uintptr_t pool{}, effect{}, projectile{};
    uint64_t generation{};
    uintptr_t definition{};
    uint64_t definition_key{};
    bool operator==(const ProjectileEffectEpisode&) const = default;
};

// Native effect slots are reusable even while a projectile pool keeps its
// own objects resident. Observe the callback binding as a separate lifetime.
class ProjectileEffectEpisodes {
    std::mutex mutex_;
    std::array<ProjectileEffectEpisode, 256> entries_{};
    uint64_t generation_{};
    bool exhausted_{};
public:
    void RetireEffect(uintptr_t effect) {
        std::lock_guard lock(mutex_);
        for (auto& entry : entries_)
            if (entry.effect == effect) { entry = {}; return; }
    }
    void RetirePool(uintptr_t pool) {
        std::lock_guard lock(mutex_);
        for (auto& entry : entries_)
            if (entry.pool == pool) entry = {};
    }
    void Publish(uintptr_t pool, uintptr_t effect, uintptr_t projectile,
                 uintptr_t definition=0,uint64_t definition_key=0) {
        std::lock_guard lock(mutex_);
        if (exhausted_ || !pool || !effect || !projectile) return;
        auto empty = entries_.end();
        for (auto row = entries_.begin(); row != entries_.end(); ++row) {
            if (row->effect == effect || row->projectile == projectile) {
                exhausted_ = true;
                return;
            }
            if (!row->effect && empty == entries_.end()) empty = row;
        }
        if (generation_ == UINT64_MAX || empty == entries_.end()) {
            exhausted_ = true;
            return;
        }
        *empty = {pool, effect, projectile, ++generation_, definition, definition_key};
    }
    struct RestoreBinding {
        uintptr_t effect{}, projectile{}, definition{};
        uint64_t definition_key{};
        bool operator==(const RestoreBinding&) const = default;
    };

    std::optional<std::vector<RestoreBinding>> CapturePool(uintptr_t pool){
        if(!pool||!world_access.HeldExclusivelyByCaller())return {};
        std::lock_guard lock(mutex_);
        if(exhausted_)return {};
        std::vector<RestoreBinding> bindings;
        for(const auto& entry:entries_){
            if(entry.pool!=pool)continue;
            if(!entry.definition)return {};
            bindings.push_back({entry.effect,entry.projectile,entry.definition,entry.definition_key});
        }
        std::ranges::sort(bindings,{},&RestoreBinding::effect);
        return bindings;
    }

    // The caller prevalidates the restored native fields and pins their
    // authored allocations. Apply performs only the staged memory writes.
    // Both old and speculative handles remain retired after a successful rewind.
    template<class Apply>
    bool RestorePool(uintptr_t pool,std::span<const RestoreBinding> bindings,Apply&& apply){
        if(!pool||bindings.size()>entries_.size()||!world_access.HeldExclusivelyByCaller())return false;
        std::lock_guard lock(mutex_);
        if(exhausted_||bindings.size()>UINT64_MAX-generation_)return false;
        const auto outside=[pool](const auto& entry){return entry.pool&&entry.pool!=pool;};
        if(bindings.size()>entries_.size()-size_t(std::ranges::count_if(entries_,outside)))return false;
        for(size_t index=0;index<bindings.size();++index){
            const auto& binding=bindings[index];
            if(!binding.effect||!binding.projectile||!binding.definition||
               std::ranges::any_of(bindings.first(index),[&](const auto& prior){
                   return prior.effect==binding.effect||prior.projectile==binding.projectile;
               })||
               std::ranges::any_of(entries_,[&](const auto& entry){
                   return outside(entry)&&(entry.effect==binding.effect||entry.projectile==binding.projectile);
               }))return false;
        }
        if(!std::forward<Apply>(apply)())return false;
        for(auto& entry:entries_)if(entry.pool==pool)entry={};
        auto next=entries_.begin();
        for(const auto& binding:bindings){
            next=std::find_if(next,entries_.end(),[](const auto& entry){return !entry.effect;});
            *next++={pool,binding.effect,binding.projectile,++generation_,binding.definition,binding.definition_key};
        }
        return true;
    }

    std::optional<ProjectileEffectEpisode> Find(uintptr_t effect) {
        std::lock_guard lock(mutex_);
        if (exhausted_ || !effect) return {};
        for (const auto& entry : entries_)
            if (entry.effect == effect) return entry;
        return {};
    }
    bool Live(const ProjectileEffectEpisode& episode) { return Find(episode.effect) == episode; }
};

// The base projectile drives flight through a row of the native effect
// manager. Hold both allocations and their authored resources for the full
// checkpoint operation, including the canonical roster used by guided flight.
// Projectile attachments and effect pool membership need independent domains.
class ProjectileFlightDomain final : public StateDomain {
public:
    static constexpr size_t BodyBytes = 0x360, EffectBytes = 0x390, DefinitionBytes = 0xe8;
private:
    static constexpr auto FlightWords = std::to_array<size_t>({
        0xd0,0xd4,0xd8,0xdc,0xa4,0xa8,0xac,0x250});
    static constexpr auto EffectWords = std::to_array<size_t>({
        0x40,0x44,0x48,0x4c,0x50,0x54,0x58,0x5c,0x60,0x64,0x68,0x6c,
        0x70,0x74,0x78,0x7c,0xa0,0xa4,0xf4,0xf8,0xfc,0x100,0x110,0x114,0x118,0x11c});
    uint32_t id_, projectile_;
    uintptr_t image_;
    std::span<uint8_t> body_, effect_;
    std::span<const uint8_t> definition_;
    std::function<bool()> live_;
    uintptr_t effect_asset_{}, effect_options_{}, effect_descriptor_{};
    int native_index_{};
    uint64_t definition_key_{};
    std::array<int,24> targets_{};
    unsigned target_count_{};

    template<class T> static T Read(std::span<const uint8_t> bytes, size_t offset) noexcept {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }
    static void Write(std::span<uint8_t> bytes, size_t offset, uint32_t value) noexcept {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    }
    static bool Layout(std::span<const uint8_t> bytes, size_t extent, size_t alignment) noexcept {
        const auto address = uintptr_t(bytes.data());
        return bytes.size() == extent && address && !(address & (alignment - 1)) && extent <= UINTPTR_MAX - address;
    }
    static bool Aliases(std::span<const uint8_t> a, std::span<const uint8_t> b) noexcept {
        const auto start=uintptr_t(a.data()), other=uintptr_t(b.data());
        return start < other + b.size() && other < start + a.size();
    }
    unsigned Aim() const noexcept {
        const auto actor=Read<int>(body_,0x10);
        if(actor==-1)return 0;
        const auto end=targets_.begin()+target_count_;
        const auto target=std::find(targets_.begin(),end,actor);
        return target==end?UINT32_MAX:static_cast<unsigned>(target-targets_.begin()+1);
    }

public:
    ProjectileFlightDomain(uint32_t id, uint32_t projectile, uintptr_t image, std::span<uint8_t> body,
                           std::span<uint8_t> effect, std::span<const uint8_t> definition,
                           std::function<bool()> live, std::span<const int> canonical_targets={})
        : id_(id), projectile_(projectile), image_(image), body_(body), effect_(effect),
          definition_(definition), live_(std::move(live)) {
        if (!id || !image || image > UINTPTR_MAX - 0x7d46f0 || !live_ || !live_() ||
            !Layout(body, BodyBytes, 16) || !Layout(effect, EffectBytes, 16) ||
            !Layout(definition, DefinitionBytes, 1) || Aliases(body, effect) ||
            Aliases(effect, definition) || Aliases(body, definition) || canonical_targets.size()>targets_.size())
            throw std::invalid_argument("native projectile flight binding");
        uint32_t seen{};
        for(const auto actor:canonical_targets){
            if(actor<0||actor>=24||(seen&(1u<<actor)))throw std::invalid_argument("native projectile target roster");
            seen|=1u<<actor;
            targets_[target_count_++]=actor;
        }
        native_index_ = Read<int>(body, 0x14);
        effect_asset_ = Read<uintptr_t>(effect, 8);
        effect_options_ = Read<uintptr_t>(effect, 0xe0);
        effect_descriptor_ = Read<uintptr_t>(effect, 0xe8);
        definition_key_ = Checksum(definition);
        if (!Stable()) throw std::invalid_argument("unsupported native projectile flight episode");
    }

    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return 2; }
    size_t Size() const noexcept override { return 20 + (6 + FlightWords.size() + EffectWords.size()) * 4; }
    bool Stable() const noexcept override {
        try {
            return live_() && native_index_ >= 0 && native_index_ < 128 &&
                Read<uintptr_t>(body_, 0) == image_ + 0x7b2d10 &&
                Read<uintptr_t>(body_, 0x98) == image_ + 0x7d46f0 &&
                Read<const void*>(body_, 0x38) == definition_.data() &&
                Read<int>(body_, 0x14) == native_index_ && Aim()<=target_count_ &&
                Read<int>(body_, 0x254) == -1 && Read<int>(body_, 0x258) == -1 &&
                !Read<uintptr_t>(body_, 0x290) &&
                Read<uintptr_t>(effect_, 0) == image_ + 0x7cfb40 &&
                Read<int>(effect_, 0xd8) == native_index_ && Read<uint32_t>(effect_, 0x388) == 1 &&
                Read<uintptr_t>(effect_, 0x128) == image_ + 0x7e970 &&
                Read<const void*>(effect_, 0x130) == body_.data() &&
                effect_asset_ && Read<uintptr_t>(effect_, 8) == effect_asset_ &&
                effect_options_ && Read<uintptr_t>(effect_, 0xe0) == effect_options_ &&
                Read<uintptr_t>(effect_, 0xe8) == effect_descriptor_ &&
                !Read<uintptr_t>(effect_, 0xa8) && !Read<uint32_t>(effect_, 0x2c) &&
                !Read<uint32_t>(effect_, 0x30) && !Read<uint32_t>(effect_, 0x34);
        } catch (...) { return false; }
    }

    Bytes Capture() const override {
        Bytes bytes;
        bytes.reserve(Size());
        AppendCapture(bytes);
        return bytes;
    }
    void AppendCapture(Bytes& bytes) const override {
        Put32(bytes, projectile_);
        Put64(bytes, definition_key_);
        Put32(bytes,target_count_);
        Put32(bytes,Aim());
        for (const auto offset : {0x2cu,0x90u,0xa0u,0x144u}) Put32(bytes, Read<uint32_t>(body_, offset));
        Put32(bytes, Read<uint32_t>(effect_, 0x28));
        Put32(bytes, Read<uint32_t>(effect_, 0xf0));
        for (const auto offset : FlightWords) Put32(bytes, Read<uint32_t>(body_, offset));
        for (const auto offset : EffectWords) Put32(bytes, Read<uint32_t>(effect_, offset));
    }
    bool Validate(std::span<const uint8_t> bytes) const noexcept override {
        if (bytes.size() != Size() || Get32(bytes) != projectile_ ||
            Get64(bytes.subspan(4)) != definition_key_ || Get32(bytes.subspan(12))!=target_count_ ||
            Get32(bytes.subspan(16))>target_count_ || Get32(bytes.subspan(20)) > 1 ||
            Get32(bytes.subspan(28)) > 2 || Get32(bytes.subspan(32)) > 1 ||
            (Get32(bytes.subspan(36)) & 5) != 5 || (Get32(bytes.subspan(36)) & 2)) return false;
        for (size_t offset = 44; offset < bytes.size(); offset += 4)
            if (!std::isfinite(std::bit_cast<float>(Get32(bytes.subspan(offset))))) return false;
        return true;
    }
    void Apply(std::span<const uint8_t> bytes) noexcept override {
        const auto aim=Get32(bytes.subspan(16));
        Write(body_,0x10,static_cast<uint32_t>(aim?targets_[aim-1]:-1));
        size_t cursor = 20;
        const auto copy = [&](std::span<uint8_t> dest, size_t offset) {
            Write(dest, offset, Get32(bytes.subspan(cursor)));
            cursor += 4;
        };
        for (const auto offset : {0x2cu,0x90u,0xa0u,0x144u}) copy(body_, offset);
        copy(effect_, 0x28);
        copy(effect_, 0xf0);
        for (const auto offset : FlightWords) copy(body_, offset);
        for (const auto offset : EffectWords) copy(effect_, offset);
    }
};
}
