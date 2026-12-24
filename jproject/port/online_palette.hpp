// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "online_compatibility.hpp"
#include "online_trace.hpp"
#include "replus_color_palette.hpp"
#include "training_quick_select.hpp"

#include <utility>

namespace JStarsOnlinePalette {

inline bool Active() {
    return JStarsColorPalette::enabled && JStarsOnlineCompat::enabled &&
           JStarsOnline::lobby_room_id.load(std::memory_order_acquire);
}

// Keep stock Teams reserve encoding for the default palette. The lower
// range carries Bo-bobo's alternate plus the reserve's fighter and type.
// The hosted build marker versions both extensions, including this range.
inline constexpr unsigned FighterCount = JStarsTraining::QuickFighters.size();
inline constexpr unsigned RedWithoutReserve = FighterCount * 3 + 1;
inline constexpr unsigned ReserveStride = 42;
static_assert(RedWithoutReserve < 0x80);

inline bool WantsRed(uint8_t member_byte) {
    return member_byte && member_byte <= RedWithoutReserve;
}

inline uint8_t PublishPreference(uint8_t reserve, bool red) {
    if (!red) return reserve;
    const unsigned code = reserve & 0x7f;
    const auto fighter = std::ranges::find(JStarsTraining::QuickFighters, code % ReserveStride,
                                          &JStarsTraining::QuickChoice::id);
    if (!(reserve & 0x80) || code / ReserveStride >= 3 ||
        fighter == JStarsTraining::QuickFighters.end()) return RedWithoutReserve;
    return uint8_t(1 + code / ReserveStride * FighterCount +
                   (fighter - JStarsTraining::QuickFighters.begin()));
}

inline uint8_t PublishedReserve(uint8_t value) {
    if (!WantsRed(value)) return value;
    if (value == RedWithoutReserve) return 0;
    const auto code = unsigned(value) - 1;
    const auto fighter = JStarsTraining::QuickFighters[code % FighterCount].id;
    return uint8_t(0x80 | (code / FighterCount * ReserveStride + fighter));
}

struct Preference { uint16_t member; uint8_t preset; };
inline constexpr size_t RosterBytes = 92, RowStride = 20;
inline constexpr std::array<size_t, 6> PaletteBytes{17, 37, 57, 77, 83, 87};
inline constexpr uint8_t PaletteV1 = 0xa0;

template<class T>
inline T Value(const void* bytes, size_t offset) {
    T value{};
    std::memcpy(&value, static_cast<const uint8_t*>(bytes) + offset, sizeof(value));
    return value;
}

struct Seat { int character{-1}; uint16_t member{}; unsigned team{}; uint8_t preset{}; };
using Seats = std::array<Seat, 6>;

inline std::optional<Seats> WireSeats(std::span<const uint8_t, RosterBytes> wire) {
    Seats seats;
    std::array<unsigned, 2> team_sizes{};
    for (unsigned row = 0; row < 4; ++row) {
        const auto* fighter = wire.data() + row * RowStride;
        const unsigned team = fighter[0xa];
        if (team >= 2 || ++team_sizes[team] > 2) return {};
        seats[row] = {Value<uint16_t>(fighter, 8),
                      fighter[0x10] ? uint16_t{} : Value<uint16_t>(fighter, 0x12), team};
    }
    for (unsigned team = 0; team < 2; ++team) {
        seats[4 + team] = {Value<uint16_t>(wire.data(), 80 + team * 4), 0, team};
    }
    return seats;
}

// Preferences are ordered by the host first, then by native player order.
// CPU partners and supports use the preference of their team's first human.
inline bool Stamp(std::span<uint8_t, RosterBytes> wire, std::span<const Preference> preferences) {
    auto seats = WireSeats(wire);
    if (!seats || preferences.empty()) return false;
    std::array<uint16_t, 2> team_owner{};
    for (const auto& preference : preferences) {
        const auto seat = std::ranges::find(*seats, preference.member, &Seat::member);
        if (seat != seats->end() && !team_owner[seat->team]) team_owner[seat->team] = preference.member;
    }
    std::array<unsigned, 2> used{};
    for (const auto& preference : preferences) {
        for (auto& seat : *seats) {
            const auto owner = seat.member ? seat.member : team_owner[seat.team];
            if (owner != preference.member || seat.character != JStarsColorPalette::Bobobo) continue;
            constexpr unsigned count = JStarsColorPalette::Count(JStarsColorPalette::Bobobo);
            const auto desired = unsigned(preference.preset) < count ? unsigned(preference.preset) : 0;
            seat.preset = uint8_t(desired);
            for (unsigned step = 0; step < count; ++step) {
                const auto candidate = (desired + step) % count;
                if (used[1 - seat.team] & (1u << candidate)) continue;
                seat.preset = uint8_t(candidate);
                break;
            }
            used[seat.team] |= 1u << seat.preset;
        }
    }
    for (size_t row = 0; row < seats->size(); ++row)
        wire[PaletteBytes[row]] = uint8_t(PaletteV1 | (*seats)[row].preset);
    return true;
}

struct Room {
    uint64_t id{}, epoch{};
    bool operator==(const Room&) const = default;
};

inline Room CurrentRoom() {
    const auto epoch = JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire);
    const auto room = JStarsOnline::lobby_room_id.load(std::memory_order_acquire);
    return {room, epoch};
}

