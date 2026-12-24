"""Add bounded entry tracing to verified guest-facing networking functions."""
import hashlib
import re
from pathlib import Path
from latency_adapt import instrument

SOURCES = {
    'core/libraries/np/np_manager.cpp': (
        'sceNpGetState', 'sceNpGetNpId', 'sceNpGetOnlineId', 'sceNpCheckCallback',
        'sceNpRegisterStateCallback', 'sceNpCheckPlus', 'sceNpCheckNpAvailability',
        'sceNpSetNpTitleId', 'sceNpPollAsync',
    ),
    'core/libraries/np/np_matching2/np_matching2.cpp': (
        'sceNpMatching2Initialize', 'sceNpMatching2CreateContext', 'sceNpMatching2ContextStart',
        'sceNpMatching2RegisterContextCallback', 'sceNpMatching2RegisterRoomEventCallback',
        'sceNpMatching2GetServerId', 'sceNpMatching2GetWorldInfoList', 'sceNpMatching2SearchRoom',
        'sceNpMatching2CreateJoinRoom', 'sceNpMatching2JoinRoom', 'sceNpMatching2LeaveRoom',
        'sceNpMatching2SetRoomDataExternal', 'sceNpMatching2ContextStop',
    ),
    'core/libraries/np/np_signaling/np_signaling.cpp': (
        'sceNpSignalingInitialize', 'sceNpSignalingCreateContext',
        'sceNpSignalingGetConnectionStatus', 'sceNpSignalingActivateConnection',
    ),
    'core/libraries/network/netctl.cpp': (
        'sceNetCtlInit', 'sceNetCtlGetState', 'sceNetCtlGetInfo', 'sceNetCtlGetNatInfo',
    ),
    'core/libraries/net/net.cpp': (
        'sceNetInit', 'sceNetSocket', 'sceNetBind', 'sceNetSendto', 'sceNetRecvfrom',
    ),
}

