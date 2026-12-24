// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/net/p2p_transport.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <optional>
#include <stdexcept>

namespace JStarsGameplay {
using Core::Net::P2P::Endpoint;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

enum Kind : u8 { Probe=1, Challenge, Confirm, Poll, Candidate, Check, Ack, Direct, Relay, Delivery };
constexpr size_t header_size=30, tag_size=16, max_payload=1200;

class Key {
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_KEY_HANDLE key{};
public:
    Key() = default;
    Key(const Key&) = delete;
    ~Key() {
        if(key) BCryptDestroyKey(key);
        if(alg) BCryptCloseAlgorithmProvider(alg,0);
    }
    void Setup(std::vector<u8>& bytes) {
        if(bytes.size()!=32 ||
           BCryptOpenAlgorithmProvider(&alg,BCRYPT_AES_ALGORITHM,nullptr,0)<0 ||
           BCryptSetProperty(alg,BCRYPT_CHAINING_MODE,
               reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
               sizeof(BCRYPT_CHAIN_MODE_GCM),0)<0 ||
           BCryptGenerateSymmetricKey(alg,&key,nullptr,0,bytes.data(),32,0)<0) {
            throw std::runtime_error("gameplay route AES initialization failed");
        }
        SecureZeroMemory(bytes.data(),bytes.size());
    }
    bool CryptInPlace(bool encrypt,std::span<u8> header,std::span<u8> payload,
                      std::span<u8> tag) {
        std::array<u8,12> nonce{};
        nonce[3]=header[20];
        std::copy_n(header.begin()+22,8,nonce.begin()+4);
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce=nonce.data(); info.cbNonce=nonce.size();
        info.pbAuthData=header.data(); info.cbAuthData=header.size();
        info.pbTag=tag.data(); info.cbTag=tag.size();
        ULONG done=0;
        const auto op=encrypt ? BCryptEncrypt : BCryptDecrypt;
        const auto size=static_cast<ULONG>(payload.size());
        return op(key,payload.data(),size,&info,nullptr,0,payload.data(),size,&done,0)>=0 &&
               done==size;
    }
};

struct Window {
    u64 high=0, seen=0;
    bool Accept(u64 seq) {
        if(seq>high) {
            const auto delta=seq-high;
            seen=delta>=64 ? 1 : (seen<<delta)|1;
            high=seq;
            return true;
        }
        const auto delta=high-seq;
        if(delta>=64 || (seen&(u64{1}<<delta))) return false;
        seen|=u64{1}<<delta;
        return true;
    }
};

struct ProbeStats {
    uint64_t replies{}, timeouts{};
    double smoothed_rtt_ms{}, previous_rtt_ms{}, jitter_ms{};

    void Reply(Clock::duration round_trip) {
        const double rtt = std::chrono::duration<double, std::milli>(round_trip).count();
        if (replies) {
            const double difference = rtt >= previous_rtt_ms ? rtt - previous_rtt_ms : previous_rtt_ms - rtt;
            jitter_ms += (difference - jitter_ms) / 16.0;
            smoothed_rtt_ms += (rtt - smoothed_rtt_ms) / 8.0;
        } else {
            smoothed_rtt_ms = rtt;
        }
        previous_rtt_ms = rtt;
        ++replies;
    }

    void Report(const char* route, const char* scope) const {
        const auto total = replies + timeouts;
        const double loss_pct = total ? 100.0 * static_cast<double>(timeouts) / static_cast<double>(total) : -1.0;
        std::printf("JRE_ROUTE quality route=%s scope=%s rtt_ms=%.2f jitter_ms=%.2f probe_loss_pct=%.2f replies=%llu timeouts=%llu\n",
                    route, scope, replies ? smoothed_rtt_ms : -1.0, replies > 1 ? jitter_ms : -1.0, loss_pct,
                    static_cast<unsigned long long>(replies), static_cast<unsigned long long>(timeouts));
    }
};

class Route {
    std::array<u8,16> id{}, check{};
    Key peer_key, server_key;
    Window peer_replay, server_replay;
    Endpoint server;
    std::optional<Endpoint> candidate;
    struct PendingPoll { u64 id=0; Clock::time_point sent{}; bool measure=false; };
    std::array<PendingPoll,8> polls{};
    ProbeStats gateway_stats, direct_stats;
    std::array<u8,16> quality_check{};
    Clock::time_point next_quality_check{}, quality_sent{}, next_quality_report{};
    unsigned missed_direct_checks{};
    u64 sequence=0, poll_sequence=0;
    u64 latest_candidate_sequence=0, latest_candidate_poll=0;
    u8 role;
    bool drop_direct_for_test, direct_ready=false, expired=false, send_error=false;
    bool live;
    u8 agreed=0, announced_mode=0;
    unsigned size_reports=0;
    size_t largest=0;
    std::atomic<bool> revoked{false}, published{false};
    Clock::time_point start=Clock::now(), expiry, tick=start, last_candidate{}, direct_deadline{};

