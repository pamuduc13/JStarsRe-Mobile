// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_health_hooks.hpp"

namespace JStarsRollbackHealthRecoveryHooks {
namespace Detail {
inline constexpr size_t StoreRva = 0x5b490;
inline constexpr size_t RecoveryDeltaOffset = 0xe8;
inline constexpr size_t StoreBytes = 8;
inline constexpr size_t SpliceBytes = 16;
inline constexpr auto Original = "41898424ac000000418bb42418010000";
inline uintptr_t module_base{};
// Keep the executable bridge alive while a native caller can return through it.
inline void* bridge{};

inline void __attribute__((sysv_abi)) ObserveStore(void* fighter, uint32_t current_hp,
                                                   uint32_t previous_hp) noexcept {
    using namespace JStarsRollbackHealthHooks;
    const auto callback = observe;
    if (!callback) return;

    const auto address = reinterpret_cast<uintptr_t>(fighter);
    Step step{};
    step.source = Source::Recovery;
    JStarsRollbackHealthHooks::Detail::Sample after{};
    step.failure = JStarsRollbackHealthHooks::Detail::Capture(module_base, address, after);
    if (step.failure == Failure::None) {
        if (previous_hp > INT32_MAX || after.health[1] != current_hp ||
            !JStarsRollbackHealthHooks::Detail::Fetch(address, RecoveryDeltaOffset, step.recovery_delta)) {
            step.failure = Failure::HealthContract;
        } else {
            // The original store writes only current HP. EDX held the old word
            // before that store and the checked read sees the exact new word.
            step.before = step.after = after.health;
            step.before[1] = previous_hp;
            step.actor = after.binding.actor;
            step.team = after.binding.team;
        }
    }
    callback(step);
}

inline void WriteJump(unsigned char* at, uintptr_t target) {
    constexpr unsigned char jump[]{0xff,0x25,0,0,0,0};
    std::memcpy(at, jump, sizeof(jump));
    std::memcpy(at + sizeof(jump), &target, sizeof(target));
}
} // namespace Detail

inline void Prepare(uintptr_t base, size_t size) {
    if (!JStarsRollbackHealthHooks::observe) return;
    using namespace Detail;
    using JStarsMods::Require;
    Require(!bridge && base && size >= JStarsRollbackHealthHooks::Detail::MatchManagerRva + sizeof(uintptr_t) &&
            size <= UINTPTR_MAX - base,
            "invalid or repeated health recovery hook preparation");
    for (const auto& patch : JStarsMods::plan.patches) {
        const bool overlap = patch.rva < StoreRva + SpliceBytes &&
            (patch.rva >= StoreRva || patch.before.size() > StoreRva - patch.rva);
        Require(!overlap, "native recovery store already has a patch");
    }
    auto before = JStarsMods::Hex(Original);
    std::array<unsigned char, SpliceBytes> actual{};
    Require(JStarsRollbackHealthHooks::Detail::Fetch(base, StoreRva, actual) &&
            std::equal(actual.begin(), actual.end(), before.begin()),
            "native recovery store prefix mismatch");

    // The original SysV stamina call at 5b4a3 takes only RDI and ESI.
    // At the splice RSP is already call-aligned. Save flags, remember old HP
    // in EDX, and run the original HP store before observing the change.
    constexpr unsigned char prologue[]{
        0x9c,                               // pushfq
        0x41,0x8b,0x94,0x24,0xac,0,0,0,      // mov edx,[r12+0xac]
    };
    constexpr unsigned char observe_changed[]{
        0x39,0xc2,                          // cmp edx,eax
        0x74,0x17,                          // je restore flags
        0x50,                               // push rax, call alignment after pushfq
        0x4c,0x89,0xe7,                     // mov rdi,r12
        0x89,0xc6,                          // mov esi,eax
        0xff,0x15,2,0,0,0,0xeb,8,           // call [rip+2], skip callback address
    };
    constexpr size_t observer_address = sizeof(prologue) + StoreBytes + sizeof(observe_changed);
    constexpr size_t restore = observer_address + sizeof(uintptr_t);
    constexpr size_t stamina_load = restore + 2;
    constexpr size_t resume_jump = stamina_load + SpliceBytes - StoreBytes;
    constexpr size_t compare_branch_end = sizeof(prologue) + StoreBytes + 4;
    static_assert(restore + 1 - compare_branch_end == observe_changed[3]);
    std::array<unsigned char, resume_jump + 14> code{};
    std::memcpy(code.data(), prologue, sizeof(prologue));
    std::memcpy(code.data() + sizeof(prologue), before.data(), StoreBytes);
    std::memcpy(code.data() + sizeof(prologue) + StoreBytes, observe_changed, sizeof(observe_changed));
    const auto target = JStarsGuest::Address(&ObserveStore);
    std::memcpy(code.data() + observer_address, &target, sizeof(target));
    code[restore] = 0x58;                    // pop rax
    code[restore + 1] = 0x9d;                // popfq
    std::memcpy(code.data() + stamina_load, before.data() + StoreBytes, SpliceBytes - StoreBytes);
    WriteJump(code.data() + resume_jump, base + StoreRva + SpliceBytes);

    std::vector<unsigned char> after(SpliceBytes, 0x90);
    auto* page = VirtualAlloc(nullptr, code.size(), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    Require(page, "health recovery code allocation failed");
    std::memcpy(page, code.data(), code.size());
    DWORD protection{};
    if (!VirtualProtect(page, code.size(), PAGE_EXECUTE_READ, &protection) ||
        !FlushInstructionCache(GetCurrentProcess(), page, code.size())) {
        VirtualFree(page, 0, MEM_RELEASE);
        throw std::runtime_error("health recovery code sealing failed");
    }
    WriteJump(after.data(), reinterpret_cast<uintptr_t>(page));
    try {
        JStarsMods::plan.patches.push_back(
            {"diagnostic:native-fighter-recovery-store", StoreRva, std::move(before), std::move(after)});
    } catch (...) {
        VirtualFree(page, 0, MEM_RELEASE);
        throw;
    }
    module_base = base;
    bridge = page;
}
} // namespace JStarsRollbackHealthRecoveryHooks
