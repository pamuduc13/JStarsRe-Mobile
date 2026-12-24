// SPDX-License-Identifier: GPL-2.0-or-later
// Native clock fixture for the two enabled body-hit records in Lucky Man's
// normal action-23 Great Fortune path. Contact and guard input are outside
// this isolated measurement. Action transitions use the native end signal.
#pragma once
#include "luckyman_square_timing.hpp"

namespace LuckyManSquareTimingFixture {
template<class T> T Read(const unsigned char* bytes, size_t offset) {
    T value{};
    std::memcpy(&value, bytes + offset, sizeof(value));
    return value;
}

template<class Model, class Window, class Check>
JStarsMods::Json Run(unsigned char* image, const JStarsMods::Json& data, int rate, Check check) {
    using JStarsMods::Hex;
    auto model_tick = reinterpret_cast<void(GUEST*)(void*, unsigned)>(image + 0x325ca0);
    auto window_init = reinterpret_cast<void(GUEST*)(void*, void*, void*)>(image + 0x65780);
    auto window_tick = reinterpret_cast<void(GUEST*)(void*)>(image + 0x649b0);
    auto expired = reinterpret_cast<int(GUEST*)(void*)>(image + 0x2f2e40);
    const auto measure_pose = [&](const auto& pose, float playback_scale = 1.f) {
        const auto record = Hex(pose.at("record"));
        Model model;
        const float authored_step = 2.f * Read<float>(record.data(), 20) * playback_scale;
        model.reset(1, authored_step);
        const float length = pose.at("model_units").template get<float>();
        std::memcpy(model.clip.data() + 0x38, &length, sizeof(length));
        int updates = 0;
        while (!model.word(0x60) && updates < 4 * rate) {
            model_tick(model.object.data(), 0);
            ++updates;
        }
        check(model.word(0x60) == 1 && model.value(8) == length && model.guards(),
            "Lucky Man timing model emits native one-shot completion signal");
        return updates;
    };
    const auto measure_window = [&](const auto& record) {
        Window window;
        const int delay = Read<int16_t>(record.data(), 2);
        const int8_t life = Read<int8_t>(record.data(), 4);
        window.reset(reinterpret_cast<uintptr_t>(image + 0x2f2df0), static_cast<int16_t>(delay), life);
        std::memcpy(window.record.data(), record.data(), record.size());
        window_init(window.owner.data(), window.data(), window.record.data());
        check(std::abs(window.target(0) - delay / 30.f) < 1e-6f &&
            std::abs(window.target(0x20) - life / 30.f) < 1e-6f,
            "Lucky Man native body-hit record retains authored delay and lifetime");
        int open = 0;
        while (!window.active() && open < 4 * rate) {
            window_tick(window.owner.data());
            AuthoredBlock(window.data(), image + 0x64b91);
            ++open;
        }
        int lifetime = 0;
        while (!expired(window.data() + 0x20) && lifetime < rate) {
            window_tick(window.owner.data());
            ++lifetime;
        }
        check(window.active() && expired(window.data() + 0x20) && window.guards(),
            "Lucky Man timing window activates then expires through native timers");
        return std::array<int, 2>{open, lifetime};
    };
    const auto first = Hex(data.at("first_record"));
    const auto second = Hex(data.at("second_record"));
    const auto first_window = measure_window(first);
    const auto second_window = measure_window(second);
    const int first_end = measure_pose(data.at("first_pose"));
    const int second_end = measure_pose(data.at("second_pose"));
    int defender_end = 0, corrected_defender_end = 0;
    for (const auto& reaction : data.at("receiver_poses")) {
        const int end = measure_pose(reaction);
        if (defender_end == 0) defender_end = end;
        check(end == defender_end, "Sampled standing light front/rear recovery has equal duration");
        const int corrected_end = measure_pose(reaction, JStarsLuckymanSquare::ReactionPlaybackScale);
        if (corrected_defender_end == 0) corrected_defender_end = corrected_end;
        check(corrected_end == corrected_defender_end,
            "Lucky Man corrected light reaction recovery preserves equal duration across fighters");
    }
    int special_end = 0;
    for (const auto& reaction : data.at("special_receiver_poses")) {
        const int end = measure_pose(reaction);
        if (special_end == 0) special_end = end;
        check(end == special_end, "Bobobo alternate form native clip end is unchanged");
    }
    const int earliest_gap = first_end - first_window[0] + second_window[0];
    // The first contact may land anywhere in its active window. The last
    // possible sampled contact is one update before the expiry signal.
    const int latest_gap = earliest_gap - (first_window[1] - 1);
    check(first_end == 8 * rate / 30 && defender_end == 17 * rate / 30,
        "Authored first hit clip and sampled receiver recovery durations");
    check(second_window[0] >= 13 * rate / 30 && second_window[0] <= 13 * rate / 30 + 1 &&
        second_window[0] < second_end, "Second hit opens within its native extra-hit pose");
    check(earliest_gap > defender_end, "Unmodified Great Fortune earliest hit allows defender recovery before second window");
    check(earliest_gap + 2 <= corrected_defender_end,
        "Extended light-reaction model state covers earliest second hit with two-update safety margin");
    check(special_end == 20 * rate / 30 && special_end >= earliest_gap,
        "Bobobo form-1 native model clip outlasts the earliest second hit");
    // The body producer copies the two stamina fields to descriptor+0x6c/+0x70.
    // Owner freeze and exact collision/update order remain outside this fixture.
    return {{"rate", rate}, {"first_open", first_window[0]}, {"first_lifetime", first_window[1]},
        {"first_model_end", first_end}, {"second_open", second_window[0]}, {"second_lifetime", second_window[1]},
        {"second_model_end", second_end}, {"receiver_model_end", defender_end},
        {"earliest_contact_gap", earliest_gap}, {"latest_contact_gap", latest_gap},
        {"early_contact_recovery_gap", earliest_gap - defender_end},
        {"corrected_receiver_model_end", corrected_defender_end},
        {"corrected_early_contact_margin", corrected_defender_end - earliest_gap},
        {"receiver_characters", data.at("receiver_characters")},
        {"ordinary_receiver_records", data.at("receiver_poses").size()},
        {"bobobo_form1_native_model_end", special_end}, {"bobobo_special_predicate_executed", false},
        {"first_hit_stamina_fields", {Read<int16_t>(first.data(), 0x30), Read<uint16_t>(first.data(), 0x32)}},
        {"freeze_simulated", false}, {"actual_collision_or_guard_input_verified", false}};
}
}