    static u64 ReadSequence(std::span<const u8> data) {
        u64 seq=0;
        for(u8 value:data) seq=(seq<<8)|value;
        return seq;
    }

    template<class Send>
    bool SendRecord(Kind kind,std::span<const u8> body,const Endpoint& to,Key& key,Send&& send) {
        if(body.empty() || body.size()>max_payload) return false;
        std::array<u8,header_size+max_payload+tag_size> storage;
        std::span packet(storage.data(),header_size+body.size()+tag_size);
        std::copy_n("JRP1",4,packet.begin());
        std::copy(id.begin(),id.end(),packet.begin()+4);
        packet[20]=role; packet[21]=kind;
        const auto next=++sequence;
        for(unsigned i=0;i<8;++i) packet[22+i]=static_cast<u8>(next>>(56-8*i));
        auto payload=packet.subspan(header_size,body.size());
        std::ranges::copy(body,payload.begin());
        return key.CryptInPlace(true,packet.first(header_size),payload,packet.last(tag_size)) &&
               send(packet,to);
    }

    bool Ready(Clock::time_point now) const {
        return !revoked && candidate && now<expiry && now-last_candidate<(live ? 5s : 1200ms) &&
               (live ? agreed!=0 : (direct_ready || now>=direct_deadline));
    }

    template<class Send>
    void UpdateDirectQuality(Clock::time_point now, Send&& send) {
        if (!live || agreed != 2 || !direct_ready || now < next_quality_check) return;
        if (quality_sent != Clock::time_point{}) {
            ++direct_stats.timeouts;
            ++missed_direct_checks;
            quality_sent = {};
        }
        if (missed_direct_checks >= 3) {
            // Latch relay for this room. The authenticated service combines the
            // peers' advertised modes before either peer changes its send path.
            direct_ready = false;
            std::puts("JRE_ROUTE direct probes stopped responding; requesting relay");
            return;
        }
        next_quality_check = now + 1s;
        std::copy_n(check.begin(), 8, quality_check.begin());
        const u64 id = sequence + 1;
        for (unsigned i = 0; i < 8; ++i)
            quality_check[8 + i] = static_cast<u8>(id >> (56 - 8 * i));
        if (SendRecord(Check, quality_check, *candidate, peer_key, send)) quality_sent = now;
        else ++missed_direct_checks;
    }

