// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <chrono>
#include <future>
#include <utility>

namespace JStarsStartup {
// Complete loading before guest execution; only the waiting window thread
// pumps events. Worker failures cross the future instead of being swallowed.
template<class Work, class Pump>
void Load(Work&& work, Pump&& pump) {
    auto pending = std::async(std::launch::async, std::forward<Work>(work));
    while (pending.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready)
        pump();
    pending.get();
}
}
