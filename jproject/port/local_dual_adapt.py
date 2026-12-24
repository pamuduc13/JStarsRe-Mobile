"""Wire local battle windows and authored menu framing into pinned video output."""
from pathlib import Path


def frontend_state_include():
    header = Path(__file__).parent / 'frontend_canvas_state.hpp'
    return f'#include "{header.as_posix()}"\n'


def tag_eop_flip(text):
    before = '''    Platform::IrqC::Instance()->RegisterOnce(
        Platform::InterruptId::GfxFlip, [=](Platform::InterruptId irq) {'''
    after = '''    const auto frame_canvas = JStarsGraphics::FrontendCanvas::Presentation();
    Platform::IrqC::Instance()->RegisterOnce(
        Platform::InterruptId::GfxFlip, [=](Platform::InterruptId irq) {
            const JStarsGraphics::FrontendCanvas::FlipScope canvas(frame_canvas);'''
    if text.count(before) != 1:
        raise RuntimeError('Pinned EOP flip registration anchor changed')
    return frontend_state_include() + text.replace(before, after)


def tag_flip_driver(text):
    before = '''        liverpool->SendCommand([=, this]() { SubmitFlipInternal(port, index, flip_arg, is_eop); });'''
    after = '''        const auto frame_canvas = JStarsGraphics::FrontendCanvas::Presentation();
        liverpool->SendCommand([=, this]() {
            const JStarsGraphics::FrontendCanvas::FlipScope canvas(frame_canvas);
            SubmitFlipInternal(port, index, flip_arg, is_eop);
        });'''
    if text.count(before) != 1:
        raise RuntimeError('Pinned guest flip submission anchor changed')
    return frontend_state_include() + text.replace(before, after)


