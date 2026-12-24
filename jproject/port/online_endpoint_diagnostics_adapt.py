"""Bounded endpoint registration diagnostics; no packet or connection policy edits."""
from pathlib import Path


def adapt_endpoint_diagnostics(relative, text):
    name=Path(relative).name
    if name not in ('np_signaling_transport.cpp','signaling_handler.cpp'):
        return text
    header=Path(__file__).with_name('online_endpoint_diagnostics.hpp').resolve().as_posix()
    text='#include "'+header+'"\n'+text
    if name=='np_signaling_transport.cpp':
        before='''void SetMmServerEndpoint(u32 addr, u16 udp_port) {
    g_mm_server_addr = addr;'''
        after='''void SetMmServerEndpoint(u32 addr, u16 udp_port) {
    JStarsEndpointDiagnostics::RegistrationChanged();
    g_mm_server_addr = addr;'''
        assert text.count(before)==1,'Pinned endpoint registration anchor changed'
        return text.replace(before,after)
    before='''    const int rc =
        NpSignaling::Transport::SignalingSendTo(&ping, sizeof(ping), server_addr, server_udp);
    LOG_DEBUG'''
    after='''    const int rc =
        NpSignaling::Transport::SignalingSendTo(&ping, sizeof(ping), server_addr, server_udp);
    const auto publication=JStarsEndpointDiagnostics::Publication(OnlineIdString(online_id),rc>=0);
    if(publication.emit) LOG_INFO(Lib_NpSignaling,
        "JSTARS_NETWORK_STUN_PUBLICATION generation={} bound_port={} server_port={} sent={} result={}",
        publication.generation,NpSignaling::Transport::ConfiguredPort(),Net::sceNetNtohs(server_udp),rc>=0,rc);
    LOG_DEBUG'''
    assert text.count(before)==1,'Pinned STUN publication anchor changed'
    text=text.replace(before,after)
    before='''    auto* netinfo = Common::Singleton<NetUtil::NetUtilInternal>::Instance();
    netinfo->SetExternalIp(echo.ext_ip);'''
    after='''    const auto observed=JStarsEndpointDiagnostics::Echo(echo.ext_ip,echo.ext_port);
    if(observed.emit) LOG_INFO(Lib_NpSignaling,
        "JSTARS_NETWORK_STUN_ECHO generation={} bound_port={} external_port={} changed={}",
        observed.generation,NpSignaling::Transport::ConfiguredPort(),Net::sceNetNtohs(echo.ext_port),observed.changed);
    auto* netinfo = Common::Singleton<NetUtil::NetUtilInternal>::Instance();
    netinfo->SetExternalIp(echo.ext_ip);'''
    assert text.count(before)==1,'Pinned STUN echo anchor changed'
    return text.replace(before,after)
