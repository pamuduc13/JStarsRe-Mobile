// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace JStarsRollback {

// The network Tag input subset for one fixed four-fighter roster. The caller
// holds the owner/controller lifetimes and exclusion through each operation.
// Other parts of a handoff (action, camera used for movement, bench and tag
// timers) belong to separate domains.
class NetworkTagInputDomain final : public StateDomain {
public:
    static constexpr size_t ControllerBytes=0x598;
    static constexpr size_t ConfigBytes=0x4815c;
    struct Controller {
        std::span<uint8_t> bytes;
        uint32_t actor;
    };

private:
    static constexpr uintptr_t ControllerType=0x7b1e20;
    static constexpr size_t Input=0x200, First=0x1c, End=0x2f8, Axis=0x2e8;
    static constexpr size_t PlayerRecord=4+(End-First)+4;
    static constexpr size_t TeamBytes=16;
    static constexpr int NetworkRoute=2, CpuRoute=3;

    static constexpr size_t PayloadBytes=TeamBytes+4*PlayerRecord;
    struct Binding {
        std::span<uint8_t> bytes;
        uint32_t actor;
        int tape_slot;
        uintptr_t type;
    };
    struct Roles {
        uint32_t leader;
        int network_device, cpu_device;
    };
    uint32_t id_;
    uintptr_t base_;
    std::array<Binding,4> bindings_;
    std::array<uint32_t,2> participants_;
    size_t local_team_;
    std::span<uint8_t> config_;
    std::function<bool()> live_;