def presenter(text):
    root = Path(__file__).parent
    text = ('#define VK_USE_PLATFORM_WIN32_KHR\n'
            f'#include "{(root / "local_dual_window_vk.hpp").as_posix()}"\n'
            f'#include "{(root / "local_dual_perf.hpp").as_posix()}"\n' + frontend_state_include() + text)

    def replace(before, after):
        nonlocal text
        if text.count(before) != 1:
            raise RuntimeError("Pinned local battle presenter anchor changed: " + before[:70])
        text = text.replace(before, after)

    replace("    // Recreate the swapchain if the window was resized.","""    JStarsDualView::PresentTimings local_timings(is_game_frame && JStarsDualView::Snapshot().active);
    // Recreate the swapchain if the window was resized.""")
    replace("""    auto desc = VideoCore::TextureCache::ImageDesc{attribute, cpu_address};""", """    JStarsDualView::FramePrepareTimings local_prepare_timings;
    auto desc = VideoCore::TextureCache::ImageDesc{attribute, cpu_address};""")

    replace("Frame* Presenter::PrepareFrame(const Libraries::VideoOut::BufferAttributeGroup& attribute,",
            """namespace {
// GetRenderFrame also serves blank frames. Give only game frames the per-flip extent.
thread_local vk::Extent2D local_frame_extent;
std::mutex local_frame_mutex;
struct FrameLayout {
    JStarsDualView::Layout dual;
    JStarsGraphics::FrontendCanvas::FrameCanvas canvas;
};
std::unordered_map<const Frame*, FrameLayout> local_frame_views;
}

Frame* Presenter::PrepareFrame(const Libraries::VideoOut::BufferAttributeGroup& attribute,""")
    replace("""    texture_cache.UpdateImage(image_id);

    Frame* frame = GetRenderFrame();""", """    texture_cache.UpdateImage(image_id);

    const auto local_views = swapchain.GetHDR() ? JStarsDualView::Layout{} : JStarsDualView::Snapshot();
    local_prepare_timings.TextureReady();
    const auto& source_size = texture_cache.GetImage(image_id).info.size;
    const bool preserve_local_pixels = local_views.active && !local_views.mirrored && JStarsDualView::preserve_source_pixels;
    if (preserve_local_pixels)
        local_frame_extent = vk::Extent2D{source_size.width, source_size.height};
    Frame* frame = GetRenderFrame();
    local_frame_extent = vk::Extent2D{};
    {
        std::scoped_lock lock(local_frame_mutex);
        local_frame_views[frame] = {local_views, JStarsGraphics::FrontendCanvas::preparing_frame};
    }""")
    replace("""    image_view = fsr_pass.Render(cmdbuf, image_view, image_size, {frame->width, frame->height},
                                 fsr_settings, frame->is_hdr);""",
            """    if (!preserve_local_pixels)
        image_view = fsr_pass.Render(cmdbuf, image_view, image_size, {frame->width, frame->height},
                                     fsr_settings, frame->is_hdr);""")
    replace("""    if (frame->width != expected_frame_width || frame->height != expected_frame_height ||
        frame->is_hdr != swapchain.GetHDR()) {
        RecreateFrame(frame, expected_frame_width, expected_frame_height);
    }""", """    const u32 width = local_frame_extent.width ? local_frame_extent.width : expected_frame_width;
    const u32 height = local_frame_extent.height ? local_frame_extent.height : expected_frame_height;
    if (frame->width != width || frame->height != height || frame->is_hdr != swapchain.GetHDR()) {
        RecreateFrame(frame, width, height);
    }""")
    replace("    ImGuiID dockId = ImGui::Core::NewFrame(is_reusing_frame);", """
    local_timings.Mark(0);
    auto local_views = JStarsDualView::Snapshot();
    using JStarsGraphics::FrontendCanvas::FrameCanvas;
    auto frame_canvas = FrameCanvas::Battle;
    if (is_game_frame) {
        std::scoped_lock lock(local_frame_mutex);
        if (auto found = local_frame_views.find(frame); found != local_frame_views.end()) {
            frame_canvas = found->second.canvas;
            if (!frame->is_hdr && local_views.active)
                local_views = found->second.dual;
        }
    }
    auto& player_two = JStarsDualView::second_window;
    if (!local_views.active) player_two.Close();
    const bool draw_player_two = is_game_frame && !frame->is_hdr && local_views.active &&
        player_two.Begin(instance, window, present_scheduler, swapchain.GetSurfaceFormat(), !is_reusing_frame);
    const bool draw_player_one = local_views.active && player_two.Visible();
    local_timings.Mark(1);
    ImGuiID dockId = ImGui::Core::NewFrame(is_reusing_frame);""")
    replace("        { // Draw the game", """        const auto shake = is_game_frame && frame_canvas == FrameCanvas::Battle && !local_views.paused &&
            !Libraries::SystemService::IsSplashVisible() ? JStarsEffortShake::Sample() : JStarsEffortShake::Offset{};
        if (draw_player_two)
            player_two.Compose(cmdbuf, *frame, local_views, shake);

        { // Draw the game""")
    replace("                ImVec2 contentArea = ImGui::GetContentRegionAvail();", """                const bool local_camera = draw_player_one && !local_views.paused && !local_views.mirrored &&
                    !Libraries::SystemService::IsSplashVisible();
                if (local_camera) {
                    const auto& view = local_views.cameras[0];
                    game_width = static_cast<u32>(game_width * (view.right - view.left));
                    game_height = static_cast<u32>(game_height * (view.bottom - view.top));
                }
                ImVec2 contentArea = ImGui::GetContentRegionAvail();""")
    replace("                const auto presentation_aspect = JStarsGraphics::PresentationAspectSize();", """                // Authored frames are composed in design coordinates across the target.
                // Menus with a wide backdrop already applied the centered foreground viewport.
                const auto presentation_aspect = frame_canvas == FrameCanvas::Authored
                    ? std::optional{JStarsGraphics::WindowSize{16, 9}}
                    : JStarsGraphics::PresentationAspectSize();""")
    replace("                ImGui::Image(game_texture, size);", """                if (local_camera) {
                    const auto anchor = ImGui::GetCursorScreenPos();
                    auto* draw = ImGui::GetWindowDrawList();
                    auto regions = JStarsDualView::Regions(local_views.cameras[0], 0);
                    regions[0].source = JStarsDualView::ShakeSource(regions[0].source, shake);
                    for (const auto& [s, d] : std::span(regions).first(local_views.native_hud ? 1 : 3)) {
                        draw->AddImage(game_texture,
                            {anchor.x + d.left * size.x, anchor.y + d.top * size.y},
                            {anchor.x + d.right * size.x, anchor.y + d.bottom * size.y},
                            {s.left, s.top}, {s.right, s.bottom});
                    }
                    ImGui::Dummy(size);
                } else {
                    const auto crop = JStarsDualView::ShakeSource({0.f, 0.f, 1.f, 1.f}, shake);
                    ImGui::Image(game_texture, size, {crop.left, crop.top}, {crop.right, crop.bottom});
                }""")
    replace("""    info.AddSignal(swapchain.GetPresentReadySemaphore());
    info.AddSignal(frame->present_done);""", """    info.AddSignal(swapchain.GetPresentReadySemaphore());
    if (draw_player_two) player_two.Submit(info, scheduler.CurrentTick());
    info.AddSignal(frame->present_done);""")
    replace("""    scheduler.Flush(info);

    // Present to swapchain.""", """    local_timings.Mark(2);
    scheduler.Flush(info);
    local_timings.Mark(3);

    // Present to swapchain.""")
    replace("""        std::scoped_lock submit_lock{Scheduler::submit_mutex};
        if (!swapchain.Present())""", """        std::scoped_lock submit_lock{Scheduler::submit_mutex};
        local_timings.PresentLockAcquired();
        if (draw_player_two) player_two.QueuePresent();
        if (!swapchain.Present())""")
    replace("""    free_frame();
    if (!is_reusing_frame && is_game_frame) {""", """    if (draw_player_two) player_two.CompletePresent();
    local_timings.Mark(4);
    local_timings.ReportPresentHitch();
    local_timings.Finish(is_reusing_frame,draw_player_two,player_two.ChainCreations(),
        player_two.BusyFrames(),player_two.DuplicateFrames(),player_two.PendingAcquires());
    free_frame();
    if (!is_reusing_frame && is_game_frame) {""")
    replace("""    draw_scheduler.Flush(info);
    return frame;""", """    draw_scheduler.Flush(info);
    local_prepare_timings.FrameReady();
    return frame;""")
    replace("""Frame* Presenter::GetRenderFrame() {
    // Wait for free presentation frames""", """Frame* Presenter::GetRenderFrame() {
    JStarsDualView::FrameWaitTimings local_wait_timings;
    // Wait for free presentation frames""")
    replace("""    const vk::Device device = instance.GetDevice();
    vk::Result result{};""", """    local_wait_timings.QueueReady();
    const vk::Device device = instance.GetDevice();
    vk::Result result{};""")
    replace("""    const u32 width = local_frame_extent.width ? local_frame_extent.width : expected_frame_width;""", """    local_wait_timings.FenceReady();
    const u32 width = local_frame_extent.width ? local_frame_extent.width : expected_frame_width;""")
    return text