    unsigned lobby_slot = 4;

public:
    Route(std::span<const u8> identifier,u8 index,std::vector<u8> direct_key,
          std::vector<u8> service_key,Endpoint udp, unsigned remaining_ms,bool relay,bool session=false,
          unsigned peer_slot=4)
        : server(udp),role(index),drop_direct_for_test(relay),live(session),
          expiry(start+std::chrono::milliseconds(remaining_ms)),lobby_slot(peer_slot) {
        if(identifier.size()!=id.size() || role>1 || !remaining_ms || remaining_ms>90000)
            throw std::runtime_error("invalid gameplay route credential");
        std::copy(identifier.begin(),identifier.end(),id.begin());
        peer_key.Setup(direct_key);
        server_key.Setup(service_key);
        if(BCryptGenRandom(nullptr,check.data(),check.size(),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)
            throw std::runtime_error("gameplay route random initialization failed");
        std::puts("JRE_ROUTE direct attempted");
    }

    // Synthetic, stable identity presented to the original codec and datagram socket.
    Endpoint Peer() const { return Endpoint::IPv4("127.0.0.2",lobby_slot<4?47100+lobby_slot:47001-role); }
    bool HasId(std::span<const u8> value) const noexcept { return std::ranges::equal(id,value); }
    unsigned LocalRole() const noexcept { return role; }
    bool SignalingReady() const { return !revoked && published; }
    void Revoke() { revoked=true; }
    void ObserveDatagram(size_t guest_size,size_t wire_size,u16 source,u16 destination) {
        if(wire_size<=largest || size_reports>=8) return;
        largest=wire_size;
        ++size_reports;
        std::printf("JRE_ROUTE datagram payload=%zu framed=%zu encrypted=%zu src_vport=%u dst_vport=%u\n",
                    guest_size,wire_size,wire_size+header_size+tag_size,
                    static_cast<unsigned>(source),static_cast<unsigned>(destination));
    }
    std::optional<Clock::time_point> Deadline() const {
        if(expired || revoked) return std::nullopt;
        return tick;
    }

    template<class Send>
    void Tick(Clock::time_point now,Send&& send) {
        if(now<tick || expired || revoked) return;
        if(now>=expiry) {
            expired=true;
            published=false;
            std::puts("JRE_ROUTE allocation expired");
            return;
        }
        tick=now+150ms;
        for (auto& poll : polls) {
            if (poll.id && now - poll.sent >= (live ? 1100ms : 600ms)) {
                if (poll.measure) ++gateway_stats.timeouts;
                poll = {};
            }
        }
        if (Ready(now)) UpdateDirectQuality(now, send);
        if(!candidate) SendRecord(Probe,std::array<u8,16>{},server,server_key,send);
        std::array<u8,15> poll{};
        // The gateway echoes this identifier. Keep the pending-poll ring
        // independent of the encrypted packet sequence shared with gameplay.
        const u64 poll_id=++poll_sequence;
        for(unsigned i=0;i<8;++i) poll[i]=static_cast<u8>(poll_id>>(56-8*i));
        if(candidate) poll[14]=direct_ready ? 2 : now>=direct_deadline ? 1 : 0;
        if(SendRecord(Poll,std::span(poll).first(live ? 15 : 14),server,server_key,send))
            polls[poll_id%polls.size()]={poll_id,now,live && agreed!=0};
        if(candidate && !direct_ready && now<direct_deadline)
            SendRecord(Check,check,*candidate,peer_key,send);
        published=Ready(now);
        if(published) {
            const u8 mode = live ? agreed : direct_ready ? 2 : 1;
            if (announced_mode != mode) {
                announced_mode = mode;
                next_quality_report = now + 5s;
                std::puts(mode == 2 ? "JRE_ROUTE active DIRECT" : "JRE_ROUTE active RELAY");
            } else if (live && now >= next_quality_report) {
                next_quality_report = now + 5s;
                if (mode == 2) direct_stats.Report("DIRECT", "peer_probe");
                else gateway_stats.Report("RELAY", "gateway_probe");
            }
        }
    }

    template<class Send>
    bool Transmit(std::span<const u8> packet,const Endpoint& to,Send&& send) {
        if(!Ready(Clock::now()) || !(to==Peer())) return false;
        const bool sent=(live ? agreed==2 : direct_ready) ? SendRecord(Direct,packet,*candidate,peer_key,send)
                                     : SendRecord(Relay,packet,server,server_key,send);
        if(!sent && !send_error) {
            send_error=true;
            std::puts("JRE_ROUTE datagram send failed");
        }
        return sent;
    }

    template<class Send>
    // The returned payload aliases the socket read buffer and is consumed
    // synchronously before the next socket read.
    std::span<const u8> Receive(std::span<u8> wire,const Endpoint& from,Clock::time_point now,
                                Send&& send) {
        if(revoked || now>=expiry || wire.size()<=header_size+tag_size ||
           wire.size()>header_size+tag_size+max_payload ||
           !std::equal(wire.begin(),wire.begin()+4,"JRP1") ||
           !std::equal(id.begin(),id.end(),wire.begin()+4)) return {};
        const u8 sender=wire[20], kind=wire[21];
        const bool service=sender==2 && from==server &&
            (kind==Challenge || kind==Candidate || kind==Delivery);
        const bool direct=sender==1-role && candidate && from==*candidate && !drop_direct_for_test &&
            (kind==Check || kind==Ack || kind==Direct);
        if(!service && !direct) return {};
        const u64 seq=ReadSequence(wire.subspan(22,8));
        auto plain=wire.subspan(header_size,wire.size()-header_size-tag_size);
        auto& key=service ? server_key : peer_key;
        auto& replay=service ? server_replay : peer_replay;
        if(!key.CryptInPlace(false,wire.first(header_size),plain,wire.last(tag_size)) ||
           !replay.Accept(seq)) return {};
        if(kind==Challenge && plain.size()==16)
            SendRecord(Confirm,plain,server,server_key,send);
        else if(kind==Candidate && plain.size()==(live ? 15 : 14)) {
            const u64 poll_id=ReadSequence(std::span(plain).first(8));
            auto& poll=polls[poll_id%polls.size()];
            if(!poll_id || poll.id!=poll_id || now-poll.sent>=(live ? 1100ms : 600ms)) return {};
            if (poll.measure) gateway_stats.Reply(now - poll.sent);
            poll = {};
            // UDP can reorder both pending polls and their responses. Keep
            // measuring their RTT without reapplying an older route decision.
            if (seq <= latest_candidate_sequence || poll_id <= latest_candidate_poll) return {};
            sockaddr_in addr{};
            addr.sin_family=AF_INET;
            std::memcpy(&addr.sin_addr,plain.data()+8,4);
            std::memcpy(&addr.sin_port,plain.data()+12,2);
            auto endpoint=Endpoint::FromSockaddr(reinterpret_cast<sockaddr*>(&addr),sizeof(addr));
            if(candidate && !(*candidate==endpoint)) return {};
            latest_candidate_sequence = seq;
            latest_candidate_poll = poll_id;
            if(!candidate) direct_deadline=now+3s;
            candidate=endpoint;
            last_candidate=now;
            if(live) {
                agreed=plain[14]<=2 ? plain[14] : 0;
                if(agreed) expiry=now+90s;
                if (agreed != 2) {
                    quality_sent = {};
                    missed_direct_checks = 0;
                }
            }
        } else if(kind==Check && plain.size()==16 && now-last_candidate<(live ? 5s : 1200ms))
            SendRecord(Ack,plain,from,peer_key,send);
        else if(kind==Ack) {
            if (quality_sent != Clock::time_point{} && now-quality_sent<1s &&
                std::ranges::equal(plain, quality_check)) {
                direct_stats.Reply(now - quality_sent);
                quality_sent = {};
                missed_direct_checks = 0;
            } else if(now<direct_deadline && std::ranges::equal(plain,check)) {
                direct_ready=true;
            }
        }
        else if((kind==Direct || kind==Delivery) && Ready(now))
            return plain;
        return {};
    }
};

// Installed only by the isolated route probe, before Transport::Create.
inline std::atomic<std::shared_ptr<Route>> route;
inline bool native_battle=false;
inline bool force_relay=false;
inline std::mutex binding_mutex;
inline std::string peer_name;
inline const void* owner=nullptr;
struct LobbyPeer {
    std::string name;
    std::shared_ptr<Route> connection;
};
using LobbyPeers=std::array<LobbyPeer,4>;
inline std::atomic<std::shared_ptr<const LobbyPeers>> lobby_peers;

inline void ReplaceLobbyPeers(std::shared_ptr<const LobbyPeers> replacement) {
    if(const auto prior=lobby_peers.exchange(replacement)){
        for(unsigned i=0;i<prior->size();++i){
            const auto& peer=(*prior)[i].connection;
            if(peer && (!replacement || peer!=(*replacement)[i].connection))peer->Revoke();
        }
    }
}

inline void BindRoute(const void* client,std::string peer,std::shared_ptr<Route> replacement) {
    std::scoped_lock lock(binding_mutex);
    if(!replacement && owner!=client) return;
    ReplaceLobbyPeers(nullptr);
    if(auto previous=route.exchange(std::move(replacement))) previous->Revoke();
    owner=route.load() ? client : nullptr;
    peer_name=std::move(peer);
}

inline void BindLobbyPeers(const void* client,std::shared_ptr<const LobbyPeers> replacement) {
    std::scoped_lock lock(binding_mutex);
    if(auto previous=route.exchange(nullptr))previous->Revoke();
    ReplaceLobbyPeers(std::move(replacement));
    owner=client;
    peer_name.clear();
}

inline std::shared_ptr<Route> PeerRoute(std::string_view name) {
    if(const auto peers=lobby_peers.load())
        for(const auto& peer:*peers)
            if(peer.connection && peer.name==name)return peer.connection;
    std::scoped_lock lock(binding_mutex);
    return peer_name==name ? route.load() : nullptr;
}

inline std::shared_ptr<Route> PeerRoute(const Endpoint& endpoint) {
    if(const auto peers=lobby_peers.load())
        for(const auto& peer:*peers)
            if(peer.connection && peer.connection->Peer()==endpoint)return peer.connection;
    return route.load();
}

inline std::shared_ptr<Route> WireRoute(std::span<const u8> wire) {
    if(const auto peers=lobby_peers.load()){
        if(wire.size()<20)return {};
        for(const auto& peer:*peers)
            if(peer.connection && peer.connection->HasId(wire.subspan(4,16)))return peer.connection;
        return {};
    }
    return route.load();
}
}
