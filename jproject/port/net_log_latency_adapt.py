"""Avoid repeated peer-address formatting on the native datagram hot path."""


def adapt_net_log(text):
    before = '''struct Traffic {
    u64 sent_bytes = 0;'''
    after = '''struct LoggedPeer {
    u32 address;
    u16 port;
    u16 vport;
    bool sent;
    bool operator==(const LoggedPeer&) const = default;
};

struct Traffic {
    u64 sent_bytes = 0;'''
    assert text.count(before) == 1, 'Pinned native traffic record changed'
    text = text.replace(before, after)
    before = '    std::set<std::string> peers;'
    after = '''    // Keep the original per-socket, per-direction sixteen-peer cap. Known
    // peers require only numeric comparison; formatting is first-use only.
    std::array<LoggedPeer, 16> peers{};
    size_t peer_count = 0;'''
    assert text.count(before) == 1, 'Pinned native peer record changed'
    text = text.replace(before, after)
    before = '''    constexpr size_t MaxPeers = 16;
    const std::string text = FormatSockaddr(addr, len);
    {
        std::scoped_lock lock{g_traffic_mutex};
        auto& peers = g_traffic[s].peers;
        if (peers.size() >= MaxPeers || !peers.insert((sent ? "> " : "< ") + text).second) {
            return;
        }
    }
    LOG_INFO'''
    after = '''    const LoggedPeer peer{in.sin_addr, in.sin_port, in.sin_vport, sent};
    {
        std::scoped_lock lock{g_traffic_mutex};
        auto& traffic = g_traffic[s];
        const auto end = traffic.peers.begin() + traffic.peer_count;
        if (traffic.peer_count >= traffic.peers.size() ||
            std::find(traffic.peers.begin(), end, peer) != end) {
            return;
        }
        traffic.peers[traffic.peer_count++] = peer;
    }
    const std::string text = FormatSockaddr(addr, len);
    LOG_INFO'''
    assert text.count(before) == 1, 'Pinned native first-peer formatter changed'
    return text.replace(before, after)
