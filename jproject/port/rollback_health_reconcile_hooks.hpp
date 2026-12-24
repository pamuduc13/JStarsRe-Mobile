// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_health_hooks.hpp"

namespace JStarsRollbackHealthReconcileHooks {
namespace Detail {
inline constexpr size_t EntryRva = 0x5e070;
inline constexpr size_t DamageReturnRva = 0x5e01f;
inline constexpr auto NativeBody = "8b87ac0000008b8fb400000039c10f4ec18987b0000000c3";
inline constexpr size_t NativeBytes = 24;
using Reconcile = int32_t (__attribute__((sysv_abi)) *)(void*);

// The observer may run on a guest thread during shutdown. The copied native
// leaf remains executable for the lifetime of the process.
inline Reconcile native_reconcile{};
inline uintptr_t module_base{};
inline size_t module_size{};

inline int32_t __attribute__((sysv_abi, noinline)) ObserveReconcile(void* fighter) {
    using namespace JStarsRollbackHealthHooks;
    using JStarsRollbackHealthHooks::Detail::Capture;
    const auto observer = observe;
    const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    // The KO branch in an observed damage call includes this native write
    // in its own before/after pair. Never report a second nested transition.
    if (!observer || caller == module_base + DamageReturnRva)
        return native_reconcile(fighter);

    const auto address = reinterpret_cast<uintptr_t>(fighter);
    JStarsRollbackHealthHooks::Detail::Sample before{}, after{};
    const auto before_status = Capture(module_base, address, before);
    const auto result = native_reconcile(fighter);
    if (before_status != Failure::None) return result;
    Step step{};
    step.source = Source::Reconcile;
    if (Capture(module_base, address, after) != Failure::None || before.binding != after.binding)
        step.failure = Failure::BindingChanged;
    else if (before.health[0] != after.health[0] || before.health[1] != after.health[1] ||
             before.health[3] != after.health[3] ||
             after.health[2] != std::min(before.health[1], before.health[3]) ||
             result != static_cast<int32_t>(after.health[2]))
        step.failure = Failure::HealthContract;
    else if (before.health[2] == after.health[2])
        return result;
    else {
        step.actor = before.binding.actor;
        step.team = before.binding.team;
        step.before = before.health;
        step.after = after.health;
        if (caller > module_base && caller - module_base < module_size && caller - module_base <= UINT32_MAX)
            step.caller_return_rva = static_cast<uint32_t>(caller - module_base);
    }
    Report(observer,address,step);
    return result;
}
} // namespace Detail

inline void Prepare(uintptr_t base, size_t size) {
    if (!JStarsRollbackHealthHooks::observe) return;
    using namespace Detail;
    using JStarsRollbackHealthHooks::Detail::Fetch;
    using JStarsMods::Require;
    Require(!native_reconcile && base && size <= UINTPTR_MAX - base && size >= EntryRva + NativeBytes,
            "invalid or repeated native HP reconcile hook preparation");
    for (const auto& patch : JStarsMods::plan.patches)
        Require(!(patch.rva < EntryRva + NativeBytes &&
                  (patch.rva >= EntryRva || patch.before.size() > EntryRva - patch.rva)),
                "native HP reconcile already has a patch");
    const auto expected = JStarsMods::Hex(NativeBody);
    std::array<unsigned char, NativeBytes> actual{};
    std::array<unsigned char, 6> damage_call{};
    constexpr std::array<unsigned char, 6> expected_call{0xff,0x90,0xb8,0,0,0};
    MEMORY_BASIC_INFORMATION info{};
    Require(VirtualQuery(reinterpret_cast<const void*>(base + EntryRva), &info, sizeof(info)) &&
            ((info.Protect & 0xff) == PAGE_EXECUTE_READ || (info.Protect & 0xff) == PAGE_EXECUTE_READWRITE ||
             (info.Protect & 0xff) == PAGE_EXECUTE_WRITECOPY) &&
            Fetch(base, EntryRva, actual) && std::equal(actual.begin(), actual.end(), expected.begin(), expected.end()) &&
            Fetch(base, DamageReturnRva - damage_call.size(), damage_call) && damage_call == expected_call,
            "native HP reconcile or nested damage call bytes mismatch");

    // The complete native leaf has no relative addressing or external jumps.
    // Copy it as a callable original and install a register-preserving jump.
    std::vector<unsigned char> after(NativeBytes, 0x90);
    constexpr unsigned char jump[]{0xff,0x25,0,0,0,0};
    const auto observer = JStarsGuest::Address(&ObserveReconcile);
    std::memcpy(after.data(), jump, sizeof(jump));
    std::memcpy(after.data() + sizeof(jump), &observer, sizeof(observer));
    auto* page = VirtualAlloc(nullptr, actual.size(), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    Require(page, "native HP reconcile code allocation failed");
    std::memcpy(page, actual.data(), actual.size());
    DWORD previous{};
    if (!VirtualProtect(page, actual.size(), PAGE_EXECUTE_READ, &previous) ||
        !FlushInstructionCache(GetCurrentProcess(), page, actual.size())) {
        VirtualFree(page, 0, MEM_RELEASE);
        throw std::runtime_error("native HP reconcile code sealing failed");
    }
    module_base = base;
    module_size = size;
    native_reconcile = JStarsGuest::Cast<Reconcile>(page);
    JStarsMods::plan.patches.push_back({"diagnostic:native-fighter-hp-reconcile", EntryRva,
                                       expected, std::move(after)});
}
} // namespace JStarsRollbackHealthReconcileHooks
