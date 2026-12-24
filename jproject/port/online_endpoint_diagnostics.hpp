// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

// Log decisions only. Never used to accept peers or alter network packets.
namespace JStarsEndpointDiagnostics {
struct Decision { bool emit=false; uint64_t generation=0; bool changed=false; };
struct State {
    std::mutex mutex;
    uint64_t generation=0;
    std::unordered_map<std::string,uint8_t> publications;
    bool echo_seen=false;
    uint64_t echo=0;
};
inline State state;
inline void RegistrationChanged() {
    std::lock_guard lock(state.mutex);
    ++state.generation;
    state.publications.clear();
    state.echo_seen=false;
    state.echo=0;
}
inline Decision Publication(const std::string& identity,bool sent) {
    std::lock_guard lock(state.mutex);
    auto entry=state.publications.try_emplace(identity,0).first;
    // At most the first failure and first success per identity/registration.
    const uint8_t bit=sent?2:1;
    const bool emit=(entry->second&bit)==0;
    entry->second|=bit;
    return {emit,state.generation,false};
}
inline Decision Echo(uint32_t address,uint16_t port) {
    std::lock_guard lock(state.mutex);
    const uint64_t endpoint=(uint64_t(address)<<16)|port;
    const bool changed=state.echo_seen && state.echo!=endpoint;
    const bool emit=!state.echo_seen || changed;
    state.echo_seen=true;
    state.echo=endpoint;
    return {emit,state.generation,changed};
}
}