    template<class T> static T Read(std::span<const uint8_t> bytes, size_t at) noexcept {
        T value;
        std::memcpy(&value,bytes.data()+at,sizeof(value));
        return value;
    }
    template<class T> static void Write(std::span<uint8_t> bytes, size_t at,T value) noexcept {
        std::memcpy(bytes.data()+at,&value,sizeof(value));
    }
    static std::span<uint8_t> InputOf(const Binding& binding) noexcept {
        return binding.bytes.subspan(Input);
    }
    std::optional<Roles> ReadRoles(size_t team) const noexcept {
        const auto first=team*2;
        const int first_route=Read<int>(InputOf(bindings_[first]),0x14);
        const int second_route=Read<int>(InputOf(bindings_[first+1]),0x14);
        if (!((first_route==NetworkRoute&&second_route==CpuRoute)||
              (first_route==CpuRoute&&second_route==NetworkRoute))) return {};
        const auto leader=first+size_t(first_route==CpuRoute);
        const auto reserve=leader^1;
        const auto network=InputOf(bindings_[leader]);
        const auto cpu=InputOf(bindings_[reserve]);
        if (Read<uint32_t>(network,0x10)!=participants_[team]||Read<uint32_t>(cpu,0x10)!=reserve) return {};
        return Roles{static_cast<uint32_t>(leader),Read<int>(network,8),Read<int>(cpu,8)};
    }
    bool StableBinding(const Binding& binding) const noexcept {
        const auto input=InputOf(binding);
        return Read<uintptr_t>(binding.bytes,0)==base_+ControllerType&&
               Read<uintptr_t>(input,0)==binding.type&&Read<uint32_t>(input,0xc)==binding.actor&&
               Read<int>(input,0x18)==binding.tape_slot&&
               Read<int>(binding.bytes,0x28)==Read<int>(input,8)&&
               Read<int>(binding.bytes,0x2c)==Read<int>(input,0x14);
    }
    void WriteRole(size_t slot, uint32_t source, int route, int device) noexcept {
        const auto controller=bindings_[slot].bytes;
        const auto input=InputOf(bindings_[slot]);
        Write(controller,0x28,device);
        Write(controller,0x2c,route);
        Write(input,8,device);
        Write(input,0x10,source);
        Write(input,0x14,route);
    }

public:
    // Controllers are in immutable native roster order (red 0/1, blue 2/3).
    // The participant numbers are the trusted route-2 source keys for this match.
    NetworkTagInputDomain(uint32_t id,uintptr_t base,const std::array<Controller,4>& controllers,
                          const std::array<uint32_t,2>& participants,size_t local_team,
                          std::span<uint8_t> config,std::function<bool()> live)
        : id_(id),base_(base),participants_(participants),local_team_(local_team),
          config_(config),live_(std::move(live)) {
        if (!id||!base||base>UINTPTR_MAX-ControllerType||local_team>=2||config.size()<ConfigBytes||participants_[0]>=4||
            participants_[1]>=4||participants_[0]==participants_[1]||!live_||!live_())
            throw std::invalid_argument("network tag input profile");
        std::array<std::span<uint8_t>,5> regions{config_.first(ConfigBytes)};
        for (size_t slot=0;slot<controllers.size();++slot) {
            const auto& [bytes,actor]=controllers[slot];
            if (bytes.size()<ControllerBytes||actor>=24)
                throw std::invalid_argument("network tag controller extent");
            regions[slot+1]=bytes.first(ControllerBytes);
            bindings_[slot]={regions[slot+1],actor,0,0};
            for (size_t prior=0;prior<slot;++prior)
                if (bindings_[prior].actor==actor) throw std::invalid_argument("duplicate network tag actor");
        }
        for (size_t n=0;n<regions.size();++n) {
            const auto start=uintptr_t(regions[n].data());
            if (!start||regions[n].size()>UINTPTR_MAX-start)
                throw std::invalid_argument("network tag input region");
            for (size_t prior=0;prior<n;++prior) {
                const auto other=uintptr_t(regions[prior].data());
                if (start<other+regions[prior].size()&&other<start+regions[n].size())
                    throw std::invalid_argument("overlapping network tag input regions");
            }
        }
        for (auto& binding:bindings_) {
            const auto input=InputOf(binding);
            binding.tape_slot=Read<int>(input,0x18);
            binding.type=Read<uintptr_t>(input,0);
        }
        if (!Stable()) throw std::invalid_argument("network tag input ownership");
    }

    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return 1; }
    size_t Size() const noexcept override { return PayloadBytes; }
    bool Stable() const noexcept override {
        try {
            if (!live_()||Read<int>(config_,4)!=2||
                !std::all_of(bindings_.begin(),bindings_.end(),[this](const auto& binding){return StableBinding(binding);}))
                return false;
            const auto red=ReadRoles(0),blue=ReadRoles(1);
            return red&&blue&&Read<uint32_t>(config_,0x48158)==(local_team_?blue:red)->leader;
        } catch (...) { return false; }
    }
    Bytes Capture() const override {
        Bytes result;
        result.reserve(Size());
        for (size_t team=0;team<2;++team) {
            const auto roles=ReadRoles(team);
            if (!roles) throw std::runtime_error("network tag input route changed");
            Put32(result,roles->leader);
            Put32(result,participants_[team]);
        }
        for (const auto& binding:bindings_) {
            const auto input=InputOf(binding);
            Put32(result,binding.actor);
            for (size_t at=First;at<End;at+=4) Put32(result,Read<uint32_t>(input,at));
            Put32(result,Read<uint8_t>(input,0x36c)&1u);
        }
        return result;
    }
    bool Validate(std::span<const uint8_t> payload) const noexcept override {
        if (payload.size()!=Size()) return false;
        for (size_t team=0;team<2;++team)
            if (Get32(payload.subspan(team*8))/2!=team||
                Get32(payload.subspan(team*8+4))!=participants_[team]) return false;
        auto records=payload.subspan(TeamBytes);
        for (const auto& binding:bindings_) {
            if (Get32(records)!=binding.actor||Get32(records.subspan(PlayerRecord-4))>1) return false;
            for (size_t at=Axis;at<End;at+=4) {
                const auto axis=std::bit_cast<float>(Get32(records.subspan(4+at-First)));
                if (!std::isfinite(axis)||std::abs(axis)>1.0000001f) return false;
            }
            records=records.subspan(PlayerRecord);
        }
        return true;
    }
    void Apply(std::span<const uint8_t> payload) noexcept override {
        for (size_t team=0;team<2;++team) {
            const auto roles=*ReadRoles(team);
            const auto leader=Get32(payload.subspan(team*8));
            const auto reserve=leader^1u;
            WriteRole(leader,participants_[team],NetworkRoute,roles.network_device);
            WriteRole(reserve,reserve,CpuRoute,roles.cpu_device);
            if (team==local_team_) Write(config_,0x48158,leader);
        }
        auto records=payload.subspan(TeamBytes);
        for (const auto& binding:bindings_) {
            const auto input=InputOf(binding);
            for (size_t at=First;at<End;at+=4) Write(input,at,Get32(records.subspan(4+at-First)));
            const auto flags=Read<uint8_t>(input,0x36c)&0xfeu;
            Write(input,0x36c,static_cast<uint8_t>(flags|Get32(records.subspan(PlayerRecord-4))));
            records=records.subspan(PlayerRecord);
        }
    }
};

}
