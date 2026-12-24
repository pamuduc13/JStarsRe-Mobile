// SPDX-License-Identifier: GPL-2.0-or-later
// Guest <-> host call bridge for the J-Project runtime.
//
// On x86-64 hosts (the original Windows build) guest PS4 code and the runtime share one
// instruction set, so the runtime calls game functions through plain function pointers and
// patches game code to jump straight into native callbacks. On ARM64 (Android/iOS) the game
// runs under FEXCore, so both directions must cross the FEX HLE bridge instead:
//
//   JStarsGuest::Cast<Fn>(address)(args...)   host -> guest call (replaces reinterpret_cast<Fn>)
//   JStarsGuest::Address(&callback)           guest-callable address of a host function
//                                             (replaces reinterpret_cast<uintptr_t>(&callback))
//
// Both compile to the original direct forms when SHADPS4_ENABLE_FEX_GUEST_CPU is not defined.
#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <type_traits>
#include <unordered_map>

#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
#include <memory>
#include "common/logging/log.h"
#include "common/singleton.h"
#include "core/guest_cpu/hle_call_adapter.h"
#include "core/linker.h"
#endif

namespace JStarsGuest {

template <class T>
inline constexpr bool IsFunctionPointer =
    std::is_pointer_v<T> && std::is_function_v<std::remove_pointer_t<T>>;

template <class T>
inline constexpr bool IsVectorValue = std::is_same_v<T, float> || std::is_same_v<T, double>;

// 16-byte SSE values (e.g. __m128 passed by value) occupy one whole XMM register.
template <class T>
inline constexpr bool IsWideVectorValue =
    sizeof(T) == 16 && std::is_trivially_copyable_v<T> && !std::is_pointer_v<T> &&
    !std::is_integral_v<T>;

template <class T>
inline constexpr bool IsIntegerValue =
    std::is_integral_v<T> || std::is_enum_v<T> || std::is_pointer_v<T> ||
    std::is_same_v<T, std::nullptr_t> || std::is_member_pointer_v<T>;

#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
[[noreturn]] inline void Fatal(std::uintptr_t address, int stage, int error) {
    LOG_CRITICAL(Core_Linker, "J-Project guest call {:#x} failed: stage={} error={}", address,
                 stage, error);
    std::abort();
}
#endif

template <class F>
class Function;

// A guest (x86-64 SysV) function at a fixed guest address, callable from host code.
template <class R, class... A>
class Function<R (*)(A...)> {
public:
    using Pointer = R (*)(A...);

    constexpr Function() = default;
    constexpr Function(std::nullptr_t) {}
    explicit Function(std::uintptr_t address) : address_{address} {}

    std::uintptr_t address() const { return address_; }
    explicit operator bool() const { return address_ != 0; }
    friend bool operator==(const Function& a, const Function& b) {
        return a.address_ == b.address_;
    }
    friend bool operator==(const Function& a, std::nullptr_t) { return a.address_ == 0; }

    R operator()(A... args) const {
#ifndef SHADPS4_ENABLE_FEX_GUEST_CPU
        return reinterpret_cast<Pointer>(address_)(args...);
#else
        std::array<std::uint64_t, 8> integers{};
        std::array<std::array<std::uint64_t, 2>, 8> vectors{};
        std::size_t integer_count = 0, vector_count = 0;
        (Encode(args, integers, integer_count, vectors, vector_count), ...);
        if (integer_count > 7) Fatal(address_, -1, 7); // only 6 register + 1 stack slot
        auto* linker = Common::Singleton<Core::Linker>::Instance();
        const auto result = linker->CallGuestWithVectors(
            address_, std::span<const std::uint64_t>{integers.data(), integer_count},
            std::span<const std::array<std::uint64_t, 2>>{vectors.data(), vector_count});
        const auto* state = std::get_if<Core::GuestExecutionState>(&result);
        if (state == nullptr) {
            const auto& failure = std::get<Core::GuestExecutionFailure>(result);
            Fatal(address_, static_cast<int>(failure.Stage), failure.Error);
        }
        return Decode(*state);
#endif
    }

private:
#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
    template <class T>
    static void Encode(T value, std::array<std::uint64_t, 8>& integers, std::size_t& integer_count,
                       std::array<std::array<std::uint64_t, 2>, 8>& vectors,
                       std::size_t& vector_count) {
        using V = std::remove_cvref_t<T>;
        if constexpr (IsVectorValue<V>) {
            std::uint64_t bits = 0;
            std::memcpy(&bits, &value, sizeof(V));
            vectors.at(vector_count++) = {bits, 0};
        } else if constexpr (IsWideVectorValue<V>) {
            std::array<std::uint64_t, 2> bits{};
            std::memcpy(bits.data(), &value, sizeof(V));
            vectors.at(vector_count++) = bits;
        } else if constexpr (IsIntegerValue<V>) {
            std::uint64_t bits = 0;
            if constexpr (std::is_pointer_v<V>) {
                bits = reinterpret_cast<std::uintptr_t>(value);
            } else if constexpr (std::is_same_v<V, std::nullptr_t>) {
                bits = 0;
            } else if constexpr (std::is_same_v<V, bool>) {
                bits = value ? 1 : 0;
            } else if constexpr (std::is_signed_v<V> && !std::is_enum_v<V>) {
                bits = static_cast<std::uint64_t>(static_cast<std::int64_t>(value));
            } else {
                bits = static_cast<std::uint64_t>(value);
            }
            integers.at(integer_count++) = bits;
        } else {
            static_assert(sizeof(V) == 0,
                          "JStarsGuest: by-value struct arguments are not supported; pass a pointer");
        }
    }