SESSION_ADAPTERS = {
    'src/core/libraries/np/np_signaling/np_signaling_transport.cpp': (),
    'src/core/libraries/np/np_handler/np_handler_friends.cpp': (
        ('void NpHandler::OnLoginResult(s32 user_id, const ShadNet::LoginResult& res) {',
         '''void NpHandler::OnLoginResult(s32 user_id, const ShadNet::LoginResult& res) {
    if (JStarsOnline::public_service && res.error != ShadNet::ErrorType::NoError) {
        const char* detail = "Public shadNet rejected sign-in.";
        switch (res.error) {
        case ShadNet::ErrorType::LoginInvalidUsername:
        case ShadNet::ErrorType::LoginInvalidPassword:
            detail = "Public shadNet rejected the Online ID or password.";
            break;
        case ShadNet::ErrorType::LoginInvalidToken:
            detail = "Public shadNet rejected the validation token.";
            break;
        case ShadNet::ErrorType::LoginAlreadyLoggedIn:
            detail = "This shadNet account is already signed in on another client.";
            break;
        default:
            break;
        }
        ImGui::ShadNetNotify::Push(ImGui::ShadNetNotify::Kind::Info, detail);
    }'''),
    ),
    'src/shadnet/client.cpp': (
        ('#include "client.h"', '#include "shadnet/client.h"'),
        ('std::string ShadNetClient::BuildVersionString() {',
         '''std::string ShadNetClient::BuildVersionString() {
    if (JStarsOnline::public_service)
        return "J-Project RE+ public preview (shadPS4 " JSTARS_CORE_REV ")";'''),
        ('void ShadNetClient::DoDisconnect() {', '''void ShadNetClient::DoDisconnect() {
    if (JStarsGameplay::native_battle) JStarsGameplay::BindRoute(this, {}, nullptr);'''),
        ('    switch (type) {', '''    if (JStarsGameplay::native_battle && type == PacketType::Notification && cmd_raw == 0x7F01) {
        JStarsGameplay::SessionTicket(this, payload);
        return;
    }
    switch (type) {'''),
    ),
    'src/core/libraries/np/np_matching2/np_matching2_mm.cpp': (
        ('''    return MmSubmitRequest(ctx_id, req_id, ORBIS_NP_MATCHING2_REQUEST_EVENT_CREATE_JOIN_ROOM,
                           MmCommand::CreateRoom, MakeProtoPayload(req));''',
         '''    if (JStarsOnline::local_duel && req.internal_bin_attrs().empty() &&
        req.internal_bin_attr_count() == 0 && req.external_search_int_attrs_size() == 8 &&
        req.external_search_bin_attrs_size() == 1 && req.external_bin_attrs_size() == 1) {
        auto* marker = req.add_internal_bin_attrs();
        marker->set_attr_id(ORBIS_NP_MATCHING2_ROOM_BIN_ATTR_INTERNAL_2_ID);
        marker->set_data(JStarsOnline::FriendlyDuelMarker.data(),
                         JStarsOnline::FriendlyDuelMarker.size());
        req.set_internal_bin_attr_count(req.internal_bin_attrs_size());
        for (auto& attr : *req.mutable_external_search_int_attrs()) {
            if (attr.attr_id() == ORBIS_NP_MATCHING2_ROOM_SEARCHABLE_INT_ATTR_EXTERNAL_4_ID &&
                attr.attr_value() == 0) {
                attr.set_attr_value(1);
            }
        }
        std::fputs("JSTARS_ONLINE_FORMAT advertised=1v1\\n", stderr);
    }
    return MmSubmitRequest(ctx_id, req_id, ORBIS_NP_MATCHING2_REQUEST_EVENT_CREATE_JOIN_ROOM,
                           MmCommand::CreateRoom, MakeProtoPayload(req));'''),
        ('    const s32 error_code = (error == ShadNet::ErrorType::NoError) ? 0 : static_cast<s32>(error);',
         '    s32 error_code = (error == ShadNet::ErrorType::NoError) ? 0 : static_cast<s32>(error);'),
        ('''    const RequestCallbackInfo request_cb = ConsumeRequestCallback(ctx);
    if (IsMatching2BackendDisabled()''',
         '''    const RequestCallbackInfo request_cb = ConsumeRequestCallback(ctx);
    if (JStarsOnline::friendly_formats &&
        (cmd == MmCommand::CreateRoom || cmd == MmCommand::JoinRoom ||
         cmd == MmCommand::LeaveRoom || cmd == MmCommand::ContextStop)) {
        JStarsOnline::duel_room_confirmed.store(false);
        JStarsOnline::native_room_confirmed.store(true);
        JStarsOnline::ResetLobbyIdentity();
    }
    if (IsMatching2BackendDisabled()'''),
        ('''                request_data = pr.a_variant
                                   ? BuildCreateJoinRoomPayloadA(*ctx, payload, reply.details())
                                   : BuildCreateJoinRoomPayload(*ctx, payload, reply.details());''',
         '''                if (JStarsOnline::friendly_formats && !pr.a_variant) {
                    unsigned markers = 0;
                    std::optional<std::span<const uint8_t>> marker;
                    for (const auto& attr : reply.details().room_data().bin_attrs_internal()) {
                        if (attr.attr_id() != ORBIS_NP_MATCHING2_ROOM_BIN_ATTR_INTERNAL_2_ID)
                            continue;
                        ++markers;
                        const auto& data = attr.data();
                        marker = std::span(
                            reinterpret_cast<const uint8_t*>(data.data()), data.size());
                    }
                    const auto selection = JStarsOnline::RequestedFormat();
                    const bool matches = markers <= 1 &&
                        JStarsOnline::FriendlyRoomMatches(selection, marker);
                    std::fprintf(stderr, "JSTARS_ONLINE_FORMAT event=%u markers=%u matches=%d\\n",
                                 static_cast<unsigned>(pr.req_event), markers, matches);
                    if (matches) {
                        JStarsOnline::duel_room_confirmed.store(selection==JStarsOnline::FriendlyFormat::Duel);
                        JStarsOnline::native_room_confirmed.store(selection==JStarsOnline::FriendlyFormat::Default);
                    } else {
                        // The server has already admitted this client. Leave without
                        // publishing a room or consuming another guest callback.
                        std::shared_ptr<ShadNet::ShadNetClient> client;
                        {
                            std::lock_guard lock(g_mm.mutex);
                            client = g_mm.client;
                        }
                        const auto room_id = reply.details().room_data().room_id();
                        if (client && client->IsAuthenticated() && room_id != 0) {
                            shadnet::LeaveRoomRequest leave;
                            leave.set_room_id(room_id);
                            leave.set_req_id(pr.req_id);
                            client->SubmitRequest(ShadNet::CommandType::LeaveRoom,
                                                  MakeProtoPayload(leave));
                        }
                        error_code = ORBIS_NP_MATCHING2_ERROR_ROOM_NOT_FOUND;
                    }
                }
                if (error_code == 0) request_data = pr.a_variant
                                   ? BuildCreateJoinRoomPayloadA(*ctx, payload, reply.details())
                                   : BuildCreateJoinRoomPayload(*ctx, payload, reply.details());'''),
        ('''    return MmSubmitRequest(ctx_id, req_id,
                           a_variant ? ORBIS_NP_MATCHING2_REQUEST_EVENT_SEARCH_ROOM_A''',
         '''    if (JStarsOnline::friendly_formats && !a_variant && JStarsOnline::RequestedFormat()!=JStarsOnline::FriendlyFormat::Default) {
        constexpr auto format_id = ORBIS_NP_MATCHING2_ROOM_SEARCHABLE_INT_ATTR_EXTERNAL_4_ID;
        bool requests_format = false;
        for (const auto id : req.attr_ids()) requests_format |= id == format_id;
        bool filters_format = false;
        for (auto& filter : *req.mutable_int_filters()) if(filter.attr_id() == format_id) {
            filter.set_op(1);filter.set_attr_value(JStarsOnline::local_duel ? 1 : 0);filters_format=true;
        }
        if (requests_format && !filters_format && req.int_filters_size() < 8) {
            auto* format = req.add_int_filters();
            format->set_op(1); // Native equality operator at guest RVA 0x2C182B.
            format->set_attr_id(format_id);
            format->set_attr_value(JStarsOnline::local_duel ? 1 : 0);
            std::fprintf(stderr, "JSTARS_ONLINE_FORMAT search=%s\\n",
                         JStarsOnline::local_duel ? "1v1" : "2v2 Tag");
        }
    }
    return MmSubmitRequest(ctx_id, req_id,
                           a_variant ? ORBIS_NP_MATCHING2_REQUEST_EVENT_SEARCH_ROOM_A'''),
        ('''    return MmSubmitRequest(ctx_id, req_id, ORBIS_NP_MATCHING2_REQUEST_EVENT_SET_ROOM_DATA_EXTERNAL,
                           MmCommand::SetRoomDataExternal, MakeProtoPayload(req));''',
         '''    if (JStarsOnline::duel_room_confirmed.load()) {
        for (auto& attr : *req.mutable_search_int_attrs()) {
            if (attr.attr_id() == ORBIS_NP_MATCHING2_ROOM_SEARCHABLE_INT_ATTR_EXTERNAL_4_ID &&
                attr.attr_value() == 0) {
                attr.set_attr_value(1);
            }
        }
    }
    return MmSubmitRequest(ctx_id, req_id, ORBIS_NP_MATCHING2_REQUEST_EVENT_SET_ROOM_DATA_EXTERNAL,
                           MmCommand::SetRoomDataExternal, MakeProtoPayload(req));'''),
        ('    shadnet::RequestSignalingInfosRequest req;', '''    if (JStarsGameplay::native_battle)
        return JStarsGameplay::ResolvePeer(*client, target_online_id, out_addr, out_port);
    shadnet::RequestSignalingInfosRequest req;'''),
        ('    NpSignaling::Transport::SetMmServerEndpoint(server_addr, server_udp_port);',
         '''    NpSignaling::Transport::SetMmServerEndpoint(JStarsGameplay::native_battle ? 0 : server_addr,
                                                 JStarsGameplay::native_battle ? 0 : server_udp_port);'''),
    ),
    'src/core/libraries/np/signaling_handler.cpp': (
        ('    pkt.mapped_addr = netinfo->GetExternalIp();',
         '''    pkt.mapped_addr = JStarsGameplay::lobby_peers.load() ? 0 : netinfo->GetExternalIp();'''),
        ('    if (member.addr != 0 && member.port != 0) {',
         '    if (!JStarsGameplay::native_battle && member.addr != 0 && member.port != 0) {'),
        ('''            if (transport.status == NpSignaling::ORBIS_NP_SIGNALING_CONN_STATUS_ACTIVE ||
                transport.state == NpSignaling::ConnState::Inactive) {''',
         '''            if (JStarsGameplay::native_battle &&
                transport.status == NpSignaling::ORBIS_NP_SIGNALING_CONN_STATUS_ACTIVE) {
                sockaddr_in address{};
                address.sin_family=AF_INET;
                address.sin_addr.s_addr=transport.addr;
                address.sin_port=transport.port;
                const auto endpoint = Core::Net::P2P::Endpoint::FromSockaddr(
                    reinterpret_cast<const sockaddr*>(&address), sizeof(address));
                const auto route = JStarsGameplay::PeerRoute(endpoint);
                if (!route || !route->SignalingReady()) timeout.push_back(transport_id);
            }
            if (transport.status == NpSignaling::ORBIS_NP_SIGNALING_CONN_STATUS_ACTIVE ||
                transport.state == NpSignaling::ConnState::Inactive) {'''),
    ),
}


