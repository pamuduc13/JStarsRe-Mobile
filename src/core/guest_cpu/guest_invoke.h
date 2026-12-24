// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Calls a function pointer that the game handed to an HLE library (a callback,
// handler or thread entry). On an x86-64 host the guest code is directly
// callable. On the FEXCore (ARM64) builds it is x86-64 code that the host CPU
// cannot run, so the call goes through the guest CPU instead. Host functions
// (registered internally by the emulator) are still called directly.

#include <string_view>
#include <type_traits>
#include <utility>

#include "common/types.h"

#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
#include "core/guest_cpu/guest_callback.h"
#endif

namespace Core {

template <typename Fn, typename... Args>
decltype(auto) InvokeGuest(Fn fn, [[maybe_unused]] std::string_view label, Args&&... args) {
    static_assert(std::is_pointer_v<Fn>, "InvokeGuest expects a function pointer");
    using Result = std::invoke_result_t<Fn, Args...>;
#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
    if (AetherPS4::GuestCpu::IsGuestFunctionAddress(reinterpret_cast<const void*>(fn))) {
        const u64 raw = AetherPS4::GuestCpu::RunGuestFunctionOrAbort(
            reinterpret_cast<const void*>(fn), label, std::forward<Args>(args)...);
        if constexpr (std::is_void_v<Result>) {
            return;
        } else if constexpr (std::is_pointer_v<Result>) {
            return reinterpret_cast<Result>(raw);
        } else {
            return static_cast<Result>(raw);
        }
    }
#endif
    return fn(std::forward<Args>(args)...);
}

} // namespace Core
