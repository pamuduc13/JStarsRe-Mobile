"""Optional CPU presentation milestones; no queue, pacing, or GPU policy changes."""
from pathlib import Path

def once(text,before,after):
    if text.count(before)!=1:raise RuntimeError('Presentation latency anchor changed: '+before[:100])
    return text.replace(before,after)

def include(text):
    return '#include "'+Path(__file__).with_name('presentation_latency.hpp').as_posix()+'"\n'+text

def instrument_videoout(text):
    text=once(text,'            .eop = is_eop,\n        });',
        '            .eop = is_eop,\n        });\n        JStarsPresentationLatency::Enqueued(frame, static_cast<int64_t>(requests.size()), index);')
    text=once(text,'            requests.pop();\n            return request;',
        '            requests.pop();\n            JStarsPresentationLatency::Dequeued(request.frame, static_cast<int64_t>(requests.size()));\n            return request;')
    return include(text)

def instrument_presenter(text):
    start=text.index('Frame* Presenter::PrepareFrame(');end=text.index('Frame* Presenter::PrepareBlankFrame(',start)
    body=text[start:end]
    body=once(body,'    auto desc = VideoCore::TextureCache::ImageDesc{attribute, cpu_address};',
        '    const auto latency_prepare_begin = JStarsLatency::Stamp();\n    auto desc = VideoCore::TextureCache::ImageDesc{attribute, cpu_address};')
    body=once(body,'    Frame* frame = GetRenderFrame();',
        '    Frame* frame = GetRenderFrame();\n    JStarsPresentationLatency::PreparedFrame(frame, latency_prepare_begin);')
    body=once(body,'    draw_scheduler.Flush(info);',
        '    draw_scheduler.Flush(info);\n    JStarsPresentationLatency::PreparationSubmitted(frame);')
    text=text[:start]+body+text[end:]
    start=text.index('Frame* Presenter::PrepareBlankFrame(');end=text.index('void Presenter::Present(',start)
    body=text[start:end];body=once(body,'    Frame* frame = GetRenderFrame();',
        '    Frame* frame = GetRenderFrame();\n    JStarsPresentationLatency::Forget(frame);')
    text=text[:start]+body+text[end:]
    start=text.index('void Presenter::Present(');end=text.index('Frame* Presenter::GetRenderFrame(',start)
    body=text[start:end]
    body=once(body,'    // Free the frame for reuse',
        '    JStarsPresentationLatency::PresentSpan latency_present(frame, !is_reusing_frame && is_game_frame);\n    // Free the frame for reuse')
    # Match the first acquisition at exactly four spaces, retaining its retry.
    body=once(body,'\n    if (!swapchain.AcquireNextImage()) {',
        '\n    latency_present.AcquireBegin();\n    if (!swapchain.AcquireNextImage()) {')
    body=once(body,'    // Reset fence for queue submission.',
        '    latency_present.Acquired();\n    // Reset fence for queue submission.')
    body=once(body,'    scheduler.Flush(info);',
        '    scheduler.Flush(info);\n    latency_present.Submitted();')
    body=once(body,'        if (!swapchain.Present()) {',
        '        latency_present.CallBegin();\n        const bool latency_present_queued = swapchain.Present();\n        local_timings.PresentReturned(latency_present_queued);\n        latency_present.CallReturned(latency_present_queued);\n        if (!latency_present_queued) {')
    return include(text[:start]+body+text[end:])
