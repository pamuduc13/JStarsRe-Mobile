"""Event-wake the existing VideoOut thread in unused portions of 60 Hz ticks."""
from pathlib import Path

def adapt_driver(text):
    root=Path(__file__).parent
    includes=''.join(f'#include "{(root/name).as_posix()}"\n' for name in
                     ('videoout_frame_pacing.hpp','frame_rate.hpp','local_dual_perf.hpp'))
    def replace(before,after):
        nonlocal text
        if text.count(before)!=1:raise RuntimeError('Pinned VideoOut pacing anchor changed: '+before[:70])
        text=text.replace(before,after)
    replace('''    Common::AccurateTimer timer{vblank_period};''','''    Common::AccurateTimer timer{vblank_period};
    JStarsVideoPacing::FifoRedrawBudget fifo_redraw;''')
    replace('''    std::scoped_lock lock{mutex};
    requests.push({
        .frame = frame,
        .port = port,
        .flip_arg = flip_arg,
        .index = index,
        .eop = is_eop,
    });''','''    {
        std::scoped_lock lock{mutex};
        requests.push({
            .frame = frame,
            .port = port,
            .flip_arg = flip_arg,
            .index = index,
            .eop = is_eop,
        });
    }
    if (JStarsRate::mode == 60) JStarsVideoPacing::requests_ready.Notify();''')
    replace('''        timer.Start();

        if (DebugState.IsGuestThreadsPaused())''','''        timer.Start();
        const auto cycle_start = JStarsVideoPacing::RequestSignal::Clock::now();
        const auto late_deadline = cycle_start + vblank_period + timer.GetTotalWait();
        bool frame_delivered = false;
        bool fifo_redraw_delivered = false;
        const bool prioritize_fresh = JStarsVideoPacing::primary_fifo.load(std::memory_order_acquire) &&
            JStarsVideoPacing::LateSlotAllowed(JStarsRate::mode, main_port.flip_rate,
                main_port.is_open, JStarsRate::movie_active.load(), false);

        if (DebugState.IsGuestThreadsPaused())''')
    replace('''        if (DebugState.IsGuestThreadsPaused()) {
            DrawLastFrame();''','''        if (DebugState.IsGuestThreadsPaused()) {
            fifo_redraw.Observe(false, false);
            DrawLastFrame();''')
    replace('''                    } else if (ImGui::Core::MustKeepDrawing()) {
                        DrawLastFrame();''','''                    } else if (ImGui::Core::MustKeepDrawing() && fifo_redraw.Allow(prioritize_fresh)) {
                        DrawLastFrame();
                        if (prioritize_fresh) {
                            fifo_redraw.Redrawn();
                            fifo_redraw_delivered = true;
                        }''')
    replace('''                Flip(request);
                FRAME_END;''','''                Flip(request);
                frame_delivered = true;
                FRAME_END;''')
    replace('''        timer.End();
    }
}''','''        // Vblank notifications above retain their original fixed clock.
        // If this tick's poll found no frame, accept one arriving before the
        // next tick instead of imposing another whole refresh of idle time.
        const auto eligible = [&] {
            return !fifo_redraw_delivered && !DebugState.IsGuestThreadsPaused() &&
                JStarsVideoPacing::LateSlotAllowed(JStarsRate::mode, main_port.flip_rate,
                    main_port.is_open, JStarsRate::movie_active.load(), frame_delivered);
        };
        if (eligible()) {
            const auto request = JStarsVideoPacing::requests_ready.ReceiveUntil(
                late_deadline, token, receive_request, eligible);
            if (request) {
                Flip(request);
                frame_delivered = true;
                FRAME_END;
                JStarsDualView::RecordLateFlip(std::chrono::duration<double, std::milli>(
                    JStarsVideoPacing::RequestSignal::Clock::now() - cycle_start).count());
            }
        }
        fifo_redraw.Observe(prioritize_fresh, frame_delivered);
        // Include the event wait and any late presentation in the existing
        // accumulated timer arithmetic; never sleep that duration twice.
        timer.End();
    }
}''')
    return includes+text


def adapt_primary_mode(text):
    """Publish the actual primary surface mode, including Vulkan fallback."""
    header=Path(__file__).parent/'videoout_frame_pacing.hpp'
    before='''        present_mode = vk::PresentModeKHR::eFifo;
        return;
    }

    const auto requested_mode = EmulatorSettings.GetPresentMode();'''
    after='''        present_mode = vk::PresentModeKHR::eFifo;
        JStarsVideoPacing::SetPrimaryFifo(true);
        return;
    }

    const auto requested_mode = EmulatorSettings.GetPresentMode();'''
    assert text.count(before)==1, 'Pinned primary present-mode failure anchor changed'
    text=text.replace(before,after)
    before='''        present_mode = fallback;
    }
}

void Swapchain::SetSurfaceProperties()'''
    after='''        present_mode = fallback;
    }
    JStarsVideoPacing::SetPrimaryFifo(present_mode == vk::PresentModeKHR::eFifo);
    LOG_INFO(Render, "JSTARS_PRESENT_MODE actual={}", vk::to_string(present_mode));
}

void Swapchain::SetSurfaceProperties()'''
    assert text.count(before)==1, 'Pinned primary present-mode selection anchor changed'
    return f'#include "{header.as_posix()}"\n'+text.replace(before,after)
