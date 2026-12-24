// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "local_dual_view.hpp"
#include "local_dual_present.hpp"
#include "local_dual_acquire.hpp"
#include "sdl_window.h"
#include "video_core/renderer_vulkan/vk_presenter.h"
#include <SDL3/SDL_hints.h>
#include <algorithm>
#include <atomic>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <windows.h>

namespace JStarsDualView {
class SecondWindow {
    using Instance = Vulkan::Instance;
    const Instance* instance{};
    HWND hwnd{};
    vk::SurfaceKHR surface{};
    vk::SwapchainKHR chain{};
    vk::Extent2D extent{};
    vk::Extent2D requested_extent{};
    vk::PresentModeKHR present_mode{vk::PresentModeKHR::eFifo};
    vk::Result present_result{vk::Result::eSuccess};
    vk::SurfaceFormatKHR format{};
    std::vector<vk::Image> images;
    std::vector<vk::UniqueSemaphore> ready;
    struct AcquireSlot {
        vk::UniqueSemaphore semaphore;
        vk::UniqueFence fence;
        u64 submitted_tick{};
    };
    std::array<AcquireSlot, 4> slots;
    u32 image_index{};
    PendingAcquisition acquired;
    SecondaryFrameDemand frame_demand;
    Vulkan::Scheduler* present_scheduler{};
    int main_width{}, main_height{};
    std::atomic<bool> dismissed{};
    bool dirty{}, presented{};
    uint64_t chain_creations{}, busy_frames{}, duplicate_frames{};
    uint64_t pending_acquires{};
    std::thread ui_thread;
    bool focus_input_override{};
    std::optional<std::string> prior_background_input;
    static constexpr UINT close_window = WM_APP + 1;
    static constexpr DWORD window_style = WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX;
    static constexpr DWORD window_ex_style = WS_EX_APPWINDOW;

    static RECT WindowFrame(UINT dpi) {
        RECT chrome{};
        AdjustWindowRectExForDpi(&chrome, window_style, FALSE, window_ex_style, dpi);
        return chrome;
    }

    static RECT FitToWorkArea(RECT work, POINT origin, int client_width, int client_height, UINT dpi) {
        const auto chrome = WindowFrame(dpi);
        const LONG frame_width = chrome.right - chrome.left;
        const LONG frame_height = chrome.bottom - chrome.top;
        const auto client = FitClient16x9(
            std::min(client_width, int(work.right - work.left - frame_width)),
            std::min(client_height, int(work.bottom - work.top - frame_height)));
        const LONG width = client.width + frame_width;
        const LONG height = client.height + frame_height;
        const LONG left = std::clamp(origin.x, work.left, std::max(work.left, work.right - width));
        const LONG top = std::clamp(origin.y, work.top, std::max(work.top, work.bottom - height));
        return {left, top, left + width, top + height};
    }

    static void PlaceWindow(HWND window, RECT bounds) {
        SetWindowPos(window, nullptr, bounds.left, bounds.top,
                     bounds.right - bounds.left, bounds.bottom - bounds.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }

    static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<SecondWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_ACTIVATE && self)
            self->SetFocused(LOWORD(w) != WA_INACTIVE && !HIWORD(w));
        if (message == WM_SIZING) {
            auto& bounds = *reinterpret_cast<RECT*>(l);
            const auto frame = WindowFrame(GetDpiForWindow(window));
            const auto extra_width = frame.right - frame.left;
            const auto extra_height = frame.bottom - frame.top;
            const bool by_height = w == WMSZ_TOP || w == WMSZ_BOTTOM;
            const auto client = ResizeClient16x9(by_height ? bounds.bottom - bounds.top - extra_height
                                                           : bounds.right - bounds.left - extra_width,
                                                by_height);
            const auto width = client.width + extra_width;
            const auto height = client.height + extra_height;
            if (w == WMSZ_LEFT || w == WMSZ_TOPLEFT || w == WMSZ_BOTTOMLEFT)
                bounds.left = bounds.right - width;
            else
                bounds.right = bounds.left + width;
            if (w == WMSZ_TOP || w == WMSZ_TOPLEFT || w == WMSZ_TOPRIGHT)
                bounds.top = bounds.bottom - height;
            else
                bounds.bottom = bounds.top + height;
            return TRUE;
        }
        if (message == WM_CLOSE) {
            if (self) {
                self->SetFocused(false);
                self->dismissed = true;
            }
            ShowWindow(window, SW_HIDE);
            return 0;
        }
        if (message == close_window) {
            if (self) self->SetFocused(false);
            DestroyWindow(window);
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, w, l);
    }

