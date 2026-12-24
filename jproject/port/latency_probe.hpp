// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include "core/net/guest_net.h"
#include "core/net/p2p_codec.h"
#include "latency_trace.hpp"

namespace JStarsLatency {
inline void Probe(const std::filesystem::path& csv) {
    using namespace Core::Net;
    using namespace Core::Net::P2P;
    using namespace std::chrono_literals;
    const auto require = [](bool ok) {
        if (!ok) throw std::runtime_error("Latency loopback fixture failed");
    };
    require(Host::Initialize());
    Start(csv);
    const auto create = [&] {
        Host::Error error{};
        auto transport = Transport::Create(AF_INET, Endpoint::IPv4("127.0.0.1", 0),
            std::make_unique<FramingCodec>(std::make_shared<Keyring>()), {}, &error);
        require(bool(transport));
        return transport;
    };
    auto local = create();
    auto remote = create();
    auto echo = remote->CreateDatagram();
    require(echo->Bind(31002) == Host::Error::Ok);
    SetP2PTransport(AF_INET, local);
    const auto socket = P2PSocketCreate(AF_INET, false);
    require(socket.error == Host::Error::Ok);
    const auto id = static_cast<s32>(socket.value);
    require(P2PSocketBind(id, 31001).error == Host::Error::Ok);
    const auto epoll = EpollCreate();
    require(epoll.error == Host::Error::Ok);
    const auto ep = static_cast<s32>(epoll.value);
    require(EpollControl(ep, EpollOp::Add, id, Host::EvIn, 0, 0).error == Host::Error::Ok);
    require(SocketSetRecvTimeout(id, 250ms).error == Host::Error::Ok);
    const auto endpoint = Endpoint::IPv4("127.0.0.1", remote->BoundPort());
    std::array<GuestEpollEvent, 1> ready{};
    std::array<SelectEntry, 1> select{{{id, Host::EvIn, 0}}};
    const auto empty = EpollWait(ep, ready, 25'000);
    require(empty.error == Host::Error::Ok && empty.value == 0);
    for (u8 sequence = 0; sequence < 40; ++sequence) {
        const auto start = Now();
        require(P2PSocketSendTo(id, &sequence, 1, false, &endpoint, 31002).value == 1);
        Endpoint from;
        u16 vport{};
        std::array<u8, 1> received{};
        const auto deadline = Clock::now() + 250ms;
        IoResult request;
        do {
            request = echo->RecvFrom(received, false, &from, &vport);
            if (request.error == Host::Error::WouldBlock) std::this_thread::yield();
        } while (request.error == Host::Error::WouldBlock && Clock::now() < deadline);
        require(request.error == Host::Error::Ok && request.bytes == 1 && received[0] == sequence);
        require(echo->SendTo(received, &from, vport).bytes == 1);
        const auto wait = sequence % 2 ? EpollWait(ep, ready, 250'000)
                                       : SocketSelect(select, 250'000);
        require(wait.error == Host::Error::Ok && wait.value == 1);
        // Deliberately hold one acknowledged packet to calibrate queue-age reporting.
        if (sequence == 39) std::this_thread::sleep_for(40ms);
        u8 response{};
        const auto reply = P2PSocketRecvFrom(id, &response, 1, false, false, nullptr, nullptr);
        require(reply.error == Host::Error::Ok && reply.value == 1 && response == sequence);
        if (sequence != 39) Record("fixture_rtt", id, Now() - start);
    }
    const auto local_address = Endpoint::IPv4("127.0.0.1", local->BoundPort());
    const std::array<u8, 1> marker{0xa5};
    {
        std::jthread sender([&] {
            std::this_thread::sleep_for(25ms);
            echo->SendTo(marker, &local_address, 31001);
        });
        const auto wake = EpollWait(ep, ready, 250'000);
        require(wake.error == Host::Error::Ok && wake.value == 1);
    }
    u8 response{};
    require(P2PSocketRecvFrom(id, &response, 1, false, false, nullptr, nullptr).value == 1);
    require(response == marker.front());
    // Exercise multiple receive batches and verify the P2P FIFO remains ordered.
    constexpr unsigned burst_count = 192;
    for (unsigned index = 0; index < burst_count; ++index) {
        const std::array<u8, 1> packet{static_cast<u8>(index)};
        require(echo->SendTo(packet, &local_address, 31001).bytes == 1);
    }
    for (unsigned index = 0; index < burst_count; ++index) {
        const auto packet = P2PSocketRecvFrom(id, &response, 1, false, false, nullptr, nullptr);
        require(packet.error == Host::Error::Ok && packet.value == 1 && response == index);
    }
    const auto timeout = P2PSocketRecvFrom(id, &response, 1, false, false, nullptr, nullptr);
    require(timeout.error == Host::Error::WouldBlock || timeout.error == Host::Error::TimedOut);
    EpollDestroy(ep);
    SocketClose(id);
    SetP2PTransport(AF_INET, nullptr);
}
}
