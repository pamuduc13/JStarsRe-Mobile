// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace JStarsOnlineMatchTrace {

inline bool Enabled() {
    static const bool enabled = [] {
        const auto* setting = std::getenv("JSTARS_ONLINE_MATCH_TRACE");
        return setting && std::string_view(setting) == "1";
    }();
    return enabled;
}

struct Burst {
    int phase = -1, team = -1, red_voltage{}, blue_voltage{};
    uint32_t votes{}, elapsed{};
};

struct Fighter {
    int actor = -1, route{}, action = -1, animation = -1;
    int character = -1, type = -1;
    int health = -1, recoverable = -1, stamina = -1;
    std::array<uint32_t, 3> position{};
    uint32_t commands{}, flags{};
    std::array<uint32_t, 4> axes{};
    unsigned publications{};
};

// Accessed under the native Training runtime's battle gate. All comparisons
// use roster seats and the native replay cursor, with actor IDs for reference.
struct Match {
    static constexpr unsigned FrameLimit = 36000;
    std::array<Fighter, 6> fighters;
    Burst before;
    uint64_t tick{}, last_tick{};
    uint32_t seed{};
    unsigned map{}, fps{}, tag_players{};
    const char* format = "default";
    unsigned sequence{}, frames{};
    bool active{}, started{};

    void Reset(unsigned stage, uint32_t random_seed, unsigned frame_rate,
               const char* room_format, unsigned tags) {
        ++sequence;
        map = stage;
        seed = random_seed;
        fps = frame_rate;
        format = room_format;
        tag_players = tags;
        frames = 0;
        active = false;
        started = false;
    }

    bool Begin(uint64_t next, const std::array<Fighter, 6>& roster, Burst burst) {
        if (frames >= FrameLimit || active || (started && next <= last_tick)) return false;
        if (!started) {
            unsigned humans = 0, present = 0;
            for (const auto& fighter : roster) {
                if (fighter.actor < 0) continue;
                ++present;
                humans += fighter.route == 1 || fighter.route == 2;
            }
            if (!present) return false;
            std::fprintf(stderr, "JSTARS_ONLINE_MATCH opened match=%u map=%u seed=%08x fps=%u format=%s humans=%u tag_players=%u\n",
                         sequence, map, seed, fps, format, humans, tag_players);
        }
        tick = next;
        fighters = roster;
        before = burst;
        return active = true;
    }

    void Observe(uint64_t sample, int actor, uint32_t commands, uint32_t flags,
                 const std::array<uint32_t, 4>& axes) {
        if (!active || sample != tick || actor < 0) return;
        for (auto& fighter : fighters) {
            if (fighter.actor != actor) continue;
            fighter.commands = commands;
            fighter.flags = flags;
            fighter.axes = axes;
            ++fighter.publications;
            return;
        }
    }

    void Finish(Burst after, uint64_t state_hash) {
        if (!active) return;
        active = false;
        started = true;
        last_tick = tick;
        ++frames;
        std::array<char, 1400> line{};
        size_t used = 0;
        const auto append = [&](const char* format, auto... args) {
            const auto remaining = line.size() - used;
            const int written = std::snprintf(line.data() + used, remaining, format, args...);
            if (written > 0 && static_cast<size_t>(written) < remaining) used += written;
        };
        append("JSTARS_ONLINE_MATCH frame=%llu match=%u hash=%016llx "
               "burst_before=%d,%d,%08x,%08x,%d,%d burst_after=%d,%d,%08x,%08x,%d,%d",
               static_cast<unsigned long long>(tick), sequence, static_cast<unsigned long long>(state_hash),
               before.phase, before.team, before.votes, before.elapsed, before.red_voltage, before.blue_voltage,
               after.phase, after.team, after.votes, after.elapsed, after.red_voltage, after.blue_voltage);
        for (unsigned seat = 0; seat < fighters.size(); ++seat) {
            const auto& fighter = fighters[seat];
            if (fighter.actor < 0) continue;
            append(" seat%u=%d,%d,%d,%d,%d,%d,%d,%d,%d,%08x,%08x,%08x,%u,%08x,%02x,%08x,%08x,%08x,%08x",
                   seat, fighter.actor, fighter.route, fighter.character, fighter.type,
                   fighter.action, fighter.animation, fighter.health, fighter.recoverable, fighter.stamina,
                   fighter.position[0], fighter.position[1], fighter.position[2], fighter.publications,
                   fighter.commands, fighter.flags, fighter.axes[0], fighter.axes[1], fighter.axes[2], fighter.axes[3]);
        }
        line[used++] = '\n';
        std::fwrite(line.data(), 1, used, stderr);
    }
};

inline Match match;
}