struct Pending { Room room; Seats seats; };
inline std::mutex pending_gate;
inline std::optional<Pending> pending;
inline std::atomic<uint64_t> active_epoch{};
inline std::atomic<uint64_t> match_generation{};
inline std::atomic<unsigned> red_seats{};

// Called during the native prebattle copy, once for the host's committed
// roster on either client. Advance every round, including identical rematches.
inline void Capture(std::span<const uint8_t, RosterBytes> wire, Room room) {
    std::lock_guard lock(pending_gate);
    pending.reset();
    red_seats.store(0, std::memory_order_release);
    active_epoch.store(0, std::memory_order_release);
    if (!Active() || room != CurrentRoom()) return;
    auto seats = WireSeats(wire);
    if (!seats) return;
    for (size_t row = 0; row < seats->size(); ++row) {
        auto& seat = (*seats)[row];
        const auto marker = wire[PaletteBytes[row]];
        const auto preset = uint8_t(marker & 0x0f);
        if ((marker & 0xf0) != PaletteV1 ||
            (preset && preset >= JStarsColorPalette::Count(seat.character))) return;
        seat.preset = preset;
    }
    pending = Pending{room, *seats};
}

// Native actor records are filled in team order, with support records 4/5.
// Check the final configuration before exposing a color to the renderer.
inline void BindMatch(std::span<const std::byte> config) {
    std::lock_guard lock(pending_gate);
    const auto match = std::exchange(pending, std::nullopt);
    red_seats.store(0, std::memory_order_release);
    active_epoch.store(0, std::memory_order_release);
    if (!Active() || !match || match->room != CurrentRoom()) return;
    const auto layout = JStarsOnline::ReadFriendlyConfiguration(config);
    if (!layout) return;
    unsigned red = 0, record = 0;
    const auto bind = [&](const Seat& seat, unsigned index) {
        const unsigned offset = 0x60 + 0x94 * index;
        if (seat.character != JStarsColorPalette::Bobobo || seat.preset != 1 ||
            Value<uint16_t>(config.data(), offset) != seat.character ||
            (seat.member && Value<uint16_t>(config.data(), offset + 0x78) != seat.member)) return;
        if (std::ranges::find(layout->teams[seat.team], int(index)) != layout->teams[seat.team].end())
            red |= 1u << index;
    };
    for (unsigned team = 0; team < 2; ++team) {
        for (unsigned row = 0; row < 4; ++row) {
            const auto& seat = match->seats[row];
            if (seat.team == team) bind(seat, record++);
        }
        bind(match->seats[4 + team], 4 + team);
    }
    red_seats.store(red, std::memory_order_release);
    match_generation.fetch_add(1, std::memory_order_release);
    active_epoch.store(match->room.epoch, std::memory_order_release);
}

inline uint64_t MatchGeneration() {
    if (!Active()) return 0;
    const auto epoch = JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire);
    if (active_epoch.load(std::memory_order_acquire) != epoch) return 0;
    const auto generation = match_generation.load(std::memory_order_acquire);
    return JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire) == epoch &&
           active_epoch.load(std::memory_order_acquire) == epoch ? generation : 0;
}

inline int PresetForRosterSeat(int seat, int character) {
    if (unsigned(seat) >= 6 || character != JStarsColorPalette::Bobobo || !Active()) return 0;
    const auto epoch = JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire);
    if (active_epoch.load(std::memory_order_acquire) != epoch) return 0;
    const unsigned red = red_seats.load(std::memory_order_acquire);
    return JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire) == epoch &&
           active_epoch.load(std::memory_order_acquire) == epoch &&
           (red & (1u << seat)) ? 1 : 0;
}

} // namespace JStarsOnlinePalette
