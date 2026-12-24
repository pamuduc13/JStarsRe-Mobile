"""Bounded Sig1 teardown repair and connection-attempt diagnostics.

The pinned compatibility tree is never modified. Generate these changes alongside
the other title adapters. No packet sizes, IDs, ports or active room state change.
"""

RETIRE = r'''
void RetireUnusedSig1Transports(const std::vector<s32>& candidates) {
    NpSignaling::SignalingMutexGuard lock;
    auto& state = NpHandler::GetInstance().GetSignalingState();
    unsigned retired = 0;
    for (const s32 transport_id : candidates) {
        auto it = state.peer_transports.find(transport_id);
        if (it == state.peer_transports.end() || HasSig1ConnectionForTransportLocked(transport_id))
            continue;
        // A transport may be shared by Sig1 and Matching2. Retain room members
        // even before their asynchronous peer cache entry has been populated.
        bool room_owner = false;
        const auto& transport = it->second;
        for (u32 id = 1; id <= NpMatching2::ContextManager::kMaxContexts && !room_owner; ++id) {
            auto ctx = NpHandler::GetInstance().GetMatching2ContextManager().Get(
                static_cast<NpMatching2::OrbisNpMatching2ContextId>(id));
            if (!ctx || !ctx->started ||
                !NpSignaling::OnlineIdEqualsString(transport.local_online_id, OnlineIdString(ctx->online_id)))
                continue;
            auto cache = NpHandler::GetInstance().LockMatching2Cache(ctx->ctx_id);
            for (const auto& [room_id, room] : cache->rooms) {
                for (const auto& [member_id, member] : room.members) {
                    if (NpSignaling::OnlineIdEqualsString(transport.online_id, OnlineIdString(member.np_id.handle))) {
                        room_owner = true;
                        break;
                    }
                }
                if (room_owner) break;
            }
        }
        if (room_owner) continue;
        if (transport.state == NpSignaling::ConnState::Established) {
            // Use the native Close packet builder while this old transport's
            // identity/endpoint still exist. No active owner remains.
            NpSignaling::ConnectionInfo closing{};
            closing.transport_id = transport_id;
            SendControlCloseLocked(closing, NpSignaling::ControlReason::Terminate);
        }
        // Sig1 reset used to retain Established state here. A subsequent
        // activation then skipped a fresh Offer/Accept/Check handshake.
        state.peer_transports.erase(it);
        ++retired;
    }
    LOG_INFO(Lib_NpSignaling, "JSTARS_SIG1_RETIRE candidates={} retired={}", candidates.size(), retired);
}
'''


def replace_once(text, old, new):
    assert text.count(old) == 1, old[:100]
    return text.replace(old, new, 1)


def adapt_sig1_api(text):
    # These are polled repeatedly under the signaling mutex during gameplay.
    # Keep per-call values available in Debug while lifecycle events stay Info.
    for message in ('t={} ctxId={} connId={} peer=',
                    'ctxId={} connId={} infoCode={} rc={:#x}'):
        anchor='LOG_INFO(Lib_NpSignaling, "'+message
        assert text.count(anchor)==2, message
        text=text.replace(anchor,anchor.replace('LOG_INFO','LOG_DEBUG'))
    text = replace_once(text, 'namespace Libraries::Np::NpSignaling {',
        'namespace Libraries::Np::SignalingHandler {\n'
        'void RetireUnusedSig1Transports(const std::vector<s32>& candidates);\n}\n\n'
        'namespace Libraries::Np::NpSignaling {')
    text = replace_once(text, '    size_t context_count = 0;',
        '    std::vector<s32> retired_transports;\n    size_t context_count = 0;')
    text = replace_once(text, '        context_count = state.contexts.size();\n        state.ResetSig1Data();',
        '        context_count = state.contexts.size();\n'
        '        for (const auto& [cid, ci] : state.connections)\n'
        '            retired_transports.push_back(ci.transport_id);\n'
        '        state.ResetSig1Data();')
    text = replace_once(text, '    for (size_t i = 0; i < context_count; ++i) {',
        '    SignalingHandler::RetireUnusedSig1Transports(retired_transports);\n'
        '    for (size_t i = 0; i < context_count; ++i) {')
    # Normal DeleteContext already calls TerminateSig1 for each active connection;
    # it marks transports Inactive, so the stale Established reset defect is the
    # direct Terminate path only. Do not alter unrelated context deletion.
    return text


def adapt_handler(text):
    text = '#include <array>\n' + text
    text = replace_once(text, '\nvoid StartMatching2(NpMatching2::ContextObject& ctx) {',
                        '\n' + RETIRE + '\nvoid StartMatching2(NpMatching2::ContextObject& ctx) {')
    # These records occur only on lifecycle changes / bounded connection attempts.
    # Keep periodic STUN, keepalives and game packet data at their native levels.
    messages = [
        'Signaling runtime already started refs=', 'Signaling runtime starting refs=',
        'Signaling runtime ref added refs=', 'Signaling runtime ref released refs=',
        'Signaling activation resolved:',
        'Signaling activation queued:', 'Signaling activation reused:',
        'Signaling activate send:',
    ]
    import re
    for message in messages:
        pattern = r'LOG_DEBUG(\(\s*Lib_NpSignaling,\s*"' + re.escape(message) + r')'
        text, count = re.subn(pattern, r'LOG_INFO\1', text)
        assert count == 1, (message, count)
    text = replace_once(text, '    transport.last_handshake_send_us = NpSignaling::NowUs();',
        '    const bool first_handshake_send = transport.last_handshake_send_us == 0;\n'
        '    transport.last_handshake_send_us = NpSignaling::NowUs();')
    anchor = '''    LOG_DEBUG(
        Lib_NpSignaling, "Signaling handshake send: transport={} kind={} endpoint={:#x}:{} rc={}",
        transport.transport_id, pkt.kind, transport.addr, Net::sceNetNtohs(transport.port), rc);'''
    text = replace_once(text, anchor,
        '    if (first_handshake_send) {\n' + anchor.replace('LOG_DEBUG(', 'LOG_INFO(') +
        '\n    } else {\n' + anchor + '\n    }')
    anchor = '        const s32 transport_id = FindTransportByOnlineIdLocked(from_id);'
    # This exact declaration belongs to HandleHandshakePacket, not Control.
    text = replace_once(text, anchor, anchor + '\n'
        '        // Native transport IDs are 1..0x7fff. At most four RX records\n'
        '        // per ID, regardless of retries or control packets arriving first.\n'
        '        static std::array<unsigned char, 0x8000> first_handshake_rx_counts{};\n'
        '        if (transport_id > 0 && transport_id < int(first_handshake_rx_counts.size()) &&\n'
        '            first_handshake_rx_counts[transport_id] < 4) {\n'
        '            ++first_handshake_rx_counts[transport_id];\n'
        '            LOG_INFO(Lib_NpSignaling, "JSTARS_HANDSHAKE_RX kind={} transport={} source={:#x}:{}",\n'
        '                     unsigned(kind), transport_id, from_addr, Net::sceNetNtohs(from_port));\n'
        '        }')
    return text