    void SetFocused(bool focused) {
        constexpr const char* hint = SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS;
        // SDL's own window loses keyboard focus when the native Player 2
        // window gains it. Permit controller events during that interval.
        if (focused && !focus_input_override && !SDL_GetHintBoolean(hint, false)) {
            if (const char* value = SDL_GetHint(hint)) prior_background_input = value;
            focus_input_override = SDL_SetHint(hint, "1");
        } else if (!focused && focus_input_override) {
            if (prior_background_input) SDL_SetHint(hint, prior_background_input->c_str());
            else SDL_ResetHint(hint);
            prior_background_input.reset();
            focus_input_override = false;
        }
    }

    AcquireFenceState PollAcquisition() {
        return acquired.Check([&](uint32_t slot){
            const auto result=instance->GetDevice().getFenceStatus(slots[slot].fence.get());
            if(result==vk::Result::eSuccess)return AcquireFenceState::Ready;
            if(result==vk::Result::eNotReady)return AcquireFenceState::Waiting;
            dirty=true;
            return AcquireFenceState::Failed;
        });
    }

    bool TryAcquire(Vulkan::Scheduler& scheduler) {
        ASSERT(!acquired.Exists());
        auto* timeline = scheduler.GetWorkSemaphore();
        timeline->Refresh();
        for (uint32_t i=0;i<slots.size();++i) {
            auto& slot=slots[i];
            if (!timeline->IsFree(slot.submitted_tick)) continue;
            if(instance->GetDevice().resetFences(slot.fence.get())!=vk::Result::eSuccess){dirty=true;return false;}
            const auto result = instance->GetDevice().acquireNextImageKHR(
                chain, 0, slot.semaphore.get(), slot.fence.get(), &image_index);
            if (result == vk::Result::eSuccess || result == vk::Result::eSuboptimalKHR) {
                acquired.Retain(i,image_index);
                const auto status=PollAcquisition();
                if(status==AcquireFenceState::Waiting)++pending_acquires;
                return status==AcquireFenceState::Ready;
            }
            dirty = result != vk::Result::eNotReady && result != vk::Result::eTimeout;
            if(!dirty)++busy_frames;
            return false;
        }
        ++busy_frames;return false;
    }

    bool DestroyChain() {
        if (!chain) return true;
        // WSI acquisition can return before its signal operation completes.
        // A resize/close must retain those objects until that operation ends.
        // During ordinary rendering this is a zero-time poll, never a wait.
        if(acquired.Exists() && PollAcquisition()==AcquireFenceState::Waiting)return false;
        const auto device = instance->GetDevice();
        {
            std::scoped_lock lock(Vulkan::Scheduler::submit_mutex);
            static_cast<void>(device.waitIdle());
        }
        for (auto& slot : slots) slot = {};
        ready.clear();
        images.clear();
        device.destroySwapchainKHR(chain);
        chain = nullptr;
        acquired.Clear();
        frame_demand={};
        return true;
    }