def swapchain(text):
    header=Path(__file__).parent/'local_dual_present.hpp'
    text=f'#include "{header.as_posix()}"\n'+text
    before='''    const vk::PresentInfoKHR present_info = {
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &present_ready[image_index],
        .swapchainCount = 1,
        .pSwapchains = &swapchain,
        .pImageIndices = &image_index,
    };

    auto result = instance.GetPresentQueue().presentKHR(present_info);'''
    after='''    const auto companion=std::exchange(JStarsDualView::companion_present,std::nullopt);
    const JStarsDualView::PresentRequest<vk::SwapchainKHR,vk::Semaphore> primary{
        swapchain,present_ready[image_index],image_index};
    const JStarsDualView::PresentBatch batch(primary,companion?&companion->request:nullptr);
    std::array results{vk::Result::eErrorUnknown,vk::Result::eErrorUnknown};
    const vk::PresentInfoKHR present_info = {
        .waitSemaphoreCount = batch.count,
        .pWaitSemaphores = batch.ready.data(),
        .swapchainCount = batch.count,
        .pSwapchains = batch.chains.data(),
        .pImageIndices = batch.images.data(),
        .pResults = results.data(),
    };
    auto result = instance.GetPresentQueue().presentKHR(present_info);
    // A secondary resize must not recreate the primary swapchain too. Handle
    // per-surface results independently, retaining native fatal-error handling.
    if(companion){
        const bool surface_status=result==vk::Result::eSuccess || result==vk::Result::eSuboptimalKHR ||
            result==vk::Result::eErrorOutOfDateKHR || result==vk::Result::eErrorSurfaceLostKHR;
        const auto resolved=JStarsDualView::ResolvePresentResults(result,results,vk::Result::eErrorUnknown,surface_status);
        *companion->result=resolved[1];result=resolved[0];
    }'''
    if text.count(before)!=1:raise RuntimeError('Pinned combined-present anchor changed')
    return text.replace(before,after)