    static R Decode(const Core::GuestExecutionState& state) {
        if constexpr (std::is_void_v<R>) {
            return;
        } else if constexpr (std::is_same_v<R, bool>) {
            return (state.Gpr[0] & 0xff) != 0;
        } else if constexpr (IsVectorValue<R>) {
            R value{};
            std::memcpy(&value, state.Xmm[0].data(), sizeof(R));
            return value;
        } else if constexpr (IsWideVectorValue<R>) {
            R value{};
            std::memcpy(&value, state.Xmm[0].data(), sizeof(R));
            return value;
        } else if constexpr (std::is_pointer_v<R>) {
            return reinterpret_cast<R>(static_cast<std::uintptr_t>(state.Gpr[0]));
        } else if constexpr (IsIntegerValue<R>) {
            return static_cast<R>(state.Gpr[0]);
        } else if constexpr (std::is_trivially_copyable_v<R> && sizeof(R) <= 16) {
            // SysV INTEGER-class aggregates come back in RAX:RDX.
            std::array<std::uint64_t, 2> raw{state.Gpr[0], state.Gpr[2]};
            R value{};
            std::memcpy(&value, raw.data(), sizeof(R));
            return value;
        } else {
            static_assert(sizeof(R) == 0, "JStarsGuest: unsupported guest return type");
        }
    }
#endif

    std::uintptr_t address_{};
};

// reinterpret_cast replacement: guest function pointer types become callable Function
// wrappers; every other type is a plain reinterpret_cast.
template <class T, class From>
inline auto Cast(From value) {
    if constexpr (IsFunctionPointer<T>) {
#ifndef SHADPS4_ENABLE_FEX_GUEST_CPU
        return reinterpret_cast<T>(value);
#else
        if constexpr (std::is_pointer_v<From>) {
            return Function<T>{reinterpret_cast<std::uintptr_t>(value)};
        } else {
            return Function<T>{static_cast<std::uintptr_t>(value)};
        }
#endif
    } else {
        return reinterpret_cast<T>(value);
    }
}

#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
// Host function -> guest-callable veneer address (registered once, then cached).
template <class R, class... A>
inline std::uintptr_t HostEntry(R (*function)(A...)) {
    static std::mutex mutex;
    static std::unordered_map<std::uintptr_t, std::uintptr_t> entries;
    const auto key = reinterpret_cast<std::uintptr_t>(function);
    std::scoped_lock lock{mutex};
    if (const auto found = entries.find(key); found != entries.end()) return found->second;
    auto* linker = Common::Singleton<Core::Linker>::Instance();
    const auto entry = linker->RegisterHostCallback(
        Core::GuestCpu::MakeHleCallAdapter(function), "jproject.callback");
    if (entry == 0) Fatal(key, -2, 0);
    entries.emplace(key, entry);
    return entry;
}
#endif

// reinterpret_cast<uintptr_t>(&x) replacement. Functions handed to guest code get a veneer;
// data addresses are unchanged (guest and host share one address space).
template <class T>
inline std::uintptr_t Address(T* pointer) {
#ifdef SHADPS4_ENABLE_FEX_GUEST_CPU
    if constexpr (std::is_function_v<T>) {
        return HostEntry(pointer);
    }
#endif
    return reinterpret_cast<std::uintptr_t>(pointer);
}

} // namespace JStarsGuest