    HWND CreateWindowOnUiThread(HWND parent_window) {
        constexpr wchar_t class_name[] = L"JProjectReplusLocalPlayerTwo";
        const auto module = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = WindowProcedure;
        wc.hInstance = module;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = class_name;
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
        const auto parent_monitor = MonitorFromWindow(parent_window, MONITOR_DEFAULTTONEAREST);
        struct Placement { HMONITOR primary; HMONITOR chosen; };
        Placement placement{parent_monitor, parent_monitor};
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
            auto& choice = *reinterpret_cast<Placement*>(data);
            if (monitor == choice.primary) return TRUE;
            choice.chosen = monitor;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&placement));
        MONITORINFO monitor{sizeof(MONITORINFO)};
        const bool positioned = GetMonitorInfoW(placement.chosen, &monitor) != 0;
        const int margin = placement.chosen == parent_monitor ? 24 : 0;
        // An independent, unowned app window gives Windows capture clients
        // a taskbar/Alt-Tab entry while preserving focus on initial show.
        const auto initial = FitClient16x9(main_width, main_height);
        const auto frame = WindowFrame(GetDpiForWindow(parent_window));
        const auto window = CreateWindowExW(window_ex_style, class_name, L"J-Project RE:+ | Player 2",
                               window_style, positioned ? monitor.rcWork.left + margin : CW_USEDEFAULT,
                               positioned ? monitor.rcWork.top + margin : CW_USEDEFAULT,
                               initial.width + frame.right - frame.left,
                               initial.height + frame.bottom - frame.top,
                               nullptr, nullptr, module, nullptr);
        if (window) {
            if (positioned) {
                const auto& work = monitor.rcWork;
                PlaceWindow(window, FitToWorkArea(work, {work.left + margin, work.top + margin},
                            main_width, main_height, GetDpiForWindow(window)));
            }
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            ShowWindow(window, SW_SHOWNOACTIVATE);
        }
        return window;
    }

    bool CreateSurface(const Frontend::WindowSDL& parent) {
        auto result = std::promise<HWND>{};
        auto handle = result.get_future();
        const auto parent_window = static_cast<HWND>(parent.GetWindowInfo().render_surface);
        ui_thread = std::thread([this, parent_window, result = std::move(result)]() mutable {
            const auto window = CreateWindowOnUiThread(parent_window);
            result.set_value(window);
            if (!window) return;
            MSG message;
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        });
        hwnd = handle.get();
        if (!hwnd) return false;
        const vk::Win32SurfaceCreateInfoKHR info{.hinstance = GetModuleHandleW(nullptr), .hwnd = hwnd};
        const auto vulkan = instance->GetInstance();
        if (vulkan.createWin32SurfaceKHR(&info, nullptr, &surface) != vk::Result::eSuccess)
            return false;
        const auto [status, supported] = instance->GetPhysicalDevice().getSurfaceSupportKHR(
            instance->GetPresentQueueFamilyIndex(), surface);
        return status == vk::Result::eSuccess && supported;
    }

    bool CreateChain(vk::SurfaceFormatKHR source_format, vk::Extent2D size) {
        if(!DestroyChain())return false;
        const auto physical = instance->GetPhysicalDevice();
        const auto [caps_result, caps] = physical.getSurfaceCapabilitiesKHR(surface);
        if (caps_result != vk::Result::eSuccess ||
            !(caps.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferDst)) return false;
        const auto [formats_result, formats] = physical.getSurfaceFormatsKHR(surface);
        if (formats_result != vk::Result::eSuccess) return false;
        const auto [modes_result,modes]=physical.getSurfacePresentModesKHR(surface);
        if(modes_result!=vk::Result::eSuccess)return false;
        present_mode=SecondaryPresentMode(modes,vk::PresentModeKHR::eMailbox,vk::PresentModeKHR::eFifo);
        if (std::ranges::find(formats, source_format) == formats.end() &&
            !(formats.size() == 1 && formats.front().format == vk::Format::eUndefined))
            return false;
        const auto features = physical.getFormatProperties(source_format.format).optimalTilingFeatures;
        if (!(features & vk::FormatFeatureFlagBits::eBlitSrc) ||
            !(features & vk::FormatFeatureFlagBits::eBlitDst) ||
            !(features & vk::FormatFeatureFlagBits::eSampledImageFilterLinear)) return false;
        format = source_format;
        extent = caps.currentExtent.width != UINT32_MAX ? caps.currentExtent : vk::Extent2D{
            std::clamp(size.width, caps.minImageExtent.width, caps.maxImageExtent.width),
            std::clamp(size.height, caps.minImageExtent.height, caps.maxImageExtent.height)};
        if (!extent.width || !extent.height) return false;
        const std::array families{instance->GetGraphicsQueueFamilyIndex(),
                                  instance->GetPresentQueueFamilyIndex()};
        const bool exclusive = families[0] == families[1];
        u32 count = std::max(caps.minImageCount, 3u);
        if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);
        constexpr auto opaque = vk::CompositeAlphaFlagBitsKHR::eOpaque;
        if (!(caps.supportedCompositeAlpha & opaque)) return false;
        const vk::SwapchainCreateInfoKHR info{
            .surface = surface,
            .minImageCount = count,
            .imageFormat = format.format,
            .imageColorSpace = format.colorSpace,
            .imageExtent = extent,
            .imageArrayLayers = 1,
            .imageUsage = vk::ImageUsageFlagBits::eTransferDst,
            .imageSharingMode = exclusive ? vk::SharingMode::eExclusive : vk::SharingMode::eConcurrent,
            .queueFamilyIndexCount = exclusive ? 0u : 2u,
            .pQueueFamilyIndices = exclusive ? nullptr : families.data(),
            .preTransform = caps.currentTransform,
            .compositeAlpha = opaque,
            .presentMode = present_mode,
            .clipped = true,
        };
        const auto device = instance->GetDevice();
        if (device.createSwapchainKHR(&info, nullptr, &chain) != vk::Result::eSuccess) return false;
        auto [images_result, buffers] = device.getSwapchainImagesKHR(chain);
        if (images_result != vk::Result::eSuccess || buffers.empty()) return false;
        images = std::move(buffers);
        for (auto& slot : slots) {
            auto result = device.createSemaphoreUnique(vk::SemaphoreCreateInfo{});
            if (result.result != vk::Result::eSuccess) return false;
            slot.semaphore = std::move(result.value);
            auto fence=device.createFenceUnique(vk::FenceCreateInfo{});
            if(fence.result!=vk::Result::eSuccess)return false;
            slot.fence=std::move(fence.value);
        }
        for (size_t i = 0; i < images.size(); ++i) {
            auto result = device.createSemaphoreUnique(vk::SemaphoreCreateInfo{});
            if (result.result != vk::Result::eSuccess) return false;
            ready.push_back(std::move(result.value));
        }
        dirty = false;
        requested_extent=size;
        ++chain_creations;
        std::fprintf(stderr,"JSTARS_DUAL_VIEW secondary chain=%llu client=%ux%u extent=%ux%u mode=%s\n",
            static_cast<unsigned long long>(chain_creations),size.width,size.height,extent.width,extent.height,
            present_mode==vk::PresentModeKHR::eMailbox?"mailbox":"fifo");
        return true;
    }

