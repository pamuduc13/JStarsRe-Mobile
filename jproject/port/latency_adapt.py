"""Instrumentation over pinned network, SDL, and pad sources."""
from pathlib import Path


def after(anchor, code):
    return anchor, anchor + "\n    " + code


LATENCY_EDITS = {
    "src/core/libraries/net/net.cpp": [
        after("const s32 r = sceNetRecvfromImpl(s, buf, len, flags, addr, paddrlen);",
              'JStarsLatency::Record("guest_recv", s, r, flags);'),
        after("const s32 r = sceNetSendtoImpl(s, buf, len, flags, addr, addrlen);",
              'JStarsLatency::Record("guest_send", s, r, flags);'),
    ],
    "src/core/net/guest_net.cpp": [
        after("NetResult SocketSelect(std::span<SelectEntry> entries, s64 timeout_us) {",
              'JStarsLatency::Wait trace{"select_wait", static_cast<int64_t>(entries.size()), timeout_us};'),
        after("NetResult EpollWait(s32 eid, std::span<GuestEpollEvent> out, s64 timeout_us) {",
              'JStarsLatency::Wait trace{"epoll_wait", eid, timeout_us};'),
        (
            "const auto deadline = SocketDeadline(s->rcv_timeout_us);\n"
            "    auto* bytes = static_cast<u8*>(buf);\n"
            "    const bool loop = blocking && waitall && !peek && s->p2p_stream != nullptr;",
            """const auto timeout = s->rcv_timeout_us.load();
    JStarsLatency::Wait trace{"p2p_recv_wait", id, blocking ? (timeout > 0 ? timeout : -1) : 0};
    const auto deadline = SocketDeadline(s->rcv_timeout_us);
    auto* bytes = static_cast<u8*>(buf);
    const bool loop = blocking && waitall && !peek && s->p2p_stream != nullptr;""",
        ),
    ],
    "src/core/net/p2p_transport.cpp": [
        after("u16 src_vport;", "    int64_t received_us;"),
        after("const std::span<u8> wire(receive_buffer_.data(), static_cast<size_t>(r.value));",
              '        JStarsLatency::Record("udp_receive", 0, r.value);'),
        (
            "binding.queue.push_back({std::move(decoded.payload), from, decoded.src_vport});",
            """binding.queue.push_back({std::move(decoded.payload), from, decoded.src_vport,
                             JStarsLatency::Stamp()});
    JStarsLatency::Record("datagram_enqueue", binding.vport, binding.queue.size(), binding.bytes);""",
        ),
        after("if (!peek) {\n        binding_->bytes -= packet.payload.size();",
              """    if (packet.received_us)
            JStarsLatency::Record("datagram_dequeue", binding_->vport,
                                  JStarsLatency::Now() - packet.received_us, binding_->queue.size());"""),
        after("const Error e = transport_->SendPacket(packet, *to);",
              'JStarsLatency::Record("datagram_send", binding_->vport, data.size(), static_cast<int>(e));'),
    ],
    "src/core/net/p2p_tcp.cpp": [
        after("void TcpConnection::SampleRtt(Clock::duration rtt) {",
              """JStarsLatency::Record("tcp_ack_rtt", 0,
                         std::chrono::duration_cast<std::chrono::microseconds>(rtt).count());"""),
    ],
    "src/core/libraries/np/signaling_handler.cpp": [
        after("transport.probe_rtt_samples[idx] = rtt_us;",
              '        JStarsLatency::Record("echo_rtt", 0, rtt_us);'),
    ],
    "src/sdl_window.cpp": [
        after("if (controllers.GetGamepadIndexFromJoystickId(event->gdevice.which)>=4) return;",
              """if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
        event->type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
        event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        if (const auto handled = JStarsLatency::Stamp()) {
            const auto sdl_now = SDL_GetTicksNS();
            const auto sdl_event = event->common.timestamp;
            const auto age_us = sdl_event && sdl_event <= sdl_now ? (sdl_now - sdl_event) / 1000 : 0;
            const auto player = controllers.GetGamepadIndexFromJoystickId(event->gdevice.which);
            if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
                JStarsLatency::Record("sdl_axis", player, event->gaxis.axis, event->gaxis.value,
                                      handled - static_cast<int64_t>(age_us));
                JStarsLatency::Record("sdl_axis_dispatch", player,
                    sdl_event && sdl_event <= sdl_now ? static_cast<int64_t>(age_us) : -1,
                    event->gaxis.axis, handled);
            } else {
            JStarsLatency::Record("sdl_button", player,
                                  event->gbutton.button, event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN,
                                  handled - static_cast<int64_t>(age_us));
            JStarsLatency::Record("sdl_button_dispatch", player,
                sdl_event && sdl_event <= sdl_now ? static_cast<int64_t>(age_us) : -1,
                event->gbutton.button, handled);
            }
        }
    }"""),
    ],
    "src/core/libraries/pad/pad.cpp": [
        ("return ProcessStates(pData, states.data(), ret_num);",
         """const int result = ProcessStates(pData, states.data(), ret_num);
    if (result > 0) {
        int local_player = -1;
        if (JStarsLatency::route_pad_buttons) {
            auto& controllers = *Common::Singleton<GameControllers>::Instance();
            if (&controller == controllers[0]) local_player = 0;
            if (&controller == controllers[1]) local_player = 1;
        }
        for (int i = 0; i < result; ++i) {
            auto buttons = static_cast<uint32_t>(pData[i].buttons);
            if (handle == 1 && JStarsLatency::training_step_owns_dpad_right.load()) {
                buttons &= ~0x20u;
                pData[i].buttons = static_cast<decltype(pData[i].buttons)>(buttons);
            }
            if (JStarsLatency::route_pad_buttons) {
                buttons = JStarsLatency::route_pad_buttons(handle, local_player, buttons);
                pData[i].buttons = static_cast<decltype(pData[i].buttons)>(buttons);
            }
            JStarsLatency::Record("pad_delivery", handle, buttons);
        }
    }
    return result;"""),
    ],
}


def instrument(source, text):
    if source not in LATENCY_EDITS:
        return text
    for before, replacement in LATENCY_EDITS[source]:
        if text.count(before) != 1:
            raise RuntimeError(f"Latency trace anchor changed in {source}: {before}")
        text = text.replace(before, replacement)
    header = Path(__file__).with_name("latency_trace.hpp").as_posix()
    return f'#include "{header}"\n' + text