def adapt_hosted_math(source):
    """Canonicalize CPU-dependent estimates in hosted battle simulation."""
    reciprocal = (Path(__file__).parent / 'rollback_reciprocal.hpp').as_posix()
    route = (Path(__file__).parent / 'gameplay_route.hpp').as_posix()
    allocation = '    void** out_addr = reinterpret_cast<void**>(&base_virtual_addr);'
    reserve = 'aligned_base_size + TrampolineSize,'
    mapping = 'trampoline_vaddr, TrampolineSize,'
    prepare = '                JStarsRollbackWorkerHooks::Prepare(base_virtual_addr,base_size);'
    if any(source.count(anchor) != 1 for anchor in (allocation, reserve, mapping, prepare)):
        raise ValueError('Hosted estimate adapter requires the pinned executable mapping and game setup')
    source = source.replace(allocation, '''    const bool hosted_math = is_executable && JStarsOnlineCompat::enabled && JStarsGameplay::native_battle;
    // Preserve the generic core's original trampoline capacity.
    const size_t mapped_trampolines = TrampolineSize + (hosted_math ? JStarsRollback::Reciprocal::CodeSize : 0);
''' + allocation)
    source = source.replace(reserve, 'aligned_base_size + mapped_trampolines,').replace(
        mapping, 'trampoline_vaddr, mapped_trampolines,')
    return f'#include "{route}"\n#include "{reciprocal}"\n' + source.replace(prepare, '''                if (hosted_math) {
                    JStarsRollback::Reciprocal::Prepare(base_virtual_addr,base_size,
                        reinterpret_cast<void*>(trampoline_vaddr+TrampolineSize));
                }
''' + prepare)