public:
    ~SecondWindow() {
        Close();
        if(chain){
            // Normal Close retries on later host frames. At thread shutdown
            // there may be none, so wait while the native window/surface and
            // device still exist before releasing an outstanding acquisition.
            const auto fence=slots[acquired.slot].fence.get();
            const auto result=instance->GetDevice().waitForFences(fence,true,UINT64_MAX);
            if(result==vk::Result::eSuccess)acquired.state=AcquireFenceState::Ready;
            else acquired.state=AcquireFenceState::Failed;
            Close();
        }
    }
    void Close() {
        const bool had_window = hwnd != nullptr;
        if(!DestroyChain())return;
        if (surface) instance->GetInstance().destroySurfaceKHR(surface);
        if (hwnd) PostMessageW(hwnd, close_window, 0, 0);
        if (ui_thread.joinable()) ui_thread.join();
        surface = nullptr;
        hwnd = nullptr;
        instance = nullptr;
        present_scheduler = nullptr;
        dismissed = false;
        presented = false;
        if (had_window) std::fprintf(stderr, "JSTARS_DUAL_VIEW player 2 closed\n");
    }
    bool Begin(const Instance& v, const Frontend::WindowSDL& parent, Vulkan::Scheduler& scheduler,
               vk::SurfaceFormatKHR source_format,bool fresh_frame=true) {
        if (dismissed) return false;
        present_scheduler=&scheduler;
        if (!hwnd) {
            instance = &v;
            main_width = parent.GetWidth();
            main_height = parent.GetHeight();
            if (main_width <= 0 || main_height <= 0 || !CreateSurface(parent)) {
                Close();
                dismissed = true;
                std::fprintf(stderr, "JSTARS_DUAL_VIEW second window unavailable\n");
                return false;
            }
            std::fprintf(stderr, "JSTARS_DUAL_VIEW player 2 opened %dx%d\n", main_width, main_height);
        }
        if (dismissed || IsIconic(hwnd)) return false;
        if (main_width != parent.GetWidth() || main_height != parent.GetHeight()) {
            main_width = parent.GetWidth();
            main_height = parent.GetHeight();
            if (main_width <= 0 || main_height <= 0) return false;
            MONITORINFO monitor{sizeof(MONITORINFO)};
            RECT bounds{};
            if (!IsZoomed(hwnd) && GetWindowRect(hwnd, &bounds) &&
                GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                PlaceWindow(hwnd, FitToWorkArea(monitor.rcWork, {bounds.left, bounds.top},
                            main_width, main_height, GetDpiForWindow(hwnd)));
            }
        }
        RECT client{};
        if (!GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0) return false;
        const vk::Extent2D size{static_cast<u32>(client.right), static_cast<u32>(client.bottom)};
        frame_demand.Request(fresh_frame);
        if(acquired.Exists()){
            const auto status=PollAcquisition();
            if(status==AcquireFenceState::Waiting){++pending_acquires;return false;}
            if(status==AcquireFenceState::Failed)return false;
        }
        const bool recreate=RecreateSecondary(!chain,dirty,size.width,size.height,
            requested_extent.width,requested_extent.height,format!=source_format);
        if (recreate &&
            !CreateChain(source_format, size)) {
            Close();
            dismissed = true;
            std::fprintf(stderr, "JSTARS_DUAL_VIEW monitor format or swapchain unavailable\n");
            return false;
        }
        // A prior frame may have acquired an image whose WSI signal was not
        // ready. Once signaled, render the latest frame into that retained
        // image instead of acquiring another one or blocking the main queue.
        frame_demand.Request(recreate || !presented);
        if(!frame_demand.pending){++duplicate_frames;return false;}
        if(acquired.Exists())return true;
        return TryAcquire(scheduler);
    }

    bool Visible() const { return hwnd && !dismissed && !IsIconic(hwnd) && chain; }

    void Compose(vk::CommandBuffer cmd, const Vulkan::Frame& frame, const Layout& layout,
                 JStarsEffortShake::Offset shake) const {
        const auto camera = layout.paused || layout.mirrored ? Rect{0.f, 0.f, 1.f, 1.f} : layout.cameras[1];
        constexpr vk::ImageSubresourceRange whole{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
        constexpr vk::ImageSubresourceLayers layer{vk::ImageAspectFlagBits::eColor, 0, 0, 1};
        const auto destination = images[image_index];
        if (!presented) {
            std::fprintf(stderr, "JSTARS_DUAL_VIEW source=%ux%u player_2_camera=%ldx%ld\n",
                         frame.width, frame.height,
                         std::lround(frame.width * (camera.right - camera.left)),
                         std::lround(frame.height * (camera.bottom - camera.top)));
        }
        auto barrier = [&](vk::Image image, vk::ImageLayout from, vk::ImageLayout to,
                           vk::AccessFlags read, vk::AccessFlags write,
                           vk::PipelineStageFlags src, vk::PipelineStageFlags dst) {
            const vk::ImageMemoryBarrier b{
                .srcAccessMask = read, .dstAccessMask = write, .oldLayout = from, .newLayout = to,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image, .subresourceRange = whole};
            cmd.pipelineBarrier(src, dst, {}, {}, {}, b);
        };
        constexpr auto transfer = vk::PipelineStageFlagBits::eTransfer;
        constexpr auto transfer_in = vk::ImageLayout::eTransferSrcOptimal;
        constexpr auto transfer_out = vk::ImageLayout::eTransferDstOptimal;
        constexpr auto sampled = vk::ImageLayout::eShaderReadOnlyOptimal;
        constexpr auto color = vk::PipelineStageFlagBits::eColorAttachmentOutput;
        constexpr auto fragment = vk::PipelineStageFlagBits::eFragmentShader;
        constexpr auto read = vk::AccessFlagBits::eTransferRead;
        constexpr auto write = vk::AccessFlagBits::eTransferWrite;
        barrier(frame.image, sampled, transfer_in, vk::AccessFlagBits::eColorAttachmentWrite,
                read, color, transfer);
        barrier(destination, vk::ImageLayout::eUndefined, transfer_out, {}, write,
                vk::PipelineStageFlagBits::eTopOfPipe, transfer);
        const auto offset = [](float x, float y, u32 w, u32 h, int z) {
            return vk::Offset3D{static_cast<int>(std::lround(x * w)),
                                static_cast<int>(std::lround(y * h)), z};
        };
        // The dual scene projects in 16:9 even when its allocated source buffer is wider.
        // Fitting by the logical aspect restores the original proportions.
        constexpr float source_aspect = WindowAspect;
        const float ratio = static_cast<float>(extent.width) / extent.height;
        const float width = std::min(1.f, source_aspect / ratio);
        const float height = std::min(1.f, ratio / source_aspect);
        if (width < 1.f || height < 1.f) {
            cmd.clearColorImage(destination, transfer_out, vk::ClearColorValue(std::array{0.f, 0.f, 0.f, 1.f}), whole);
            barrier(destination, transfer_out, transfer_out, write, write, transfer, transfer);
        }
        const auto dst = [&](float x, float y, int z) {
            return offset((1.f - width) / 2.f + x * width, (1.f - height) / 2.f + y * height,
                          extent.width, extent.height, z);
        };
        auto regions = Regions(camera, 1);
        regions[0].source = ShakeSource(regions[0].source, shake);
        for (const auto& [s, d] : std::span(regions).first(layout.native_hud || layout.paused || layout.mirrored ? 1 : 3)) {
            const vk::ImageBlit region{
                .srcSubresource = layer,
                .srcOffsets = {{offset(s.left, s.top, frame.width, frame.height, 0),
                                offset(s.right, s.bottom, frame.width, frame.height, 1)}},
                .dstSubresource = layer,
                .dstOffsets = {{dst(d.left, d.top, 0), dst(d.right, d.bottom, 1)}},
            };
            cmd.blitImage(frame.image, transfer_in, destination, transfer_out, region, vk::Filter::eLinear);
            barrier(destination, transfer_out, transfer_out, write, write, transfer, transfer);
        }
        barrier(destination, transfer_out, vk::ImageLayout::ePresentSrcKHR, write, {}, transfer,
                vk::PipelineStageFlagBits::eBottomOfPipe);
        barrier(frame.image, transfer_in, sampled, read, vk::AccessFlagBits::eShaderRead,
                transfer, fragment);
    }
    void Submit(Vulkan::SubmitInfo& info, u64 tick) {
        ASSERT(acquired.Exists() && acquired.state==AcquireFenceState::Ready);
        auto& slot=slots[acquired.slot];
        info.AddWait(slot.semaphore.get());
        info.AddSignal(ready[image_index].get());
        slot.submitted_tick = tick;
        acquired.Clear();
        frame_demand.Submitted();
    }
    void QueuePresent() {
        present_result=vk::Result::eErrorUnknown;
        companion_present=CompanionPresent{{chain,ready[image_index].get(),image_index},&present_result};
    }
    void CompletePresent() {
        const auto result=present_result;
        if ((result == vk::Result::eSuccess || result == vk::Result::eSuboptimalKHR) && !presented) {
            presented = true;
            std::fprintf(stderr, "JSTARS_DUAL_VIEW player 2 presenting %ux%u\n",
                         extent.width, extent.height);
        }
        dirty |= result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR;
        // Start the NEXT WSI acquisition now, while the next game frame is
        // being produced. Acquiring only in Begin and waiting for the following
        // Begin to observe its fence creates an acquire/draw alternation (30 Hz
        // secondary output at 60 Hz game rate). This prefetch reserves one
        // image, performs no CPU wait, and never joins the GPU submission until
        // its fence is ready. The next Begin always blits the latest game frame.
        if(!dirty && present_scheduler && !dismissed && !IsIconic(hwnd) && !acquired.Exists())
            TryAcquire(*present_scheduler);
    }
    uint64_t ChainCreations() const{return chain_creations;}
    uint64_t BusyFrames() const{return busy_frames;}
    uint64_t DuplicateFrames() const{return duplicate_frames;}
    uint64_t PendingAcquires() const{return pending_acquires;}
};
inline thread_local SecondWindow second_window;
}
