// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mods.hpp"
#include "adventure_dialogue_timing.hpp"

namespace JStarsAdventureTiming {
inline std::vector<JStarsMods::Patch> Patches() {
    using JStarsMods::Hex;
    // J-Adventure ships share these native updates across their hull IDs.
    // Convert fixed per-update deltas only. All world, input and draw calls
    // continue at the selected rate. Ship data and speed caps retain their units.
    std::vector<JStarsMods::Patch> patches{
        {"builtin-fps60:adventure-movement-constants", 0x13caa1, Hex("6666666666662e0f1f840000000000"),
            Hex("cdcc4c3dcdcc4cbd000000be909090")},
        {"builtin-fps60:adventure-steering-constants", 0x13d1b1, Hex("6666666666662e0f1f840000000000"),
            Hex("8fc2753c6f12833b0ad7a33b909090")},
        {"builtin-fps60:adventure-ballistic-constants", 0x13d2b1, Hex("6666666666662e0f1f840000000000"),
            Hex("0ad7a3bb8988883c00002042909090")},
        {"builtin-fps60:adventure-cannon-recovery-constants", 0x141cf1, Hex("6666666666662e0f1f840000000000"),
            Hex("0000c6420000c44290909090909090")},
        {"builtin-fps60:adventure-player-ship-horizontal-load", 0x13c721, Hex("6666666666662e0f1f840000000000"),
            Hex("c4c17a1095d0010000e90200000090")},
        {"builtin-fps60:adventure-player-ship-horizontal-step", 0x13c731, Hex("6666666666662e0f1f840000000000"),
            Hex("c5ea591507304300c3909090909090")},
        {"builtin-fps60:adventure-player-ship-horizontal", 0x1889f4, Hex("c4c17a1095d0010000"),
            Hex("e8283dfbff90909090")},
        {"builtin-fps60:adventure-other-ship-horizontal-step", 0x13c7a1, Hex("6666666666662e0f1f840000000000"),
            Hex("c52a5915972f4300c4c17259cac390")},
        {"builtin-fps60:adventure-other-ship-horizontal", 0x17f142, Hex("c5aa59c0c4c17259ca"),
            Hex("e85ad6fbffc5aa59c0")},
        {"builtin-fps60:adventure-steer-limit", 0x18842f, Hex("c5fa100d35713e00"),
            Hex("c5fa100d7a4dfbff")},
        {"builtin-fps60:adventure-steer-restricted", 0x188508, Hex("c5fa100d74703e00"),
            Hex("c5fa100da54cfbff")},
        {"builtin-fps60:adventure-steer-turn", 0x188427, Hex("c5fa5e0539713e00"),
            Hex("c5fa5e0541713e00")},
        {"builtin-fps60:adventure-steer-bank", 0x18843b, Hex("c5ea5e052d713e00"),
            Hex("c5ea5e05764efbff")},
        {"builtin-fps60:adventure-steer-bank-return", 0x188452, Hex("c5f2580d1e713e00"),
            Hex("c5f2580d574efbff")},
        {"builtin-fps60:adventure-steer-bank-start", 0x188471, Hex("c5f2580dfb703e00"),
            Hex("c5f2580d404dfbff")},
        {"builtin-fps60:adventure-ship-stop-slowdown", 0x18809e, Hex("c5fa5805a6743e00"),
            Hex("c5fa5805ff49fbff")},
        {"builtin-fps60:adventure-ship-start-acceleration", 0x18829f, Hex("c5fa5805e5723e00"),
            Hex("c5fa5805fa47fbff")},
        {"builtin-fps60:adventure-ship-boost-acceleration", 0x188615, Hex("c5fa58056f6f3e00"),
            Hex("c5fa58058444fbff")},
        {"builtin-fps60:adventure-ship-script-deceleration", 0x188676, Hex("c5f25805ce6e3e00"),
            Hex("c5f258052744fbff")},
        {"builtin-fps60:adventure-ship-normal-deceleration", 0x188864, Hex("c5fa5805e06c3e00"),
            Hex("c5fa58053942fbff")},
        {"builtin-fps60:adventure-ascend", 0x188ce5, Hex("c5fa5805c3683e00"),
            Hex("c5fa5805db683e00")},
        {"builtin-fps60:adventure-descend", 0x188d7a, Hex("c5fa580532683e00"),
            Hex("c5fa5805273dfbff")},
        {"builtin-fps60:adventure-cruise-ascend", 0x188dfa, Hex("c5f2580dae673e00"),
            Hex("c5f2580dc6673e00")},
        {"builtin-fps60:adventure-cruise-descend", 0x188e1d, Hex("c5f2580d8f673e00"),
            Hex("c5f2580d843cfbff")},
        {"builtin-fps60:adventure-ship-bob-slow", 0x1891de, Hex("c5fa5805ae633e00"),
            Hex("c5fa58056a633e00")},
        {"builtin-fps60:adventure-ship-bob-fast", 0x18920a, Hex("c5f2580dae633e00"),
            Hex("c5f2580d82633e00")},
        {"builtin-fps60:adventure-ship-bob-side", 0x189236, Hex("c5f2580d82633e00"),
            Hex("c5f2580d56633e00")},
        {"builtin-fps60:adventure-other-ship-steer", 0x17edd5, Hex("c5fa5e05bbfd3e00"),
            Hex("c5fa5e05c7fd3e00")},
        {"builtin-fps60:adventure-other-ship-steer-limit", 0x17eddd, Hex("c5fa100db7fd3e00"),
            Hex("c5fa100dcce3fbff")},
        {"builtin-fps60:adventure-other-ship-script-turn", 0x17ee11, Hex("c5fa101d87fd3e00"),
            Hex("c5fa101d8ffd3e00")},
        {"builtin-fps60:adventure-other-ship-bank", 0x17ee32, Hex("c5ea5e056afd3e00"),
            Hex("c5ea5e057fe4fbff")},
        {"builtin-fps60:adventure-other-ship-bank-return", 0x17ee52, Hex("c5f2580d52fd3e00"),
            Hex("c5f2580d57e4fbff")},
        {"builtin-fps60:adventure-other-ship-bank-start", 0x17ee7c, Hex("c5f2580d24fd3e00"),
            Hex("c5f2580d35e3fbff")},
        {"builtin-fps60:adventure-other-ship-accelerate", 0x17ef82, Hex("c57a58152efc3e00"),
            Hex("c57a581517dbfbff")},
        {"builtin-fps60:adventure-other-ship-decelerate", 0x17efcc, Hex("c57a5815e8fb3e00"),
            Hex("c57a5815d1dafbff")},
        {"builtin-fps60:adventure-other-ship-visual-slow", 0x180b88, Hex("c5fa580514e73e00"),
            Hex("c5fa580510e73e00")},
        {"builtin-fps60:adventure-other-ship-visual-fast", 0x180bb2, Hex("c5f2580df6e63e00"),
            Hex("c5f2580deae63e00")},
        {"builtin-fps60:adventure-other-ship-visual-side", 0x180bdc, Hex("c5f2580dcce63e00"),
            Hex("c5f2580dc0e63e00")},
        // While a cannon shot is in flight, half-step both integration and
        // gravity. The separate aim-preview simulator retains its authored
        // 30 Hz steps and its original preview range.
        {"builtin-fps60:adventure-cannon-flight-delta", 0x185635, Hex("c4c17a10950c010000"),
            Hex("c5fa1015787cfbff90")},
        {"builtin-fps60:adventure-cannon-gravity-delta", 0x184b6c, Hex("c4c16a59950c010000"),
            Hex("c5ea59154187fbff90")},
        {"builtin-fps60:adventure-cannon-trajectory-drag", 0x184b4e, Hex("c5f2590d56a83e00"),
            Hex("c5f2590d6386fbff")},
        {"builtin-fps60:adventure-cannon-aim-up", 0x184e5d, Hex("c5fa58054fa53e00"),
            Hex("c5fa580527a73e00")},
        {"builtin-fps60:adventure-cannon-aim-down", 0x184eac, Hex("c5fa58050ca53e00"),
            Hex("c5fa580598a63e00")},
        {"builtin-fps60:adventure-cannon-end-expiry", 0x1842e5, Hex("c5f82e059fb03e00"),
            Hex("c5f82e0504dafbff")},
        {"builtin-fps60:adventure-cannon-end-action", 0x184ba3, Hex("c5f82e05e1a73e00"),
            Hex("c5f82e054ad1fbff")},
        {"builtin-fps60:adventure-cannon-cooldown", 0x1842fe, Hex("41c785c80200001e000000"),
            Hex("41c785c80200003c000000")},
        {"builtin-fps60:adventure-cannon-world-expiry", 0x1848f7, Hex("4183bdb80000003b"),
            Hex("4183bdb800000077")},
    };
    auto dialogue=JStarsAdventureDialogue::Patches();
    patches.insert(patches.end(), std::make_move_iterator(dialogue.begin()), std::make_move_iterator(dialogue.end()));
    return patches;
}

inline void Configure(int rate) {
    if (rate != 60) return;
    auto patches=Patches();
    auto& plan=JStarsMods::plan.patches;
    plan.insert(plan.end(), std::make_move_iterator(patches.begin()), std::make_move_iterator(patches.end()));
    std::ranges::sort(plan, {}, &JStarsMods::Patch::rva);
}
}