def adapt_online(src, out):
    from online_reentry_adapt import adapt_sig1_api, adapt_handler
    from online_matching_lifecycle_adapt import adapt_matching_api
    from online_endpoint_diagnostics_adapt import adapt_endpoint_diagnostics
    header = (Path(__file__).parent / 'online_trace.hpp').as_posix()
    evidence = {}
    sources = []
    for relative, names in SOURCES.items():
        source = 'src/' + relative
        original = (src / source).read_text(encoding='utf-8')
        result = original
        if relative.endswith('/np_signaling.cpp'):
            result = adapt_sig1_api(result)
        if relative.endswith('/np_matching2.cpp'):
            result = adapt_matching_api(result)
        result = adapt_endpoint_diagnostics(source, result)
        for name in names:
            pattern = r'(\bPS4_SYSV_ABI\s+' + name + r'\s*\([^{};]*?\)\s*\{)'
            result, count = re.subn(pattern, r'\1\n    JSTARS_ONLINE_TRACE_CALL();', result)
            if count != 1:
                raise RuntimeError(f'Pinned trace anchor {name} in {source} matched {count} times')
        result = f'#include "{header}"\n' + instrument(source, result)
        filename = Path(relative).name
        dest = out / filename
        if not dest.exists() or dest.read_text(encoding='utf-8') != result:
            dest.write_text(result, encoding='utf-8')
        evidence[filename] = {
            'source': source,
            'original_sha256': hashlib.sha256(original.encode()).hexdigest(),
            'adapted_sha256': hashlib.sha256(result.encode()).hexdigest(),
            'traced_apis': names,
        }
        sources.append(f'"{source}"')
    source = 'src/core/net/p2p_transport.cpp'
    original = (src / source).read_text(encoding='utf-8')
    anchor = 'const TransportConfig& config, Error* error) {'
    if original.count(anchor) != 1:
        raise RuntimeError(f'Pinned transport creation anchor changed in {source}')
    guard = '''if (JStarsOnline::control_plane_only) {
        *error = Error::NetDown;
        return nullptr;
    }'''
    route_header = (Path(__file__).parent / 'gameplay_route.hpp').as_posix()
    result = f'#include "{header}"\n#include "{route_header}"\n'
    result += original.replace(anchor, anchor + '\n    ' + guard)
    route_send = '''auto route_send = [&](std::span<const u8> data, const Endpoint& to) {
            return Host::SendTo(socket_, data.data(), data.size(), 0, to.Sockaddr(), to.Length()).error ==
                   Error::Ok;
        };'''
    hooks = {
        '''        std::scoped_lock lock{mutex_};
        sleeping_until_ = Clock::time_point::min();
        const auto now = Clock::now();
        for (int i = 0; i < 1024; ++i) { // don't starve timers''': (
            '''        std::unique_lock lock{mutex_};
        sleeping_until_ = Clock::time_point::min();
        const auto now = Clock::now();
        ''' + route_send +
            '\n        if (const auto route = JStarsGameplay::route.load()) route->Tick(now, route_send);\n'
            '        if (const auto peers = JStarsGameplay::lobby_peers.load())\n'
            '            for (const auto& peer : *peers) if(peer.connection) peer.connection->Tick(now, route_send);\n'
            '''        for (int i = 0; i < 64 && !stop_.load(); ++i) {
            // Give guest senders and receivers a chance to take the mutex
            // during a UDP burst. This thread remains the sole socket reader.
            lock.unlock();'''),
        '''            if (r.error != Error::Ok) {
                break;
            }
            HandlePacket''': (
            '''            const auto latency_received = JStarsLatency::Stamp();
            lock.lock();
            if (latency_received && r.error == Error::Ok)
                JStarsLatency::Record("udp_transport_lock", 0,
                    JStarsLatency::Now() - latency_received, r.value);
            if (r.error != Error::Ok) {
                break;
            }
            HandlePacket'''),
        '''            HandlePacket({receive_buffer_.data(), static_cast<size_t>(r.value)},
                         Endpoint::FromSockaddr(reinterpret_cast<sockaddr*>(&from), from_len), now);''': (
            '''            const auto endpoint = Endpoint::FromSockaddr(reinterpret_cast<sockaddr*>(&from), from_len);
            const std::span<u8> wire(receive_buffer_.data(), static_cast<size_t>(r.value));
            if (const auto route = JStarsGameplay::WireRoute(wire)) {
                auto data = route->Receive(wire, endpoint, Clock::now(), route_send);
                if (!data.empty()) HandlePacket(data, route->Peer(), Clock::now());
            } else if (!JStarsGameplay::native_battle) {
                HandlePacket(wire, endpoint, Clock::now());
            }'''),
        '    std::optional<Clock::time_point> earliest;': (
            '    const auto route = JStarsGameplay::route.load();\n'
            '    auto earliest = route ? route->Deadline() : std::nullopt;\n'
            '    if (const auto peers = JStarsGameplay::lobby_peers.load())\n'
            '        for (const auto& peer : *peers) if (peer.connection) {\n'
            '            const auto wake = peer.connection->Deadline();\n'
            '            if (wake && (!earliest || *wake < *earliest)) earliest = wake;\n'
            '        }\n'
            '    if (JStarsGameplay::native_battle && !earliest) earliest = Clock::now() + std::chrono::milliseconds(150);'),
        'Error Transport::SendPacket(std::span<const u8> packet, const Endpoint& to) {': (
            'Error Transport::SendPacket(std::span<const u8> packet, const Endpoint& to) {\n'
            '    if (const auto route = JStarsGameplay::PeerRoute(to)) {\n        ' + route_send +
            '\n        return route->Transmit(packet, to, route_send) ? Error::Ok : Error::NetDown;\n'
            '    }\n    if (JStarsGameplay::native_battle) return Error::NetDown;'),
        '    const Error e = transport_->SendPacket(packet, *to);': (
            '    if (const auto route = JStarsGameplay::PeerRoute(*to)) {\n'
            '        route->ObserveDatagram(data.size(), packet.size(), binding_->vport, to_vport);\n'
            '        if (packet.size() > JStarsGameplay::max_payload) return {0, Error::MsgSize};\n'
            '    }\n'
            '    const Error e = transport_->SendPacket(packet, *to);'),
    }
    for before, after in hooks.items():
        if result.count(before) != 1:
            raise RuntimeError(f'Pinned route anchor changed in {source}')
        result = result.replace(before, after)
    result = result.replace('        RunTimers(now);', '        RunTimers(Clock::now());', 1)
    result = instrument(source, result)
    dest = out / Path(source).name
    if not dest.exists() or dest.read_text(encoding='utf-8') != result:
        dest.write_text(result, encoding='utf-8')
    evidence[dest.name] = {
        'source': source,
        'original_sha256': hashlib.sha256(original.encode()).hexdigest(),
        'adapted_sha256': hashlib.sha256(result.encode()).hexdigest(),
        'control_plane_only_guard': True,
    }
    sources.append(f'"{source}"')
    for relative, edits in SESSION_ADAPTERS.items():
        original = (src / relative).read_text(encoding='utf-8')
        result = original
        for before, after in edits:
            expected = 2 if 'BuildCreateJoinRoomPayloadA(*ctx, payload, reply.details())' in before else 1
            if before.strip() == 'pkt.mapped_addr = netinfo->GetExternalIp();':
                expected = 3
            if result.count(before) != expected:
                raise RuntimeError(f'Pinned native session anchor changed in {relative}')
            result = result.replace(before, after)
        session_header = (Path(__file__).parent / 'gameplay_session.hpp').as_posix()
        if relative.endswith('/signaling_handler.cpp'):
            result = adapt_handler(result)
        result = adapt_endpoint_diagnostics(relative, result)
        if relative.endswith('/np_matching2_mm.cpp'):
            from online_compat_adapt import adapt_compatibility
            from online_matching_lifecycle_adapt import adapt_room_closure
            result=adapt_room_closure(result)
            result=adapt_compatibility(result,Path(__file__).with_name('online_compatibility.hpp').resolve().as_posix())
        includes = f'#include "{header}"\n#include "{session_header}"\n'
        if relative.endswith('/np_matching2_mm.cpp'):
            includes += f'#include "{Path(__file__).with_name("friendly_match_format.hpp").resolve().as_posix()}"\n'
        result = includes + instrument(relative, result)
        dest = out / Path(relative).name
        if not dest.exists() or dest.read_text(encoding='utf-8') != result:
            dest.write_text(result, encoding='utf-8')
        evidence[dest.name] = {'source': relative,
                               'original_sha256': hashlib.sha256(original.encode()).hexdigest(),
                               'adapted_sha256': hashlib.sha256(result.encode()).hexdigest()}
        sources.append(f'"{relative}"')
    for relative in ('src/core/net/guest_net.cpp', 'src/core/net/p2p_tcp.cpp', 'src/core/libraries/net/net_log.cpp', 'src/core/net/p2p_codec.cpp'):
        original = (src / relative).read_text(encoding='utf-8')
        result = instrument(relative, original)
        if relative=='src/core/libraries/net/net_log.cpp':
            from net_log_latency_adapt import adapt_net_log
            result=adapt_net_log(result)
        if relative=='src/core/net/p2p_codec.cpp':
            from codec_latency_adapt import adapt_codec
            result=adapt_codec(result)
        dest = out / Path(relative).name
        if not dest.exists() or dest.read_text(encoding='utf-8') != result:
            dest.write_text(result, encoding='utf-8')
        evidence[dest.name] = {'source': relative,
                               'original_sha256': hashlib.sha256(original.encode()).hexdigest(),
                               'adapted_sha256': hashlib.sha256(result.encode()).hexdigest()}
        sources.append(f'"{relative}"')
    cmake = 'set(JSTARS_ONLINE_SOURCES\n    ' + '\n    '.join(sources) + '\n)\n'
    dest = out / 'online-sources.cmake'
    if not dest.exists() or dest.read_text(encoding='utf-8') != cmake:
        dest.write_text(cmake, encoding='utf-8')
    return evidence
