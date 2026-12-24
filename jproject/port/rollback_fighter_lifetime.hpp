// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace JStarsRollback {

// Local lifetime witnesses for an isolated registry owned by one serial
// coordinator. Publication and retirement must be supplied by that registry's
// authoritative lifecycle. No native generation is inferred from a lookup or
// from a pointer. Keep this ledger alive while any snapshot domain uses it.
class FighterLifetimeWitnesses {
public:
    static constexpr size_t ActorCapacity = 24;
    struct Owner {
        const FighterLifetimeWitnesses* issuer{};
        uintptr_t address{};
        uint64_t generation{};
        size_t actor{};
        bool operator==(const Owner&) const = default;
    };
    struct Fighter {
        Owner owner{};
        uintptr_t address{};
        uint64_t generation{};
        bool operator==(const Fighter&) const = default;
    };

private:
    struct Slot {
        std::optional<Owner> owner;
        std::optional<Fighter> fighter;
    };
    std::array<Slot, ActorCapacity> slots_{};
    uint64_t last_generation_{};

    bool NewAddress(uintptr_t address) const noexcept {
        if (!address || last_generation_ == std::numeric_limits<uint64_t>::max()) return false;
        for (const auto& slot : slots_)
            if ((slot.owner && slot.owner->address == address) ||
                (slot.fighter && slot.fighter->address == address)) return false;
        return true;
    }

public:
    FighterLifetimeWitnesses() = default;
    FighterLifetimeWitnesses(const FighterLifetimeWitnesses&) = delete;
    FighterLifetimeWitnesses& operator=(const FighterLifetimeWitnesses&) = delete;

    bool Live(Owner owner) const noexcept {
        return owner.issuer == this && owner.generation && owner.actor < slots_.size() &&
               slots_[owner.actor].owner == owner;
    }
    bool Live(Fighter fighter) const noexcept {
        return Live(fighter.owner) && fighter.generation && slots_[fighter.owner.actor].fighter == fighter;
    }

    std::optional<Owner> PublishOwner(size_t actor, uintptr_t address) noexcept {
        if (actor >= slots_.size() || slots_[actor].owner || !NewAddress(address)) return std::nullopt;
        return slots_[actor].owner = Owner{this, address, ++last_generation_, actor};
    }
    std::optional<Fighter> PublishFighter(Owner owner, uintptr_t address) noexcept {
        if (!Live(owner) || slots_[owner.actor].fighter || !NewAddress(address)) return std::nullopt;
        return slots_[owner.actor].fighter = Fighter{owner, address, ++last_generation_};
    }
    bool RetireFighter(Fighter fighter) noexcept {
        if (!Live(fighter)) return false;
        slots_[fighter.owner.actor].fighter.reset();
        return true;
    }
    bool RetireOwner(Owner owner) noexcept {
        if (!Live(owner) || slots_[owner.actor].fighter) return false;
        slots_[owner.actor].owner.reset();
        return true;
    }
};
}
